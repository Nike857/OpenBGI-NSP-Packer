// OpenBGI NSP Packer - shared build core
// SPDX-License-Identifier: GPL-2.0-only
//
// This program is free software; you can redistribute it and/or modify it
// under the terms of the GNU General Public License version 2 as published
// by the Free Software Foundation. See LICENSE and THIRD_PARTY_NOTICES.md.

#include "packer.h"

#include <windows.h>
#include <bcrypt.h>
#include <gdiplus.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;

struct BuildError {
    std::wstring msg;
    explicit BuildError(std::wstring m) : msg(std::move(m)) {}
};

// ---------------------------------------------------------------------------
// Basic text / path helpers
// ---------------------------------------------------------------------------

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) {
        n = MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), nullptr, 0);
        if (n <= 0) return {};
        std::wstring out((size_t)n, L'\0');
        MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), out.data(), n);
        return out;
    }
    std::wstring out((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n);
    return out;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), out.data(), n, nullptr, nullptr);
    return out;
}

static std::wstring AnsiToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return Utf8ToWide(s);
    std::wstring out((size_t)n, L'\0');
    MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), out.data(), n);
    return out;
}

static std::wstring Trim(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && iswspace(s[a])) ++a;
    while (b > a && iswspace(s[b - 1])) --b;
    return s.substr(a, b - a);
}

static std::wstring LowerAscii(std::wstring s) {
    for (auto& c : s) {
        if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
    }
    return s;
}

static bool EndsWith(const std::wstring& s, const std::wstring& suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

static bool StartsWith(const std::wstring& s, const std::wstring& prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

static bool IsHexString(const std::wstring& s) {
    if (s.empty()) return false;
    for (wchar_t c : s) {
        if (!((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F'))) return false;
    }
    return true;
}

static std::wstring FormatWinError(DWORD code) {
    wchar_t* buf = nullptr;
    DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                 FORMAT_MESSAGE_IGNORE_INSERTS,
                             nullptr, code, 0, (LPWSTR)&buf, 0, nullptr);
    std::wstring s;
    if (n && buf) s.assign(buf, n);
    if (buf) LocalFree(buf);
    while (!s.empty() && (s.back() == L'\r' || s.back() == L'\n' || s.back() == L' ')) s.pop_back();
    if (s.empty()) s = L"Win32 错误 " + std::to_wstring(code);
    return s;
}

std::wstring FormatByteSize(uint64_t bytes) {
    static const wchar_t* units[] = {L"B", L"KB", L"MB", L"GB", L"TB"};
    double v = (double)bytes;
    int u = 0;
    while (v >= 1024.0 && u < 4) {
        v /= 1024.0;
        ++u;
    }
    std::wostringstream os;
    os << std::fixed << std::setprecision(u == 0 ? 0 : 2) << v << L" " << units[u];
    return os.str();
}

std::wstring GetExecutableDir() {
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        DWORD n = GetModuleFileNameW(nullptr, buf.data(), (DWORD)buf.size());
        if (n == 0) return L".";
        if (n < buf.size() - 1) {
            buf.resize(n);
            break;
        }
        buf.resize(buf.size() * 2);
    }
    size_t pos = buf.find_last_of(L"\\/");
    return pos == std::wstring::npos ? L"." : buf.substr(0, pos);
}

bool ParseVersionString(const std::wstring& textIn, uint32_t& out, std::wstring& err) {
    std::wstring text = Trim(textIn);
    if (text.empty()) {
        err = L"版本号不能为空（示例：2.0.0）";
        return false;
    }
    std::vector<std::wstring> parts;
    size_t start = 0;
    for (;;) {
        size_t dot = text.find(L'.', start);
        if (dot == std::wstring::npos) {
            parts.push_back(text.substr(start));
            break;
        }
        parts.push_back(text.substr(start, dot - start));
        start = dot + 1;
        if (parts.size() >= 3) {
            // allow one more part then reject below
        }
        if (parts.size() > 3) break;
    }
    if (parts.empty() || parts.size() > 3) {
        err = L"版本号格式应为 x.y.z（每段为十进制数字，例如 2.0.0）";
        return false;
    }
    uint64_t vals[3] = {0, 0, 0};
    for (size_t i = 0; i < parts.size(); ++i) {
        if (parts[i].empty() || parts[i].size() > 6) {
            err = L"版本号每段必须是十进制数字（示例：2.0.0）";
            return false;
        }
        uint64_t v = 0;
        for (wchar_t c : parts[i]) {
            if (c < L'0' || c > L'9') {
                err = L"版本号只能包含数字和点（示例：2.0.0）";
                return false;
            }
            v = v * 10 + (uint64_t)(c - L'0');
        }
        vals[i] = v;
    }
    if (vals[0] > 0xFFFF || vals[1] > 0xFF || vals[2] > 0xFF) {
        err = L"版本号超出范围：主版本 0-65535，次版本/修订号 0-255";
        return false;
    }
    out = ((uint32_t)vals[0] << 16) | ((uint32_t)vals[1] << 8) | (uint32_t)vals[2];
    return true;
}

std::wstring FormatTitleVersion(uint32_t version) {
    std::wostringstream os;
    os << ((version >> 16) & 0xFFFF) << L"." << ((version >> 8) & 0xFF) << L"." << (version & 0xFF)
       << L" (0x" << std::uppercase << std::hex << std::setw(8) << std::setfill(L'0') << version << L")";
    return os.str();
}

// ---------------------------------------------------------------------------
// File IO
// ---------------------------------------------------------------------------

static std::vector<uint8_t> ReadFileBytes(const fs::path& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) throw BuildError(L"无法打开文件读取: " + path.wstring());
    std::streamoff sz = f.tellg();
    if (sz < 0) throw BuildError(L"无法获取文件大小: " + path.wstring());
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> data((size_t)sz);
    if (sz > 0) {
        f.read((char*)data.data(), sz);
        if (!f) throw BuildError(L"读取文件失败: " + path.wstring());
    }
    return data;
}

static std::string ReadFileString(const fs::path& path) {
    auto b = ReadFileBytes(path);
    return std::string(b.begin(), b.end());
}

static void WriteFileBytes(const fs::path& path, const void* data, size_t size) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) throw BuildError(L"无法创建文件: " + path.wstring());
    if (size > 0) {
        f.write((const char*)data, (std::streamsize)size);
        if (!f) throw BuildError(L"写入文件失败: " + path.wstring());
    }
    f.close();
    if (!f) throw BuildError(L"关闭文件失败: " + path.wstring());
}

static void WriteFileBytes(const fs::path& path, const std::vector<uint8_t>& data) {
    WriteFileBytes(path, data.empty() ? nullptr : data.data(), data.size());
}

// ---------------------------------------------------------------------------
// SHA-256 (Windows CNG / BCrypt)
// ---------------------------------------------------------------------------

static bool Sha256Buffer(const void* data, size_t len, uint8_t out[32], std::wstring& err) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::vector<uint8_t> obj;
    bool ok = false;
    do {
        if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) break;
        DWORD objLen = 0, got = 0;
        if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&objLen, sizeof(objLen), &got, 0) < 0) break;
        obj.resize(objLen);
        if (BCryptCreateHash(alg, &hash, obj.data(), objLen, nullptr, 0, 0) < 0) break;
        const uint8_t* p = (const uint8_t*)data;
        size_t left = len;
        bool hashOk = true;
        while (left > 0) {
            ULONG chunk = (ULONG)((std::min)(left, (size_t)0x40000000));
            if (BCryptHashData(hash, (PUCHAR)p, chunk, 0) < 0) {
                hashOk = false;
                break;
            }
            p += chunk;
            left -= chunk;
        }
        if (!hashOk) break;
        if (BCryptFinishHash(hash, out, 32, 0) < 0) break;
        ok = true;
    } while (false);
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    if (!ok) err = L"SHA-256 计算失败: " + FormatWinError(GetLastError());
    return ok;
}

static std::wstring BytesToHex(const uint8_t* data, size_t len, bool upper) {
    static const wchar_t* up = L"0123456789ABCDEF";
    static const wchar_t* lo = L"0123456789abcdef";
    const wchar_t* tab = upper ? up : lo;
    std::wstring s;
    s.resize(len * 2);
    for (size_t i = 0; i < len; ++i) {
        s[i * 2] = tab[data[i] >> 4];
        s[i * 2 + 1] = tab[data[i] & 15];
    }
    return s;
}

static std::wstring Sha256BufferHex(const uint8_t* data, size_t len) {
    uint8_t digest[32];
    std::wstring err;
    if (!Sha256Buffer(data, len, digest, err)) throw BuildError(err);
    return BytesToHex(digest, 32, true);
}

static std::wstring Sha256FileHexInternal(const fs::path& path, std::wstring& err) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::vector<uint8_t> obj;
    std::wstring result;
    bool ok = false;
    do {
        if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) break;
        DWORD objLen = 0, got = 0;
        if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&objLen, sizeof(objLen), &got, 0) < 0) break;
        obj.resize(objLen);
        if (BCryptCreateHash(alg, &hash, obj.data(), objLen, nullptr, 0, 0) < 0) break;
        std::ifstream f(path, std::ios::binary);
        if (!f) {
            err = L"无法打开文件: " + path.wstring();
            break;
        }
        std::vector<char> buf(1024 * 1024);
        bool hashOk = true;
        for (;;) {
            f.read(buf.data(), (std::streamsize)buf.size());
            std::streamsize n = f.gcount();
            if (n > 0 && BCryptHashData(hash, (PUCHAR)buf.data(), (ULONG)n, 0) < 0) {
                hashOk = false;
                break;
            }
            if (f.eof()) break;
            if (!f) {
                hashOk = false;
                err = L"读取文件失败: " + path.wstring();
                break;
            }
        }
        if (!hashOk) break;
        uint8_t digest[32];
        if (BCryptFinishHash(hash, digest, 32, 0) < 0) break;
        result = BytesToHex(digest, 32, true);
        ok = true;
    } while (false);
    if (!ok && err.empty()) err = L"SHA-256 计算失败: " + FormatWinError(GetLastError());
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    return ok ? result : L"";
}

std::wstring Sha256FileHex(const std::wstring& path) {
    std::wstring err;
    return Sha256FileHexInternal(path, err);
}

// ---------------------------------------------------------------------------
// LZ4 block codec (exact greedy port of patch_save_dir.py, deterministic)
// ---------------------------------------------------------------------------

static bool Lz4Decompress(const uint8_t* src, size_t n, size_t expected, std::vector<uint8_t>& out, std::wstring& err) {
    out.clear();
    out.reserve(expected);
    size_t i = 0;
    while (i < n) {
        uint8_t token = src[i++];
        size_t litlen = token >> 4;
        if (litlen == 15) {
            for (;;) {
                if (i >= n) {
                    err = L"LZ4 数据损坏（literals 长度）";
                    return false;
                }
                uint8_t b = src[i++];
                litlen += b;
                if (b != 255) break;
                if (litlen > expected + 255) {
                    err = L"LZ4 数据损坏（literals 过长）";
                    return false;
                }
            }
        }
        if (litlen > n - i || out.size() + litlen > expected) {
            err = L"LZ4 数据损坏（literals 越界）";
            return false;
        }
        out.insert(out.end(), src + i, src + i + litlen);
        i += litlen;
        if (i >= n) break;
        if (n - i < 2) {
            err = L"LZ4 数据损坏（match offset）";
            return false;
        }
        uint16_t off = (uint16_t)(src[i] | (src[i + 1] << 8));
        i += 2;
        size_t mlen = (size_t)(token & 15) + 4;
        if ((token & 15) == 15) {
            for (;;) {
                if (i >= n) {
                    err = L"LZ4 数据损坏（match 长度）";
                    return false;
                }
                uint8_t b = src[i++];
                mlen += b;
                if (b != 255) break;
                if (mlen > expected + 255) {
                    err = L"LZ4 数据损坏（match 过长）";
                    return false;
                }
            }
        }
        if (off == 0 || off > out.size()) {
            err = L"LZ4 数据损坏（match offset 越界）";
            return false;
        }
        if (out.size() + mlen > expected) {
            err = L"LZ4 数据损坏（match 越界）";
            return false;
        }
        size_t start = out.size() - off;
        for (size_t k = 0; k < mlen; ++k) out.push_back(out[start + k]);  // handles overlap
    }
    if (out.size() != expected) {
        err = L"LZ4 解压大小不符: 得到 " + std::to_wstring(out.size()) + L" 字节，期望 " +
              std::to_wstring(expected) + L" 字节";
        return false;
    }
    return true;
}

static void Lz4EmitLen(std::vector<uint8_t>& out, size_t len) {
    while (len >= 255) {
        out.push_back(255);
        len -= 255;
    }
    out.push_back((uint8_t)len);
}

static std::vector<uint8_t> Lz4Compress(const std::vector<uint8_t>& src) {
    const size_t n = src.size();
    std::vector<uint8_t> out;
    out.reserve(n + n / 255 + 16);
    if (n == 0) {
        out.push_back(0);
        return out;
    }
    if (n < 12) {
        size_t litlen = n;
        out.push_back((uint8_t)((std::min)(litlen, (size_t)15) << 4));
        if (litlen >= 15) Lz4EmitLen(out, litlen - 15);
        out.insert(out.end(), src.begin(), src.end());
        return out;
    }
    std::unordered_map<uint32_t, size_t> table;
    table.reserve(n / 2);
    size_t anchor = 0;
    size_t pos = 0;
    const size_t mflimit = n - 12;
    const size_t matchlimit = n - 5;
    while (pos < mflimit) {
        uint32_t key = (uint32_t)src[pos] | ((uint32_t)src[pos + 1] << 8) |
                       ((uint32_t)src[pos + 2] << 16) | ((uint32_t)src[pos + 3] << 24);
        auto it = table.find(key);
        size_t ref = (it == table.end()) ? (size_t)-1 : it->second;
        table[key] = pos;
        if (ref != (size_t)-1 && pos - ref <= 0xFFFF) {
            size_t m = 4;
            while (pos + m < matchlimit && src[ref + m] == src[pos + m]) ++m;
            size_t litlen = pos - anchor;
            size_t ml = m - 4;
            out.push_back((uint8_t)(((std::min)(litlen, (size_t)15) << 4) | (std::min)(ml, (size_t)15)));
            if (litlen >= 15) Lz4EmitLen(out, litlen - 15);
            out.insert(out.end(), src.begin() + (ptrdiff_t)anchor, src.begin() + (ptrdiff_t)pos);
            uint16_t off = (uint16_t)(pos - ref);
            out.push_back((uint8_t)(off & 0xFF));
            out.push_back((uint8_t)(off >> 8));
            if (ml >= 15) Lz4EmitLen(out, ml - 15);
            pos += m;
            anchor = pos;
        } else {
            ++pos;
        }
    }
    size_t litlen = n - anchor;
    out.push_back((uint8_t)((std::min)(litlen, (size_t)15) << 4));
    if (litlen >= 15) Lz4EmitLen(out, litlen - 15);
    out.insert(out.end(), src.begin() + (ptrdiff_t)anchor, src.end());
    return out;
}

// ---------------------------------------------------------------------------
// OpenBGI binary patches: NSO main, NRO, NPDM, NACP
// ---------------------------------------------------------------------------

static const char SAVE_PREFIX_A[] = "sdmc:/switch/";
static const char SAVE_OLD_A[] = "sdmc:/switch/fortune_arterial";  // 29 chars + NUL in binary = 30 bytes
static const size_t SAVE_FIELD_LEN = 30;

static std::vector<uint8_t> MakeSaveMarker(const std::string& saveName, std::wstring& err) {
    std::string marker = std::string(SAVE_PREFIX_A) + saveName;
    if (marker.size() + 1 > SAVE_FIELD_LEN) {
        err = L"存档目录名过长（最大 16 个字符）";
        return {};
    }
    std::vector<uint8_t> field(SAVE_FIELD_LEN, 0);
    std::memcpy(field.data(), marker.data(), marker.size());
    return field;
}

static std::vector<uint8_t> PatchNsoMain(const fs::path& path, const std::string& saveName, std::wstring& err) {
    auto b = ReadFileBytes(path);
    if (b.size() < 0x100 || std::memcmp(b.data(), "NSO0", 4) != 0) {
        err = L"基础 main 不是有效的 NSO0 文件";
        return {};
    }
    uint32_t flags = 0;
    std::memcpy(&flags, b.data() + 0x0C, 4);
    if (flags & 0x80) {
        err = L"基础 main 使用了 zstd 压缩的 NSO，本工具不支持";
        return {};
    }
    uint32_t t_off, t_mem, t_size, t_mod;
    uint32_t r_off, r_mem, r_size, r_mod;
    uint32_t d_off, d_mem, d_size, d_bss;
    uint32_t t_fsize, r_fsize, d_fsize;
    std::memcpy(&t_off, b.data() + 0x10, 4);
    std::memcpy(&t_mem, b.data() + 0x14, 4);
    std::memcpy(&t_size, b.data() + 0x18, 4);
    std::memcpy(&t_mod, b.data() + 0x1C, 4);
    std::memcpy(&r_off, b.data() + 0x20, 4);
    std::memcpy(&r_mem, b.data() + 0x24, 4);
    std::memcpy(&r_size, b.data() + 0x28, 4);
    std::memcpy(&r_mod, b.data() + 0x2C, 4);
    std::memcpy(&d_off, b.data() + 0x30, 4);
    std::memcpy(&d_mem, b.data() + 0x34, 4);
    std::memcpy(&d_size, b.data() + 0x38, 4);
    std::memcpy(&d_bss, b.data() + 0x3C, 4);
    std::memcpy(&t_fsize, b.data() + 0x60, 4);
    std::memcpy(&r_fsize, b.data() + 0x64, 4);
    std::memcpy(&d_fsize, b.data() + 0x68, 4);
    (void)t_mem; (void)t_mod; (void)r_mem; (void)r_mod; (void)d_mem; (void)d_bss;
    if ((uint64_t)t_off + t_fsize > b.size() || (uint64_t)r_off + r_fsize > b.size() ||
        (uint64_t)d_off + d_fsize > b.size()) {
        err = L"基础 main 的 NSO 段偏移越界";
        return {};
    }

    auto readSeg = [&](uint32_t off, uint32_t fsize, uint32_t memsize, bool compressed,
                       std::vector<uint8_t>& out) -> bool {
        std::vector<uint8_t> raw(b.begin() + off, b.begin() + off + fsize);
        if (!compressed) {
            if (raw.size() != memsize) {
                err = L"基础 main 的 NSO 未压缩段大小不符";
                return false;
            }
            out.swap(raw);
            return true;
        }
        return Lz4Decompress(raw.data(), raw.size(), memsize, out, err);
    };

    std::vector<uint8_t> text, ro, data;
    if (!readSeg(t_off, t_fsize, t_size, (flags & 1) != 0, text)) return {};
    if (!readSeg(r_off, r_fsize, r_size, (flags & 2) != 0, ro)) return {};
    if (!readSeg(d_off, d_fsize, d_size, (flags & 4) != 0, data)) return {};

    uint8_t h_t[32], h_r[32], h_d[32];
    if (!Sha256Buffer(text.data(), text.size(), h_t, err)) return {};
    if (!Sha256Buffer(ro.data(), ro.size(), h_r, err)) return {};
    if (!Sha256Buffer(data.data(), data.size(), h_d, err)) return {};
    if (std::memcmp(h_t, b.data() + 0xA0, 32) != 0 || std::memcmp(h_r, b.data() + 0xC0, 32) != 0 ||
        std::memcmp(h_d, b.data() + 0xE0, 32) != 0) {
        err = L"基础 main 的 NSO 段 SHA-256 校验失败（基础文件可能已损坏）";
        return {};
    }

    std::vector<uint8_t> oldMarker(SAVE_OLD_A, SAVE_OLD_A + sizeof(SAVE_OLD_A));  // includes trailing NUL
    if (oldMarker.size() != SAVE_FIELD_LEN) {
        err = L"内部错误：存档标记长度不符";
        return {};
    }
    size_t found = 0;
    size_t pos = 0;
    while ((pos = std::search(ro.begin() + (ptrdiff_t)pos, ro.end(), oldMarker.begin(), oldMarker.end()) - ro.begin()) <
           ro.size()) {
        ++found;
        pos += oldMarker.size();
        if (found > 1) break;
    }
    if (found != 1) {
        err = L"基础 main 的 rodata 中默认存档路径数量异常（期望 1 个，实际 " + std::to_wstring(found) + L" 个）";
        return {};
    }

    auto newMarker = MakeSaveMarker(saveName, err);
    if (newMarker.empty()) return {};
    auto roIt = std::search(ro.begin(), ro.end(), oldMarker.begin(), oldMarker.end());
    std::copy(newMarker.begin(), newMarker.end(), roIt);

    auto roComp = Lz4Compress(ro);
    std::vector<uint8_t> check;
    if (!Lz4Decompress(roComp.data(), roComp.size(), ro.size(), check, err)) return {};
    if (check != ro) {
        err = L"内部错误：LZ4 rodata 压缩回环校验失败";
        return {};
    }
    uint8_t newRoHash[32];
    if (!Sha256Buffer(ro.data(), ro.size(), newRoHash, err)) return {};

    std::vector<uint8_t> textRaw(b.begin() + t_off, b.begin() + t_off + t_fsize);
    std::vector<uint8_t> dataRaw(b.begin() + d_off, b.begin() + d_off + d_fsize);
    uint32_t new_r_off = 0x100u + t_fsize;
    uint32_t new_d_off = new_r_off + (uint32_t)roComp.size();

    std::vector<uint8_t> out(0x100 + textRaw.size() + roComp.size() + dataRaw.size());
    std::memcpy(out.data(), b.data(), 0x100);
    std::memcpy(out.data() + 0x20, &new_r_off, 4);
    std::memcpy(out.data() + 0x30, &new_d_off, 4);
    uint32_t newRoSize = (uint32_t)roComp.size();
    std::memcpy(out.data() + 0x64, &newRoSize, 4);
    std::memcpy(out.data() + 0xC0, newRoHash, 32);
    size_t off = 0x100;
    std::memcpy(out.data() + off, textRaw.data(), textRaw.size());
    off += textRaw.size();
    std::memcpy(out.data() + off, roComp.data(), roComp.size());
    off += roComp.size();
    std::memcpy(out.data() + off, dataRaw.data(), dataRaw.size());
    off += dataRaw.size();
    if (off != out.size()) {
        err = L"内部错误：NSO 输出大小不符";
        return {};
    }
    return out;
}

static std::vector<uint8_t> PatchNro(const fs::path& path, const std::string& saveName, std::wstring& err) {
    auto b = ReadFileBytes(path);
    std::vector<uint8_t> oldMarker(SAVE_OLD_A, SAVE_OLD_A + sizeof(SAVE_OLD_A));
    size_t count = 0, first = std::wstring::npos;
    size_t pos = 0;
    while ((pos = std::search(b.begin() + (ptrdiff_t)pos, b.end(), oldMarker.begin(), oldMarker.end()) - b.begin()) <
           b.size()) {
        if (first == std::wstring::npos) first = pos;
        ++count;
        pos += oldMarker.size();
        if (count > 1) break;
    }
    if (count != 1) {
        err = L"基础 bgi.nro 中默认存档路径数量异常（期望 1 个，实际 " + std::to_wstring(count) + L" 个）";
        return {};
    }
    auto newMarker = MakeSaveMarker(saveName, err);
    if (newMarker.empty()) return {};
    std::copy(newMarker.begin(), newMarker.end(), b.begin() + (ptrdiff_t)first);
    return b;
}

static std::vector<uint8_t> PatchNpdm(const fs::path& path, const std::wstring& titleIdLower, std::wstring& err) {
    auto b = ReadFileBytes(path);
    if (b.size() < 0x348 || std::memcmp(b.data(), "META", 4) != 0) {
        err = L"基础 main.npdm 不是有效的 NPDM 文件";
        return {};
    }
    uint64_t tid = 0;
    for (wchar_t c : titleIdLower) {
        uint32_t d;
        if (c >= L'0' && c <= L'9') d = (uint32_t)(c - L'0');
        else if (c >= L'a' && c <= L'f') d = (uint32_t)(c - L'a' + 10);
        else if (c >= L'A' && c <= L'F') d = (uint32_t)(c - L'A' + 10);
        else {
            err = L"Title ID 只能包含 16 位十六进制字符";
            return {};
        }
        tid = (tid << 4) | d;
    }
    std::memcpy(b.data() + 0x340, &tid, 8);
    return b;
}

static size_t Utf8TruncateLen(const std::string& s, size_t maxBytes) {
    if (s.size() <= maxBytes) return s.size();
    size_t cut = maxBytes;
    while (cut > 0 && (((uint8_t)s[cut]) & 0xC0) == 0x80) --cut;
    return cut;
}

static std::vector<uint8_t> PatchNacp(const fs::path& path, const std::wstring& title, const std::wstring& author,
                                      std::wstring& err) {
    auto nacp = ReadFileBytes(path);
    if (nacp.size() < 16 * 0x300) {
        err = L"基础 control.nacp 大小异常";
        return {};
    }
    std::string titleB = WideToUtf8(title);
    std::string authorB = WideToUtf8(author);
    size_t tlen = Utf8TruncateLen(titleB, 0x1FF);
    size_t alen = Utf8TruncateLen(authorB, 0xFF);
    for (int i = 0; i < 16; ++i) {
        size_t base = (size_t)i * 0x300;
        std::memset(nacp.data() + base, 0, 0x200);
        std::memcpy(nacp.data() + base, titleB.data(), tlen);
        std::memset(nacp.data() + base + 0x200, 0, 0x100);
        std::memcpy(nacp.data() + base + 0x200, authorB.data(), alen);
    }
    return nacp;
}

// ---------------------------------------------------------------------------
// 256x256 baseline 4:2:0 JPEG icon validation / conversion (GDI+)
// ---------------------------------------------------------------------------

static bool ValidateIconBytes(const std::vector<uint8_t>& b, std::wstring& detail, std::wstring& err) {
    auto fail = [&](const std::wstring& m) -> bool {
        err = L"图标不合规: " + m + L"（需要 256x256、8-bit、baseline JPEG、4:2:0、标准 Huffman 表、无 ICC/EXIF）";
        return false;
    };
    if (b.size() < 4 || b[0] != 0xFF || b[1] != 0xD8) return fail(L"不是 JPEG 文件");
    size_t i = 2;
    int app0 = 0, dqt = 0, sof0 = 0, dhtCount = 0, sos = 0;
    unsigned dqtMask = 0, dhtMask = 0;
    std::wstring markers;
    bool ended = false;
    while (i + 1 < b.size()) {
        if (b[i] != 0xFF) return fail(L"JPEG 标记结构错误");
        while (i < b.size() && b[i] == 0xFF) ++i;
        if (i >= b.size()) return fail(L"JPEG 标记截断");
        uint8_t m = b[i++];
        if (m == 0xD9) {
            ended = true;
            break;
        }
        if (m == 0x00 || m == 0xD8 || (m >= 0xD0 && m <= 0xD7)) return fail(L"出现意外的 JPEG 标记");
        if (i + 2 > b.size()) return fail(L"JPEG 段长度截断");
        uint16_t len = (uint16_t)((b[i] << 8) | b[i + 1]);
        if (len < 2 || i + (size_t)len > b.size()) return fail(L"JPEG 段长度越界");
        const uint8_t* p = b.data() + i + 2;
        size_t plen = (size_t)len - 2;

        wchar_t mbuf[32];
        swprintf(mbuf, 32, L"FF%02X(%u)", (unsigned)m, (unsigned)len);
        if (!markers.empty()) markers += L" ";
        markers += mbuf;

        if (m == 0xE0) {
            if (plen != 14 || std::memcmp(p, "JFIF\0", 5) != 0) return fail(L"APP0 不是标准 JFIF 头");
            ++app0;
            if (app0 > 1) return fail(L"重复的 APP0");
        } else if (m == 0xDB) {
            if (len != 67 || plen != 65) return fail(L"DQT 量化表长度不是标准的 67 字节");
            if (p[0] != 0x00 && p[0] != 0x01) return fail(L"DQT 不是 8-bit 量化表");
            unsigned bit = 1u << p[0];
            if (dqtMask & bit) return fail(L"重复的 DQT");
            dqtMask |= bit;
            ++dqt;
        } else if (m == 0xC0) {
            if (len != 17 || plen != 15) return fail(L"SOF0 长度错误");
            if (p[0] != 8) return fail(L"颜色精度不是 8-bit");
            unsigned h = ((unsigned)p[1] << 8) | p[2];
            unsigned w = ((unsigned)p[3] << 8) | p[4];
            if (w != 256 || h != 256) return fail(L"尺寸不是 256x256");
            if (p[5] != 3) return fail(L"不是 3 分量 YCbCr");
            if (p[6] != 1 || p[7] != 0x22 || p[8] != 0) return fail(L"Y 分量不是 2x2 (4:2:0)");
            if (p[9] != 2 || p[10] != 0x11 || p[11] != 1) return fail(L"Cb 分量采样/量化表不符");
            if (p[12] != 3 || p[13] != 0x11 || p[14] != 1) return fail(L"Cr 分量采样/量化表不符");
            ++sof0;
            if (sof0 > 1) return fail(L"重复的 SOF0");
        } else if (m == 0xC4) {
            if (len != 31 && len != 181) return fail(L"DHT 不是标准 Huffman 表长度");
            uint8_t tc_th = p[0];
            int tc = (tc_th >> 4) & 15, th = tc_th & 15;
            if (tc > 1 || th > 1) return fail(L"DHT 表编号异常");
            if ((tc == 0 && len != 31) || (tc == 1 && len != 181)) return fail(L"DHT 类型与长度不符");
            unsigned idx = (unsigned)(tc * 2 + th);
            if (dhtMask & (1u << idx)) return fail(L"重复的 DHT");
            dhtMask |= (1u << idx);
            ++dhtCount;
        } else if (m == 0xDA) {
            if (len != 12 || plen != 10) return fail(L"SOS 长度错误");
            if (p[0] != 3 || p[1] != 1 || p[2] != 0 || p[3] != 2 || p[4] != 0x11 || p[5] != 3 ||
                p[6] != 0x11 || p[7] != 0 || p[8] != 63 || p[9] != 0) {
                return fail(L"SOS 分量/频谱参数不是标准 4:2:0");
            }
            ++sos;
            break;
        } else {
            std::wostringstream os;
            os << L"不允许的标记 0xFF" << std::uppercase << std::hex << std::setw(2) << std::setfill(L'0') << (unsigned)m;
            return fail(os.str());
        }
        i += len;
    }
    if (sof0 != 1 || dqt != 2 || dqtMask != 0x3 || app0 != 1 || dhtCount != 4 || dhtMask != 0xF || sos != 1) {
        return fail(L"缺少必要的 JPEG 段或段数量不符");
    }
    if (ended) return fail(L"未进入扫描数据就结束");
    if (b.size() < 4 || b[b.size() - 2] != 0xFF || b[b.size() - 1] != 0xD9) return fail(L"缺少结尾 EOI 标记");
    detail = L"256x256 baseline 4:2:0, " + markers;
    return true;
}

bool ValidateCompliantIcon(const std::wstring& jpegPath, std::wstring& detail, std::wstring& err) {
    try {
        auto b = ReadFileBytes(fs::path(jpegPath));
        return ValidateIconBytes(b, detail, err);
    } catch (const BuildError& e) {
        err = e.msg;
        return false;
    }
}

static bool EnsureGdiplus(std::wstring& err) {
    static bool initialized = false;
    static ULONG_PTR token = 0;
    if (initialized) return true;
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) {
        err = L"GDI+ 初始化失败";
        return false;
    }
    initialized = true;
    return true;
}

static bool GetJpegEncoderClsid(CLSID& clsid) {
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return false;
    std::vector<uint8_t> buf(size);
    auto* infos = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    if (Gdiplus::GetImageEncoders(num, size, infos) != Gdiplus::Ok) return false;
    for (UINT i = 0; i < num; ++i) {
        if (infos[i].MimeType && wcscmp(infos[i].MimeType, L"image/jpeg") == 0) {
            clsid = infos[i].Clsid;
            return true;
        }
    }
    return false;
}

static void ConvertIconToCompliantJpeg(const fs::path& srcPath, const fs::path& dstPath) {
    std::wstring err;
    if (!EnsureGdiplus(err)) throw BuildError(err);
    {
        Gdiplus::Bitmap src(srcPath.c_str());
        if (src.GetLastStatus() != Gdiplus::Ok) {
            throw BuildError(L"无法解码所选图片: " + srcPath.wstring() +
                             L"（支持 JPG/PNG/BMP/GIF 等 GDI+ 可读格式）");
        }
        UINT sw = src.GetWidth(), sh = src.GetHeight();
        if (sw == 0 || sh == 0 || sw > 32768 || sh > 32768) {
            throw BuildError(L"所选图片尺寸异常: " + srcPath.wstring());
        }
        Gdiplus::Bitmap dst(256, 256, PixelFormat24bppRGB);
        if (dst.GetLastStatus() != Gdiplus::Ok) throw BuildError(L"创建 256x256 图标画布失败");
        {
            Gdiplus::Graphics g(&dst);
            g.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
            Gdiplus::SolidBrush bg(Gdiplus::Color(255, 22, 30, 52));
            g.FillRectangle(&bg, 0, 0, 256, 256);
            g.SetCompositingMode(Gdiplus::CompositingModeSourceOver);
            g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
            g.SetCompositingQuality(Gdiplus::CompositingQualityHighQuality);
            g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
            Gdiplus::Rect dstRect(0, 0, 256, 256);
            if (g.DrawImage(&src, dstRect, 0, 0, (INT)sw, (INT)sh, Gdiplus::UnitPixel) != Gdiplus::Ok) {
                throw BuildError(L"缩放图标失败");
            }
        }
        CLSID jpegClsid{};
        if (!GetJpegEncoderClsid(jpegClsid)) throw BuildError(L"未找到 GDI+ JPEG 编码器");
        ULONG quality = 95;
        Gdiplus::EncoderParameters params{};
        params.Count = 1;
        params.Parameter[0].Guid = Gdiplus::EncoderQuality;
        params.Parameter[0].Type = Gdiplus::EncoderParameterValueTypeLong;
        params.Parameter[0].NumberOfValues = 1;
        params.Parameter[0].Value = &quality;
        if (dst.Save(dstPath.c_str(), &jpegClsid, &params) != Gdiplus::Ok) {
            throw BuildError(L"保存转换后的图标失败: " + dstPath.wstring());
        }
    }
}

// ---------------------------------------------------------------------------
// games.json / keyset filtering
// ---------------------------------------------------------------------------

static std::string JsonEscape(const std::wstring& w) {
    std::string s = WideToUtf8(w);
    std::string out;
    out.reserve(s.size() + 8);
    static const char* hex = "0123456789abcdef";
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                out += "\\u00";
                out += hex[c >> 4];
                out += hex[c & 15];
            } else {
                out += (char)c;
            }
        }
    }
    return out;
}

static std::string BuildGamesJson(const BuildOptions& opt) {
    // Matches the reference Python builder byte-for-byte: CRLF line endings and
    // no trailing newline. This keeps the Program NCA deterministic and equal
    // to the previously verified Magical Charming build.
    std::string s;
    s += "{\r\n  \"games\": [\r\n    {\r\n";
    s += "      \"match\": \"" + JsonEscape(opt.matchName) + "\",\r\n";
    s += "      \"profile\": \"" + JsonEscape(opt.profile) + "\",\r\n";
    s += "      \"name\": \"" + JsonEscape(opt.gameName) + "\"\r\n";
    s += "    }\r\n  ]\r\n}";
    return s;
}

static std::string TrimA(const std::string& s) {
    size_t a = 0, b = s.size();
    auto sp = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f'; };
    while (a < b && sp((unsigned char)s[a])) ++a;
    while (b > a && sp((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

static bool Is17ByteKeyLine(const std::string& line) {
    std::string t = TrimA(line);
    size_t eq = t.find('=');
    if (eq == std::string::npos || t.find('=', eq + 1) != std::string::npos) return false;
    std::string key = TrimA(t.substr(0, eq));
    std::string val = TrimA(t.substr(eq + 1));
    if (key.empty() || val.size() != 34) return false;
    for (unsigned char c : key) {
        if (!(isalnum(c) || c == '_')) return false;
    }
    for (unsigned char c : val) {
        if (!isxdigit(c)) return false;
    }
    return true;
}

struct KeyFilterResult {
    int total = 0;
    int kept = 0;
    int dropped = 0;
};

static KeyFilterResult FilterKeys(const fs::path& src, const fs::path& dst) {
    if (!fs::is_regular_file(src)) throw BuildError(L"找不到 prod.keys 文件: " + src.wstring());
    std::string text = ReadFileString(src);
    std::string out;
    KeyFilterResult r;
    size_t start = 0;
    while (start < text.size()) {
        size_t nl = text.find('\n', start);
        std::string line = (nl == std::string::npos) ? text.substr(start) : text.substr(start, nl - start);
        start = (nl == std::string::npos) ? text.size() : nl + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        ++r.total;
        if (Is17ByteKeyLine(line)) {
            ++r.dropped;
            continue;
        }
        out += line;
        out.push_back('\n');
        ++r.kept;
    }
    if (r.total == 0) throw BuildError(L"prod.keys 文件为空: " + src.wstring());
    if (out.find("header_key") == std::string::npos ||
        out.find("key_area_key_application") == std::string::npos) {
        throw BuildError(L"prod.keys 缺少 header_key 或 key_area_key_application，无法用于打包");
    }
    WriteFileBytes(dst, out.data(), out.size());
    return r;
}

// ---------------------------------------------------------------------------
// Child process runner (hacbrewpack) with streamed stdout/stderr
// ---------------------------------------------------------------------------

static std::wstring QuoteArg(const std::wstring& a) {
    if (a.empty()) return L"\"\"";
    if (a.find_first_of(L" \t\n\v\"") == std::wstring::npos) return a;
    std::wstring r = L"\"";
    size_t bs = 0;
    for (wchar_t c : a) {
        if (c == L'\\') {
            ++bs;
        } else if (c == L'"') {
            r.append(bs * 2 + 1, L'\\');
            r.push_back(L'"');
            bs = 0;
        } else {
            r.append(bs, L'\\');
            bs = 0;
            r.push_back(c);
        }
    }
    r.append(bs * 2, L'\\');
    r.push_back(L'"');
    return r;
}

static std::vector<wchar_t> BuildEnvironmentWith(const wchar_t* name, const wchar_t* value) {
    std::vector<std::wstring> entries;
    LPWCH env = GetEnvironmentStringsW();
    if (env) {
        size_t nameLen = wcslen(name);
        for (const wchar_t* p = env; *p;) {
            size_t len = wcslen(p);
            bool replace = (_wcsnicmp(p, name, nameLen) == 0 && p[nameLen] == L'=');
            if (!replace) entries.emplace_back(p, len);
            p += len + 1;
        }
        FreeEnvironmentStringsW(env);
    }
    entries.push_back(std::wstring(name) + L"=" + value);
    std::sort(entries.begin(), entries.end(),
              [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    std::vector<wchar_t> out;
    for (const auto& e : entries) out.insert(out.end(), e.begin(), e.end()), out.push_back(L'\0');
    out.push_back(L'\0');
    return out;
}

static DWORD RunProcessCapture(const fs::path& exe, const std::wstring& args, const fs::path& cwd,
                               const std::vector<wchar_t>& envBlock, const LogFn& lineLog,
                               std::wstring& err) {
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE rd = nullptr, wr = nullptr, nul = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) {
        err = L"CreatePipe 失败: " + FormatWinError(GetLastError());
        return (DWORD)-1;
    }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING,
                      FILE_ATTRIBUTE_NORMAL, nullptr);
    if (nul == INVALID_HANDLE_VALUE) {
        CloseHandle(rd);
        CloseHandle(wr);
        err = L"打开 NUL 失败: " + FormatWinError(GetLastError());
        return (DWORD)-1;
    }

    std::wstring cmd = QuoteArg(exe.wstring()) + L" " + args;
    std::vector<wchar_t> cmdbuf(cmd.begin(), cmd.end());
    cmdbuf.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul;
    si.hStdOutput = wr;
    si.hStdError = wr;
    PROCESS_INFORMATION pi{};
    DWORD flags = CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT;
    BOOL ok = CreateProcessW(exe.c_str(), cmdbuf.data(), nullptr, nullptr, TRUE, flags,
                             (LPVOID)envBlock.data(), cwd.c_str(), &si, &pi);
    CloseHandle(wr);
    CloseHandle(nul);
    if (!ok) {
        DWORD e = GetLastError();
        CloseHandle(rd);
        err = L"无法启动 hacbrewpack: " + FormatWinError(e) + L"\n路径: " + exe.wstring();
        return (DWORD)-1;
    }

    std::string pending;
    char buf[4096];
    DWORD got = 0;
    auto flushLine = [&](std::string line) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (lineLog) lineLog(AnsiToWide(line));
    };
    while (ReadFile(rd, buf, sizeof(buf), &got, nullptr) && got > 0) {
        pending.append(buf, got);
        size_t nl;
        while ((nl = pending.find('\n')) != std::string::npos) {
            flushLine(pending.substr(0, nl));
            pending.erase(0, nl + 1);
        }
    }
    if (!pending.empty()) flushLine(pending);
    CloseHandle(rd);

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return exitCode;
}

// ---------------------------------------------------------------------------
// Game file whitelist and filesystem helpers
// ---------------------------------------------------------------------------

static bool IncludeGameFile(const std::wstring& name) {
    std::wstring lo = LowerAscii(name);
    if (EndsWith(lo, L".exe") || EndsWith(lo, L".dll") || EndsWith(lo, L".json")) return false;
    if (StartsWith(lo, L"bhvc")) return false;
    static const wchar_t* exact[] = {
        L"system.arc", L"sysprg.arc", L"sysgrp.arc", L"sysgrp2.arc", L"syssnd.arc",
        L"autoload.arc", L"bgi.hvl", L"bgi.itl", L"bgi.gdb",
    };
    for (auto* e : exact) {
        if (lo == e) return true;
    }
    if (StartsWith(lo, L"data") && EndsWith(lo, L".arc")) return true;
    if (EndsWith(lo, L".mpg")) return true;
    return false;
}

static fs::path NormalizeAbs(const fs::path& p) {
    std::error_code ec;
    fs::path a = fs::absolute(p, ec);
    if (ec) a = p;
    return a.lexically_normal();
}

// ---------------------------------------------------------------------------
// BGI game detection
// ---------------------------------------------------------------------------

static bool IsPrintableProduct(const std::string& s) {
    if (s.empty() || s.size() > 160) return false;
    for (unsigned char c : s) {
        if (c < 0x20 || c > 0x7E) return false;
    }
    return true;
}

static bool FindAsciiProduct(const std::vector<uint8_t>& bytes, std::string& product) {
    static const std::string prefix = "Buriko General Interpreter for ";
    static const std::string suffix = " is executing.";
    if (bytes.size() < prefix.size() + suffix.size()) return false;
    const char* begin = reinterpret_cast<const char*>(bytes.data());
    const std::string blob(begin, bytes.size());
    size_t pos = 0;
    while ((pos = blob.find(prefix, pos)) != std::string::npos) {
        size_t value = pos + prefix.size();
        size_t end = blob.find(suffix, value);
        if (end != std::string::npos && end > value) {
            std::string candidate = blob.substr(value, end - value);
            if (IsPrintableProduct(candidate)) {
                product = std::move(candidate);
                return true;
            }
        }
        pos += prefix.size();
    }
    return false;
}

static bool FindUtf16Product(const std::vector<uint8_t>& bytes, std::wstring& product) {
    static const std::wstring prefix = L"Buriko General Interpreter for ";
    static const std::wstring suffix = L" is executing.";
    auto matches = [&](size_t at, const std::wstring& text) {
        if (at + text.size() * 2 > bytes.size()) return false;
        for (size_t i = 0; i < text.size(); ++i) {
            if (bytes[at + i * 2] != (uint8_t)(text[i] & 0xFF) ||
                bytes[at + i * 2 + 1] != (uint8_t)((text[i] >> 8) & 0xFF)) return false;
        }
        return true;
    };
    for (size_t pos = 0; pos + prefix.size() * 2 < bytes.size(); ++pos) {
        if (!matches(pos, prefix)) continue;
        size_t value = pos + prefix.size() * 2;
        for (size_t end = value; end + suffix.size() * 2 <= bytes.size(); end += 2) {
            if (!matches(end, suffix)) continue;
            std::wstring candidate;
            for (size_t p = value; p < end; p += 2) {
                wchar_t c = (wchar_t)(bytes[p] | ((uint16_t)bytes[p + 1] << 8));
                if (c < 0x20 || c > 0x7E) return false;
                candidate.push_back(c);
            }
            if (!candidate.empty()) {
                product = std::move(candidate);
                return true;
            }
            break;
        }
    }
    return false;
}

static bool ReadPeFileVersion(const fs::path& path, uint16_t& major, uint16_t& minor, uint16_t& build) {
    DWORD ignored = 0;
    DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (!size) return false;
    std::vector<uint8_t> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return false;
    VS_FIXEDFILEINFO* info = nullptr;
    UINT infoSize = 0;
    if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &infoSize) ||
        !info || infoSize < sizeof(VS_FIXEDFILEINFO)) return false;
    major = HIWORD(info->dwFileVersionMS);
    minor = LOWORD(info->dwFileVersionMS);
    build = HIWORD(info->dwFileVersionLS);
    return true;
}

static std::wstring GuessProfile(uint16_t major, uint16_t minor) {
    if (major != 1) return {};
    // Pick the nearest surveyed generation that is not newer than the EXE.
    static const int known[] = {58, 64, 66, 69, 492, 494, 529, 535, 547, 553, 573,
                                584, 588, 599, 616, 636, 640, 653, 654, 659, 662, 667, 669};
    int chosen = -1;
    for (int p : known) {
        if (p <= (int)minor) chosen = p;
    }
    if (chosen < 0) return {};
    return L"1." + std::to_wstring(chosen);
}

static std::wstring FriendlyGameName(const std::wstring& product) {
    if (LowerAscii(product).find(L"magicalcharming") != std::wstring::npos) return L"Magical Charming!";
    return product;
}

bool DetectGame(const std::wstring& gameDirText, GameDetectionResult& out, std::wstring& err) {
    out = GameDetectionResult{};
    err.clear();
    fs::path gameDir = NormalizeAbs(fs::path(Trim(gameDirText)));
    std::error_code ec;
    if (!fs::is_directory(gameDir, ec)) {
        err = L"游戏文件夹不存在: " + gameDir.wstring();
        return false;
    }

    std::vector<fs::path> candidates;
    for (fs::directory_iterator it(gameDir, fs::directory_options::skip_permission_denied, ec), end; it != end;
         it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        std::wstring name = LowerAscii(it->path().filename().wstring());
        if (EndsWith(name, L".exe") || name == L"system.arc" || name == L"sysprg.arc") candidates.push_back(it->path());
    }
    std::sort(candidates.begin(), candidates.end(), [](const fs::path& a, const fs::path& b) {
        bool ae = LowerAscii(a.extension().wstring()) == L".exe";
        bool be = LowerAscii(b.extension().wstring()) == L".exe";
        if (ae != be) return ae > be;
        return a.filename().wstring() < b.filename().wstring();
    });

    for (const auto& path : candidates) {
        uint64_t size = fs::file_size(path, ec);
        if (ec || size > 128ULL * 1024ULL * 1024ULL) continue;
        std::vector<uint8_t> bytes;
        try {
            bytes = ReadFileBytes(path);
        } catch (const BuildError&) {
            continue;
        }
        std::string ascii;
        std::wstring wide;
        std::wstring match;
        if (FindAsciiProduct(bytes, ascii)) match = AnsiToWide(ascii);
        else if (FindUtf16Product(bytes, wide)) match = wide;
        if (match.empty()) continue;

        uint16_t major = 0, minor = 0, build = 0;
        std::wstring profile;
        if (LowerAscii(path.extension().wstring()) == L".exe" && ReadPeFileVersion(path, major, minor, build)) {
            profile = GuessProfile(major, minor);
        }
        out.found = true;
        out.matchName = match;
        out.profile = profile;
        out.gameName = FriendlyGameName(match);
        out.evidence = path.filename().wstring();
        if (major != 0) {
            out.evidence += L"（引擎文件版本 " + std::to_wstring(major) + L"." + std::to_wstring(minor) +
                            L"." + std::to_wstring(build) + L"）";
        }
        return true;
    }
    err = L"没有在游戏目录的 EXE、system.arc 或 sysprg.arc 中找到 BGI 产品识别串。请手动填写 match/profile。";
    return false;
}

static bool PathInsideOrEqual(const fs::path& child, const fs::path& parent) {
    fs::path c = NormalizeAbs(child), p = NormalizeAbs(parent);
    auto ci = c.begin(), pi = p.begin();
    for (; pi != p.end(); ++pi, ++ci) {
        if (ci == c.end()) return false;
        if (LowerAscii(ci->wstring()) != LowerAscii(pi->wstring())) return false;
    }
    return true;
}

static bool FindExistingAncestor(const fs::path& pIn, fs::path& existing) {
    fs::path p = NormalizeAbs(pIn);
    std::error_code ec;
    for (;;) {
        if (fs::exists(p, ec)) {
            existing = p;
            return true;
        }
        fs::path parent = p.parent_path();
        if (parent.empty() || parent == p) return false;
        p = parent;
    }
}

static bool GetVolumeFsName(const fs::path& anyPath, std::wstring& fsName, uint64_t* freeBytes) {
    fs::path existing;
    if (!FindExistingAncestor(anyPath, existing)) return false;
    wchar_t vol[MAX_PATH + 1] = {0};
    if (!GetVolumePathNameW(existing.c_str(), vol, MAX_PATH)) return false;
    wchar_t fsBuf[MAX_PATH + 1] = {0};
    if (!GetVolumeInformationW(vol, nullptr, 0, nullptr, nullptr, nullptr, fsBuf, MAX_PATH)) return false;
    fsName = fsBuf;
    if (freeBytes) {
        ULARGE_INTEGER avail{}, total{}, totalFree{};
        if (GetDiskFreeSpaceExW(vol, &avail, &total, &totalFree)) *freeBytes = avail.QuadPart;
        else *freeBytes = 0;
    }
    return true;
}

static std::string ErrorCodeText(const std::error_code& ec) {
    if (!ec) return {};
    return ec.message();
}

struct GameFileItem {
    fs::path src;
    std::wstring name;
    uint64_t size = 0;
};

// Removes a temporary file on scope exit (used to avoid leaving a copy of the
// user's keyset in tmp/).
class ScopedFileRemover {
public:
    explicit ScopedFileRemover(fs::path p) : path_(std::move(p)) {}
    ~ScopedFileRemover() { Remove(); }
    ScopedFileRemover(const ScopedFileRemover&) = delete;
    ScopedFileRemover& operator=(const ScopedFileRemover&) = delete;
    bool Remove() {
        if (path_.empty()) return true;
        std::error_code ec;
        fs::remove(path_, ec);
        if (ec) return false;
        path_.clear();
        return true;
    }
    void Dismiss() { path_.clear(); }

private:
    fs::path path_;
};

// ---------------------------------------------------------------------------
// One-click build
// ---------------------------------------------------------------------------

BuildResult RunBuild(const BuildOptions& inputOpt, const LogFn& logCallback) {
    BuildResult res;
    std::ofstream logFile;
    LogFn logger = [&](const std::wstring& line) {
        if (logCallback) logCallback(line);
        if (logFile.is_open()) {
            std::string u = WideToUtf8(line);
            logFile.write(u.data(), (std::streamsize)u.size());
            logFile.write("\r\n", 2);
            logFile.flush();
        }
    };

    try {
        BuildOptions opt = inputOpt;
        opt.gameDir = Trim(opt.gameDir);
        opt.saveName = Trim(opt.saveName);
        opt.title = Trim(opt.title);
        opt.author = Trim(opt.author);
        opt.titleId = LowerAscii(Trim(opt.titleId));
        opt.versionString = Trim(opt.versionString);
        opt.matchName = Trim(opt.matchName);
        opt.profile = Trim(opt.profile);
        opt.gameName = Trim(opt.gameName);
        opt.iconPath = Trim(opt.iconPath);
        opt.outputRoot = Trim(opt.outputRoot);
        opt.keysPath = Trim(opt.keysPath);
        opt.hacbrewpackPath = Trim(opt.hacbrewpackPath);
        opt.assetsDir = Trim(opt.assetsDir);

        auto Fail = [](const std::wstring& m) { throw BuildError(m); };

        // ---- option validation ----
        if (opt.gameDir.empty()) Fail(L"请选择游戏文件夹");
        if (opt.saveName.empty()) Fail(L"请填写存档目录名（1-16 位 A-Z a-z 0-9 _ -）");
        if (opt.saveName.size() > 16) Fail(L"存档目录名不能超过 16 个字符（sdmc:/switch/ 后最多 16 个字符）");
        for (wchar_t c : opt.saveName) {
            bool ok = (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') ||
                      c == L'_' || c == L'-';
            if (!ok) Fail(L"存档目录名只能包含字母 A-Z、a-z、数字 0-9、下划线 _ 和连字符 -");
        }
        if (opt.title.empty()) Fail(L"请填写 NSP 标题");
        if (opt.author.empty()) Fail(L"请填写发布者");
        if (WideToUtf8(opt.title).size() > 511) Fail(L"NSP 标题的 UTF-8 长度不能超过 511 字节");
        if (WideToUtf8(opt.author).size() > 255) Fail(L"发布者的 UTF-8 长度不能超过 255 字节");
        if (opt.titleId.size() != 16 || !IsHexString(opt.titleId)) Fail(L"Title ID 必须是 16 位十六进制数字（例如 0100B61000030000）");
        uint32_t titleVersion = 0;
        std::wstring verr;
        if (!ParseVersionString(opt.versionString, titleVersion, verr)) Fail(verr);
        if (opt.outputRoot.empty()) Fail(L"请选择输出根目录（工具会在其下创建 tmp 文件夹）");
        if (opt.keysPath.empty()) Fail(L"请选择自己的 prod.keys 文件");
        if (opt.hacbrewpackPath.empty()) Fail(L"请选择 hacbrewpack.exe");

        fs::path gameDir = NormalizeAbs(fs::path(opt.gameDir));
        std::error_code ec;
        if (!fs::is_directory(gameDir, ec)) Fail(L"游戏文件夹不存在: " + gameDir.wstring());
        if (!fs::is_regular_file(gameDir / L"system.arc", ec)) {
            Fail(L"游戏文件夹里没有 system.arc，看起来不是 BGI/Ethornell 游戏: " + gameDir.wstring());
        }

        // Empty detection fields are filled from the original game's BGI EXE.
        // Explicit user values always win over automatic detection.
        if (opt.matchName.empty() || opt.profile.empty() || opt.gameName.empty()) {
            GameDetectionResult detected;
            std::wstring detectError;
            if (DetectGame(gameDir.wstring(), detected, detectError)) {
                if (opt.matchName.empty()) opt.matchName = detected.matchName;
                if (opt.profile.empty()) opt.profile = detected.profile;
                if (opt.gameName.empty()) opt.gameName = detected.gameName;
                logger(L"[*] 自动识别 OpenBGI: match=" + detected.matchName + L", profile=" + detected.profile +
                       L", name=" + detected.gameName + L"，来源 " + detected.evidence);
            }
        }
        if (opt.matchName.empty()) Fail(L"请填写 OpenBGI match，且自动识别未找到产品识别串");
        if (opt.profile.empty()) Fail(L"请填写 OpenBGI profile，且自动识别未能推断引擎版本");
        if (opt.gameName.empty()) Fail(L"请填写 OpenBGI 显示名（games.json 中的 name）");

        fs::path outputRoot = NormalizeAbs(fs::path(opt.outputRoot));
        if (outputRoot == outputRoot.root_path()) Fail(L"输出根目录不能是磁盘根目录，请选择单独的文件夹");
        if (PathInsideOrEqual(outputRoot, gameDir) && PathInsideOrEqual(gameDir, outputRoot)) {
            Fail(L"输出根目录不能就是游戏目录，请在游戏目录之外另建输出文件夹");
        }
        fs::path tmpDir = outputRoot / L"tmp";
        if (PathInsideOrEqual(gameDir, tmpDir)) {
            Fail(L"输出根目录的 tmp 文件夹不能包含游戏目录，请换一个输出目录");
        }

        fs::path assetsDir = opt.assetsDir.empty() ? fs::path(GetExecutableDir()) / L"assets"
                                                   : NormalizeAbs(fs::path(opt.assetsDir));
        const wchar_t* requiredAssets[] = {L"main.bin", L"bgi.nro", L"main.npdm", L"control.nacp"};
        for (auto* a : requiredAssets) {
            if (!fs::is_regular_file(assetsDir / a, ec)) {
                Fail(std::wstring(L"assets 缺少基础文件: ") + (assetsDir / a).wstring());
            }
        }
        fs::path keysPath = NormalizeAbs(fs::path(opt.keysPath));
        if (!fs::is_regular_file(keysPath, ec)) Fail(L"找不到 prod.keys 文件: " + keysPath.wstring());
        fs::path hpPath = NormalizeAbs(fs::path(opt.hacbrewpackPath));
        if (!fs::is_regular_file(hpPath, ec)) Fail(L"找不到 hacbrewpack.exe: " + hpPath.wstring());

        fs::path customIconPath;
        std::vector<uint8_t> defaultIconBytes;
        if (opt.iconPath.empty()) {
            fs::path defIcon = assetsDir / L"default_icon.jpg";
            if (!fs::is_regular_file(defIcon, ec)) Fail(L"assets 缺少 default_icon.jpg: " + defIcon.wstring());
            defaultIconBytes = ReadFileBytes(defIcon);
            std::wstring detail, ierr;
            if (!ValidateIconBytes(defaultIconBytes, detail, ierr)) {
                Fail(L"内置 default_icon.jpg 校验失败: " + ierr);
            }
        } else {
            customIconPath = NormalizeAbs(fs::path(opt.iconPath));
            if (!fs::is_regular_file(customIconPath, ec)) Fail(L"找不到自定义图标文件: " + customIconPath.wstring());
        }

        // ---- preflight: game files ----
        std::vector<GameFileItem> included;
        std::vector<std::wstring> excluded;
        uint64_t totalBytes = 0;
        {
            std::error_code de;
            fs::directory_iterator it(gameDir, fs::directory_options::skip_permission_denied, de), end;
            if (de) Fail(L"无法列出游戏目录: " + gameDir.wstring() + L" (" + AnsiToWide(ErrorCodeText(de)) + L")");
            for (; it != end; it.increment(de)) {
                if (de) break;
                std::wstring name = it->path().filename().wstring();
                std::error_code fe;
                if (it->is_directory(fe)) {
                    excluded.push_back(name + L"/");
                    continue;
                }
                if (!it->is_regular_file(fe)) {
                    excluded.push_back(name);
                    continue;
                }
                if (!IncludeGameFile(name)) {
                    excluded.push_back(name);
                    continue;
                }
                uint64_t sz = fs::file_size(it->path(), fe);
                if (fe) Fail(L"无法读取游戏文件大小: " + it->path().wstring());
                included.push_back({it->path(), name, sz});
                totalBytes += sz;
            }
            if (de) Fail(L"遍历游戏目录失败: " + gameDir.wstring() + L" (" + AnsiToWide(ErrorCodeText(de)) + L")");
        }
        // Case-sensitive ordinal order, matching Python's sorted(os.listdir(...)).
        // This keeps RomFS entry order deterministic and identical to the
        // reference build (e.g. BGI.gdb sorts before autoload.arc).
        std::sort(included.begin(), included.end(),
                  [](const GameFileItem& a, const GameFileItem& b) { return a.name < b.name; });
        bool hasSystemArc = false;
        for (auto& gf : included) {
            if (LowerAscii(gf.name) == L"system.arc") hasSystemArc = true;
        }
        if (!hasSystemArc) Fail(L"白名单文件中没有 system.arc，无法打包");

        // volume checks before spending time copying
        std::wstring fsName;
        uint64_t freeBytes = 0;
        if (GetVolumeFsName(outputRoot, fsName, &freeBytes)) {
            std::wstring fsUpper = LowerAscii(fsName);
            if ((fsUpper == L"fat32" || fsUpper == L"fat") && totalBytes > 3500000000ULL) {
                Fail(L"输出目录所在分区是 " + fsName +
                     L"，无法存放超过 4GB 的 NSP。请把输出根目录选到 exFAT 或 NTFS 分区。");
            }
            if (freeBytes > 0) {
                uint64_t minNeed = totalBytes * 2 + 700ULL * 1024 * 1024;
                uint64_t comfortable = totalBytes * 3 + 800ULL * 1024 * 1024;
                if (freeBytes < minNeed) {
                    Fail(L"输出分区剩余空间不足: 可用 " + FormatByteSize(freeBytes) + L"，至少需要约 " +
                         FormatByteSize(minNeed) + L"（romfs + NCA + NSP + 余量）");
                }
                if (freeBytes < comfortable) {
                    logger(L"[!] 提示: 输出分区剩余空间 " + FormatByteSize(freeBytes) + L"，建议至少 " +
                           FormatByteSize(comfortable) + L"（复制 romfs + 生成 NCA + 生成 NSP 的峰值）");
                }
            }
        }

        // ---- create clean tmp workspace ----
        if (fs::exists(tmpDir, ec)) {
            fs::remove_all(tmpDir, ec);
            if (ec) {
                Fail(L"无法清空旧 tmp 文件夹（可能被占用）: " + tmpDir.wstring() + L" (" +
                     AnsiToWide(ErrorCodeText(ec)) + L")");
            }
        }
        fs::path exefsDir = tmpDir / L"exefs";
        fs::path controlDir = tmpDir / L"control";
        fs::path romfsDir = tmpDir / L"romfs";
        fs::path nspOutDir = tmpDir / L"nsp_out";
        fs::create_directories(exefsDir, ec);
        if (ec) Fail(L"无法创建 tmp 目录: " + tmpDir.wstring() + L" (" + AnsiToWide(ErrorCodeText(ec)) + L")");
        fs::create_directories(controlDir, ec);
        fs::create_directories(romfsDir, ec);
        fs::create_directories(nspOutDir, ec);
        if (ec) Fail(L"无法创建 tmp 子目录: " + AnsiToWide(ErrorCodeText(ec)));

        fs::path logPath = tmpDir / L"build.log";
        logFile.open(logPath, std::ios::binary | std::ios::trunc);
        if (logFile.is_open()) {
            const unsigned char bom[3] = {0xEF, 0xBB, 0xBF};
            logFile.write((const char*)bom, 3);
        }
        res.tmpDir = tmpDir.wstring();
        res.titleVersion = titleVersion;

        SYSTEMTIME st{};
        GetLocalTime(&st);
        wchar_t timeBuf[64];
        swprintf(timeBuf, 64, L"%04u-%02u-%02u %02u:%02u:%02u", st.wYear, st.wMonth, st.wDay, st.wHour,
                 st.wMinute, st.wSecond);
        logger(L"================ OpenBGI NSP Packer ================");
        logger(std::wstring(L"构建时间: ") + timeBuf);
        logger(L"游戏目录: " + gameDir.wstring());
        logger(L"标题: " + opt.title);
        logger(L"发布者: " + opt.author);
        logger(L"Title ID: " + opt.titleId);
        logger(L"版本: " + FormatTitleVersion(titleVersion));
        logger(L"存档目录: sdmc:/switch/" + opt.saveName);
        logger(L"OpenBGI: match=" + opt.matchName + L", profile=" + opt.profile + L", name=" + opt.gameName);
        logger(L"临时/输出目录: " + tmpDir.wstring());
        {
            bool nonAsciiOutput = false;
            for (wchar_t c : tmpDir.wstring()) {
                if ((unsigned)c > 127) {
                    nonAsciiOutput = true;
                    break;
                }
            }
            if (nonAsciiOutput) {
                logger(L"[!] 提示: 输出根目录包含非 ASCII 字符（例如中文）。内置 hacbrewpack 是 ANSI 程序，");
                logger(L"    在代码页不匹配的系统上可能无法处理这类路径，建议把输出根目录设为纯英文/数字路径。");
            }
        }
        logger(L"");

        // ---- keyset filtering ----
        fs::path filteredKeys = tmpDir / L"keys.hacbrewpack.keys";
        ScopedFileRemover keysetGuard(filteredKeys);
        KeyFilterResult kr = FilterKeys(keysPath, filteredKeys);
        logger(L"[*] 密钥过滤完成: 共 " + std::to_wstring(kr.total) + L" 行，保留 " +
               std::to_wstring(kr.kept) + L" 行，过滤 17 字节(34 hex)密钥 " +
               std::to_wstring(kr.dropped) + L" 个 -> " + filteredKeys.wstring());
        logger(L"");

        // ---- ExeFS ----
        logger(L"[*] 处理 ExeFS ...");
        std::wstring perr;
        auto mainBytes = PatchNsoMain(assetsDir / L"main.bin", WideToUtf8(opt.saveName), perr);
        if (mainBytes.empty()) Fail(L"main NSO 存档目录补丁失败: " + perr);
        WriteFileBytes(exefsDir / L"main", mainBytes);
        logger(L"    exefs/main: " + FormatByteSize(mainBytes.size()) + L", SHA256 " +
               Sha256BufferHex(mainBytes.data(), mainBytes.size()));
        mainBytes.clear();
        mainBytes.shrink_to_fit();

        auto nroBytes = PatchNro(assetsDir / L"bgi.nro", WideToUtf8(opt.saveName), perr);
        if (nroBytes.empty()) Fail(L"bgi.nro 存档目录补丁失败: " + perr);
        WriteFileBytes(tmpDir / L"bgi.nro", nroBytes);
        logger(L"    bgi.nro（可选 SD 卡 NRO 直装用，不放入 NSP）: " + FormatByteSize(nroBytes.size()) +
               L", SHA256 " + Sha256BufferHex(nroBytes.data(), nroBytes.size()));
        nroBytes.clear();
        nroBytes.shrink_to_fit();

        auto npdmBytes = PatchNpdm(assetsDir / L"main.npdm", opt.titleId, perr);
        if (npdmBytes.empty()) Fail(L"main.npdm Title ID 补丁失败: " + perr);
        WriteFileBytes(exefsDir / L"main.npdm", npdmBytes);
        logger(L"    exefs/main.npdm: " + std::to_wstring(npdmBytes.size()) + L" 字节, Title ID " +
               opt.titleId);
        logger(L"");

        // ---- Control ----
        logger(L"[*] 处理 Control ...");
        auto nacpBytes = PatchNacp(assetsDir / L"control.nacp", opt.title, opt.author, perr);
        if (nacpBytes.empty()) Fail(L"control.nacp 写入失败: " + perr);
        WriteFileBytes(controlDir / L"control.nacp", nacpBytes);
        logger(L"    control/control.nacp: " + std::to_wstring(nacpBytes.size()) + L" 字节");

        fs::path iconAm = controlDir / L"icon_AmericanEnglish.dat";
        fs::path iconJp = controlDir / L"icon_Japanese.dat";
        std::wstring iconDetail;
        std::vector<uint8_t> iconBytes;
        if (customIconPath.empty()) {
            iconBytes = defaultIconBytes;
            if (!ValidateIconBytes(iconBytes, iconDetail, perr)) Fail(L"内置图标校验失败: " + perr);
            WriteFileBytes(iconAm, iconBytes);
            WriteFileBytes(iconJp, iconBytes);
            logger(L"    图标: 使用内置图标, " + std::to_wstring(iconBytes.size()) + L" 字节");
        } else {
            std::vector<uint8_t> srcBytes = ReadFileBytes(customIconPath);
            std::wstring srcDetail, srcErr;
            if (ValidateIconBytes(srcBytes, srcDetail, srcErr)) {
                iconBytes = std::move(srcBytes);
                iconDetail = srcDetail;
                WriteFileBytes(iconAm, iconBytes);
                WriteFileBytes(iconJp, iconBytes);
                logger(L"    图标: 所选 JPEG 已符合要求（256x256 / 4:2:0 / 基线 / 标准 Huffman），原样使用: " +
                       FormatByteSize(iconBytes.size()) + L", SHA256 " +
                       Sha256BufferHex(iconBytes.data(), iconBytes.size()));
            } else {
                logger(L"    图标: 所选图片不是合规的 256x256 4:2:0 基线 JPEG，正在用 GDI+ 转换: " +
                       customIconPath.wstring());
                ConvertIconToCompliantJpeg(customIconPath, iconAm);
                iconBytes = ReadFileBytes(iconAm);
                if (!ValidateIconBytes(iconBytes, iconDetail, perr)) Fail(perr);
                WriteFileBytes(iconJp, iconBytes);
                logger(L"    图标转换完成: " + FormatByteSize(iconBytes.size()) + L", SHA256 " +
                       Sha256BufferHex(iconBytes.data(), iconBytes.size()));
            }
        }
        logger(L"    图标结构: " + iconDetail);
        logger(L"");

        // ---- RomFS ----
        logger(L"[*] 准备 RomFS（白名单游戏文件 + games.json）...");
        int linkedCount = 0, copiedCount = 0;
        for (const auto& gf : included) {
            fs::path dst = romfsDir / gf.name;
            std::error_code ce;
            fs::create_hard_link(gf.src, dst, ce);
            bool linked = !ce;
            if (!linked) {
                ce.clear();
                fs::copy_file(gf.src, dst, fs::copy_options::overwrite_existing, ce);
                if (ce) {
                    Fail(L"复制游戏文件失败: " + gf.name + L" (" + AnsiToWide(ErrorCodeText(ce)) + L")");
                }
                ++copiedCount;
            } else {
                ++linkedCount;
            }
            logger(L"    + " + gf.name + L"  " + FormatByteSize(gf.size) + (linked ? L"  [硬链接]" : L"  [复制]"));
        }
        std::string gamesJson = BuildGamesJson(opt);
        WriteFileBytes(romfsDir / L"games.json", gamesJson.data(), gamesJson.size());
        logger(L"    + games.json  " + std::to_wstring(gamesJson.size()) + L" 字节");
        logger(L"    RomFS 游戏文件: " + std::to_wstring(included.size()) + L" 个, 总计 " +
               FormatByteSize(totalBytes) + L"，硬链接 " + std::to_wstring(linkedCount) + L" 个，复制 " +
               std::to_wstring(copiedCount) + L" 个");
        {
            std::wstring ex;
            for (size_t i = 0; i < excluded.size(); ++i) {
                if (i) ex += L", ";
                ex += excluded[i];
            }
            if (ex.empty()) ex = L"（无）";
            logger(L"    已排除: " + ex);
        }
        logger(L"");

        // ---- hacbrewpack ----
        std::wstring tv = std::to_wstring(titleVersion);
        fs::path backupDir = tmpDir / L"backup";
        fs::path ncaDir = tmpDir / L"nca";
        fs::path tempDir = tmpDir / L"temp";
        std::wstring args;
        args += L"-k " + QuoteArg(filteredKeys.wstring());
        args += L" --titleid " + opt.titleId;
        args += L" --nologo";
        args += L" --exefsdir " + QuoteArg(exefsDir.wstring());
        args += L" --romfsdir " + QuoteArg(romfsDir.wstring());
        args += L" --controldir " + QuoteArg(controlDir.wstring());
        args += L" --nspdir " + QuoteArg(nspOutDir.wstring());
        args += L" --tempdir " + QuoteArg(tempDir.wstring());
        args += L" --backupdir " + QuoteArg(backupDir.wstring());
        args += L" --ncadir " + QuoteArg(ncaDir.wstring());

        logger(L"[*] 运行 hacbrewpack (HBP_TITLE_VERSION=" + tv + L")");
        logger(L"    " + QuoteArg(hpPath.wstring()) + L" " + args);
        logger(L"");
        auto envBlock = BuildEnvironmentWith(L"HBP_TITLE_VERSION", tv.c_str());
        std::wstring runErr;
        DWORD exitCode = RunProcessCapture(hpPath, args, tmpDir, envBlock, logger, runErr);
        logger(L"");
        if (keysetGuard.Remove()) {
            logger(L"[*] 临时过滤密钥文件已删除（tmp 中不保留你的密钥副本）");
        } else {
            logger(L"[!] 提示: 临时密钥文件未能自动删除，请手动删除: " + filteredKeys.wstring());
        }
        if (exitCode == (DWORD)-1) Fail(runErr);
        if (exitCode != 0) {
            Fail(L"hacbrewpack 执行失败，退出码 " + std::to_wstring((unsigned long)exitCode) +
                 L"，请查看上方日志");
        }

        fs::path expectedNsp = nspOutDir / (opt.titleId + L".nsp");
        if (!fs::is_regular_file(expectedNsp, ec)) {
            Fail(L"hacbrewpack 返回成功，但没有找到预期输出文件: " + expectedNsp.wstring());
        }
        uint64_t nspSize = fs::file_size(expectedNsp, ec);
        if (ec) Fail(L"无法读取生成的 NSP 大小: " + expectedNsp.wstring());
        std::wstring hashErr;
        std::wstring nspHash = Sha256FileHexInternal(expectedNsp, hashErr);
        if (nspHash.empty()) Fail(L"无法计算 NSP SHA-256: " + hashErr);
        if (nspSize > 4294967295ULL) {
            logger(L"[!] 提示: NSP 超过 4 GiB，存放/传输它的分区必须是 exFAT 或 NTFS（不能是 FAT32）。");
        }
        logger(L"");
        logger(L"[+] 打包完成");
        logger(L"    NSP 路径: " + expectedNsp.wstring());
        logger(L"    NSP 大小: " + std::to_wstring(nspSize) + L" 字节 (" + FormatByteSize(nspSize) + L")");
        logger(L"    SHA256:   " + nspHash);
        logger(L"    版本:     " + FormatTitleVersion(titleVersion));
        logger(L"    tmp 目录: " + tmpDir.wstring());
        logger(L"    构建日志: " + logPath.wstring());

        res.ok = true;
        res.nspPath = expectedNsp.wstring();
        res.nspSize = nspSize;
        res.nspSha256 = nspHash;
        return res;
    } catch (const BuildError& e) {
        res.ok = false;
        res.error = e.msg;
        logger(L"[!] 失败: " + e.msg);
    } catch (const fs::filesystem_error& e) {
        res.ok = false;
        res.error = L"文件系统错误: " + AnsiToWide(e.what());
        logger(L"[!] 失败: " + res.error);
    } catch (const std::exception& e) {
        res.ok = false;
        res.error = L"内部错误: " + AnsiToWide(e.what());
        logger(L"[!] 失败: " + res.error);
    } catch (...) {
        res.ok = false;
        res.error = L"未知内部错误";
        logger(L"[!] 失败: " + res.error);
    }
    return res;
}


