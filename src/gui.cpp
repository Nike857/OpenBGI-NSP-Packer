// OpenBGI NSP Packer - Win32 Unicode GUI
// SPDX-License-Identifier: GPL-2.0-only
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN

#include "packer.h"

#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <shellapi.h>
#include <objbase.h>

#include <filesystem>
#include <memory>
#include <string>
#include <thread>

namespace fs = std::filesystem;

static const wchar_t* kWndClass = L"OpenBGINspPackerWindow";
static const wchar_t* kWndTitle = L"OpenBGI NSP 一键打包工具";
static const wchar_t* kLogHint = L"详细日志会显示在这里，同时保存到 tmp\\build.log";

enum : int {
    IDC_EDIT_GAME = 1001,
    IDC_BTN_GAME,
    IDC_EDIT_SAVE,
    IDC_EDIT_ICON,
    IDC_BTN_ICON,
    IDC_EDIT_TITLE,
    IDC_EDIT_AUTHOR,
    IDC_EDIT_TITLEID,
    IDC_EDIT_VERSION,
    IDC_EDIT_MATCH,
    IDC_EDIT_PROFILE,
    IDC_EDIT_GAMENAME,
    IDC_EDIT_OUTROOT,
    IDC_BTN_OUTROOT,
    IDC_EDIT_KEYS,
    IDC_BTN_KEYS,
    IDC_EDIT_HBP,
    IDC_BTN_HBP,
    IDC_BTN_START,
    IDC_BTN_OPEN,
    IDC_STATIC_STATUS,
    IDC_EDIT_LOG,
    IDC_BTN_DETECT = 1024
};

static const UINT WM_APP_LOG = WM_APP + 1;
static const UINT WM_APP_DONE = WM_APP + 2;

static HWND g_hwnd = nullptr;
static HFONT g_font = nullptr;
static std::wstring g_exeDir;
static bool g_building = false;
static std::thread g_worker;
static bool g_hasLastResult = false;
static BuildResult g_lastResult;

// ---------------------------------------------------------------------------
// Small control helpers
// ---------------------------------------------------------------------------

static HWND MakeCtrl(HWND parent, const wchar_t* cls, const std::wstring& text, DWORD style, DWORD exStyle,
                     int x, int y, int w, int h, int id) {
    HWND ctrl = CreateWindowExW(exStyle, cls, text.c_str(), WS_CHILD | WS_VISIBLE | style, x, y, w, h, parent,
                                (HMENU)(INT_PTR)id, nullptr, nullptr);
    if (ctrl && g_font) SendMessageW(ctrl, WM_SETFONT, (WPARAM)g_font, TRUE);
    return ctrl;
}

static HWND MakeGroup(HWND parent, const std::wstring& text, int x, int y, int w, int h) {
    return MakeCtrl(parent, L"BUTTON", text, BS_GROUPBOX, 0, x, y, w, h, 0);
}

static HWND MakeLabel(HWND parent, const std::wstring& text, int x, int y, int w, int h, bool rightAlign = false) {
    return MakeCtrl(parent, L"STATIC", text, SS_LEFT | (rightAlign ? SS_RIGHT : 0), 0, x, y, w, h, 0);
}

static HWND MakeEdit(HWND parent, int x, int y, int w, int h, int id) {
    return MakeCtrl(parent, L"EDIT", L"", ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, x, y, w, h, id);
}

static HWND MakeButton(HWND parent, const std::wstring& text, int x, int y, int w, int h, int id,
                       bool defaultBtn = false) {
    DWORD style = BS_PUSHBUTTON | (defaultBtn ? BS_DEFPUSHBUTTON : 0);
    return MakeCtrl(parent, L"BUTTON", text, style, 0, x, y, w, h, id);
}

static std::wstring GetText(int id) {
    HWND h = GetDlgItem(g_hwnd, id);
    if (!h) return {};
    int n = GetWindowTextLengthW(h);
    std::wstring s((size_t)n + 1, L'\0');
    if (n > 0) GetWindowTextW(h, s.data(), n + 1);
    s.resize((size_t)n);
    return s;
}

static void SetText(int id, const std::wstring& s) {
    SetDlgItemTextW(g_hwnd, id, s.c_str());
}

// ---------------------------------------------------------------------------
// Folder / file pickers
// ---------------------------------------------------------------------------

static std::wstring BrowseFolder(HWND owner, const wchar_t* title, const std::wstring& initial) {
    std::wstring result;
    IFileOpenDialog* dlg = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog,
                                  reinterpret_cast<void**>(&dlg));
    if (SUCCEEDED(hr) && dlg) {
        DWORD opts = 0;
        dlg->GetOptions(&opts);
        dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        dlg->SetTitle(title);
        if (!initial.empty() && fs::exists(fs::path(initial))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(SHCreateItemFromParsingName(initial.c_str(), nullptr, IID_IShellItem,
                                                      reinterpret_cast<void**>(&item))) && item) {
                dlg->SetFolder(item);
                item->Release();
            }
        }
        if (SUCCEEDED(dlg->Show(owner))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item)) && item) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    result = path;
                    CoTaskMemFree(path);
                }
                item->Release();
            }
        }
        dlg->Release();
        if (!result.empty()) return result;
    }
    // Fallback to the classic folder picker.
    BROWSEINFOW bi{};
    bi.hwndOwner = owner;
    bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_EDITBOX;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
        wchar_t path[MAX_PATH] = {0};
        if (SHGetPathFromIDListW(pidl, path)) result = path;
        CoTaskMemFree(pidl);
    }
    return result;
}

static std::wstring BrowseFile(HWND owner, const wchar_t* title, const wchar_t* filter, const std::wstring& initialDir) {
    std::vector<wchar_t> buf(4096, L'\0');
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = buf.data();
    ofn.nMaxFile = (DWORD)buf.size();
    ofn.lpstrTitle = title;
    ofn.lpstrInitialDir = initialDir.empty() ? nullptr : initialDir.c_str();
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (GetOpenFileNameW(&ofn)) return std::wstring(buf.data());
    return {};
}

// ---------------------------------------------------------------------------
// UI creation
// ---------------------------------------------------------------------------

static void CreateControls(HWND hwnd) {
    HDC dc = GetDC(hwnd);
    int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : 96;
    if (dc) ReleaseDC(hwnd, dc);
    g_font = CreateFontW(-MulDiv(9, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                         OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                         DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");

    const int L = 14, W = 792;

    // ---- Group 1: game folder / save directory / icon ----
    MakeGroup(hwnd, L"游戏与存档", L, 8, W, 142);
    MakeLabel(hwnd, L"游戏文件夹", 26, 33, 96, 20);
    MakeEdit(hwnd, 126, 30, 450, 24, IDC_EDIT_GAME);
    MakeButton(hwnd, L"浏览...", 584, 30, 100, 24, IDC_BTN_GAME);
    MakeButton(hwnd, L"自动识别", 690, 30, 104, 24, IDC_BTN_DETECT);

    MakeLabel(hwnd, L"存档目录名", 26, 64, 96, 20);
    MakeEdit(hwnd, 126, 61, 200, 24, IDC_EDIT_SAVE);
    SendDlgItemMessageW(hwnd, IDC_EDIT_SAVE, EM_SETLIMITTEXT, 16, 0);
    MakeLabel(hwnd, L"sdmc:/switch/<名称>，1-16 位字母/数字/_/-", 334, 64, 460, 20);

    MakeLabel(hwnd, L"图标（可选）", 26, 95, 96, 20);
    MakeEdit(hwnd, 126, 92, 558, 24, IDC_EDIT_ICON);
    MakeButton(hwnd, L"选择图片...", 690, 92, 104, 24, IDC_BTN_ICON);
    MakeLabel(hwnd, L"留空使用内置合规图标；自定义图片自动转为 256×256 基线 JPEG（4:2:0，标准 Huffman 表）",
              126, 121, 670, 18);

    // ---- Group 2: NSP metadata ----
    MakeGroup(hwnd, L"NSP 信息", L, 158, W, 110);
    MakeLabel(hwnd, L"NSP 标题", 26, 183, 96, 20);
    MakeEdit(hwnd, 126, 180, 270, 24, IDC_EDIT_TITLE);
    MakeLabel(hwnd, L"发布者", 408, 183, 66, 20);
    MakeEdit(hwnd, 478, 180, 316, 24, IDC_EDIT_AUTHOR);

    MakeLabel(hwnd, L"Title ID", 26, 215, 96, 20);
    MakeEdit(hwnd, 126, 212, 200, 24, IDC_EDIT_TITLEID);
    SendDlgItemMessageW(hwnd, IDC_EDIT_TITLEID, EM_SETLIMITTEXT, 16, 0);
    MakeLabel(hwnd, L"版本", 340, 215, 44, 20);
    MakeEdit(hwnd, 390, 212, 90, 24, IDC_EDIT_VERSION);
    SendDlgItemMessageW(hwnd, IDC_EDIT_VERSION, EM_SETLIMITTEXT, 12, 0);
    MakeLabel(hwnd, L"x.y.z，如 2.0.0 → 0x00020000", 490, 215, 304, 20);

    // ---- Group 3: OpenBGI games.json ----
    MakeGroup(hwnd, L"OpenBGI 游戏识别（写入 romfs/games.json）", L, 276, W, 106);
    MakeLabel(hwnd, L"match", 26, 301, 96, 20);
    MakeEdit(hwnd, 126, 298, 300, 24, IDC_EDIT_MATCH);
    MakeLabel(hwnd, L"profile", 440, 301, 56, 20);
    MakeEdit(hwnd, 500, 298, 90, 24, IDC_EDIT_PROFILE);
    MakeLabel(hwnd, L"如 1.654", 600, 301, 196, 20);

    MakeLabel(hwnd, L"显示名 (name)", 26, 333, 96, 20);
    MakeEdit(hwnd, 126, 330, 464, 24, IDC_EDIT_GAMENAME);
    MakeLabel(hwnd, L"匹配游戏产品名用", 600, 333, 196, 20);

    // ---- Group 4: paths ----
    MakeGroup(hwnd, L"路径与工具", L, 390, W, 134);
    MakeLabel(hwnd, L"输出根目录", 26, 415, 96, 20);
    MakeEdit(hwnd, 126, 412, 558, 24, IDC_EDIT_OUTROOT);
    MakeButton(hwnd, L"浏览...", 690, 412, 104, 24, IDC_BTN_OUTROOT);

    MakeLabel(hwnd, L"prod.keys", 26, 446, 96, 20);
    MakeEdit(hwnd, 126, 443, 558, 24, IDC_EDIT_KEYS);
    MakeButton(hwnd, L"浏览...", 690, 443, 104, 24, IDC_BTN_KEYS);

    MakeLabel(hwnd, L"hacbrewpack", 26, 477, 96, 20);
    MakeEdit(hwnd, 126, 474, 558, 24, IDC_EDIT_HBP);
    MakeButton(hwnd, L"选择...", 690, 474, 104, 24, IDC_BTN_HBP);
    MakeLabel(hwnd, L"所有产物写入 <输出根目录>\\tmp（exefs / control / romfs / nsp_out / build.log 等），每次打包会先清空该 tmp",
              126, 503, 670, 18);

    // ---- action row and log ----
    MakeButton(hwnd, L"一键打包 NSP", L, 534, 190, 38, IDC_BTN_START, true);
    MakeButton(hwnd, L"打开 tmp 输出", 214, 534, 170, 38, IDC_BTN_OPEN);
    HWND status = MakeCtrl(hwnd, L"STATIC", L"就绪", SS_LEFT | SS_CENTERIMAGE, 0, 398, 534, 408, 38,
                           IDC_STATIC_STATUS);
    (void)status;

    MakeLabel(hwnd, L"构建日志", L, 578, 100, 18);
    HWND logEdit = MakeCtrl(hwnd, L"EDIT", kLogHint,
                            WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY, WS_EX_CLIENTEDGE, L, 598,
                            W, 184, IDC_EDIT_LOG);
    SendMessageW(logEdit, EM_SETLIMITTEXT, 0, 0);

    // ---- defaults ----
    SetText(IDC_EDIT_SAVE, L"openbgi_save");
    SetText(IDC_EDIT_AUTHOR, L"OpenBGI");
    SetText(IDC_EDIT_TITLEID, L"0100B61000030000");
    SetText(IDC_EDIT_VERSION, L"2.0.0");
    SetText(IDC_EDIT_PROFILE, L"");
    SetText(IDC_EDIT_OUTROOT, g_exeDir + L"\\output");
    SetText(IDC_EDIT_HBP, g_exeDir + L"\\tools\\hacbrewpack.exe");
    SetFocus(GetDlgItem(hwnd, IDC_EDIT_GAME));
}

// ---------------------------------------------------------------------------
// Build worker / messages
// ---------------------------------------------------------------------------

static void AppendLog(const std::wstring& line) {
    HWND h = GetDlgItem(g_hwnd, IDC_EDIT_LOG);
    if (!h) return;
    int len = GetWindowTextLengthW(h);
    SendMessageW(h, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    std::wstring t = line + L"\r\n";
    SendMessageW(h, EM_REPLACESEL, FALSE, (LPARAM)t.c_str());
    SendMessageW(h, EM_SCROLLCARET, 0, 0);
}

static void OnStart() {
    if (g_building) return;
    BuildOptions opt;
    opt.gameDir = GetText(IDC_EDIT_GAME);
    opt.saveName = GetText(IDC_EDIT_SAVE);
    opt.title = GetText(IDC_EDIT_TITLE);
    opt.author = GetText(IDC_EDIT_AUTHOR);
    opt.titleId = GetText(IDC_EDIT_TITLEID);
    opt.versionString = GetText(IDC_EDIT_VERSION);
    opt.matchName = GetText(IDC_EDIT_MATCH);
    opt.profile = GetText(IDC_EDIT_PROFILE);
    opt.gameName = GetText(IDC_EDIT_GAMENAME);
    opt.iconPath = GetText(IDC_EDIT_ICON);
    opt.outputRoot = GetText(IDC_EDIT_OUTROOT);
    opt.keysPath = GetText(IDC_EDIT_KEYS);
    opt.hacbrewpackPath = GetText(IDC_EDIT_HBP);
    opt.assetsDir = g_exeDir + L"\\assets";

    // Quick version check before clearing the log (RunBuild validates everything again).
    uint32_t tv = 0;
    std::wstring verr;
    if (!ParseVersionString(opt.versionString, tv, verr)) {
        MessageBoxW(g_hwnd, (verr + L"\n\n请填写类似 2.0.0 的版本号。").c_str(), L"版本号格式错误",
                    MB_OK | MB_ICONWARNING);
        SetFocus(GetDlgItem(g_hwnd, IDC_EDIT_VERSION));
        return;
    }

    g_building = true;
    g_hasLastResult = false;
    g_lastResult = BuildResult{};
    EnableWindow(GetDlgItem(g_hwnd, IDC_BTN_START), FALSE);
    SetText(IDC_STATIC_STATUS, L"正在打包，请稍候...");
    SetWindowTextW(GetDlgItem(g_hwnd, IDC_EDIT_LOG), L"");
    AppendLog(L"[*] 开始准备打包...");
    HWND hwnd = g_hwnd;

    if (g_worker.joinable()) g_worker.join();
    g_worker = std::thread([hwnd, opt]() {
        LogFn cb = [hwnd](const std::wstring& line) {
            auto* p = new std::wstring(line);
            if (!PostMessageW(hwnd, WM_APP_LOG, 0, (LPARAM)p)) delete p;
        };
        BuildResult r = RunBuild(opt, cb);
        auto* pr = new BuildResult(std::move(r));
        if (!PostMessageW(hwnd, WM_APP_DONE, 0, (LPARAM)pr)) delete pr;
    });
}

static bool FillDetectedGame(bool showMessage) {
    std::wstring gameDir = GetText(IDC_EDIT_GAME);
    if (gameDir.empty()) {
        if (showMessage) MessageBoxW(g_hwnd, L"请先选择含 system.arc 的 BGI 游戏文件夹。", L"自动识别",
                                     MB_OK | MB_ICONWARNING);
        return false;
    }
    GameDetectionResult detected;
    std::wstring err;
    if (!DetectGame(gameDir, detected, err)) {
        if (showMessage) MessageBoxW(g_hwnd, err.c_str(), L"自动识别失败", MB_OK | MB_ICONWARNING);
        return false;
    }
    SetText(IDC_EDIT_MATCH, detected.matchName);
    SetText(IDC_EDIT_PROFILE, detected.profile);
    SetText(IDC_EDIT_GAMENAME, detected.gameName);
    if (GetText(IDC_EDIT_TITLE).empty()) SetText(IDC_EDIT_TITLE, detected.gameName);
    SetText(IDC_STATIC_STATUS, L"已识别：" + detected.matchName);
    if (showMessage) {
        std::wstring msg = L"已自动识别 OpenBGI 游戏：\n\nmatch：" + detected.matchName +
                           L"\nprofile：" + detected.profile + L"\n显示名：" + detected.gameName +
                           L"\n\n依据：" + detected.evidence + L"\n\n如需覆盖结果，可以直接编辑这些字段。";
        MessageBoxW(g_hwnd, msg.c_str(), L"识别成功", MB_OK | MB_ICONINFORMATION);
    }
    return true;
}

static void OnDone(BuildResult* raw) {
    std::unique_ptr<BuildResult> r(raw);
    if (g_worker.joinable()) g_worker.join();
    g_building = false;
    g_lastResult = *r;
    g_hasLastResult = true;
    EnableWindow(GetDlgItem(g_hwnd, IDC_BTN_START), TRUE);

    if (r->ok) {
        SetText(IDC_STATIC_STATUS, L"打包成功");
        std::wstring msg = L"NSP 已成功生成：\n" + r->nspPath + L"\n\n大小：" + FormatByteSize(r->nspSize) +
                           L"（" + std::to_wstring(r->nspSize) + L" 字节）\nSHA256：" + r->nspSha256 +
                           L"\n\n所有中间文件和构建日志都在 tmp 文件夹中。";
        MessageBoxW(g_hwnd, msg.c_str(), L"打包成功", MB_OK | MB_ICONINFORMATION);
    } else {
        SetText(IDC_STATIC_STATUS, L"打包失败");
        std::wstring msg = L"打包失败：\n" + r->error + L"\n\n详细信息请看上方日志。";
        if (!r->tmpDir.empty()) msg += L"\n日志文件：" + r->tmpDir + L"\\build.log";
        MessageBoxW(g_hwnd, msg.c_str(), L"打包失败", MB_OK | MB_ICONERROR);
    }
}

static void OnOpenTmp() {
    std::wstring root = GetText(IDC_EDIT_OUTROOT);
    std::wstring tmp = root.empty() ? L"" : root + L"\\tmp";
    if (tmp.empty() || !fs::exists(fs::path(tmp))) {
        if (g_hasLastResult && !g_lastResult.tmpDir.empty() && fs::exists(fs::path(g_lastResult.tmpDir))) {
            tmp = g_lastResult.tmpDir;
        } else {
            MessageBoxW(g_hwnd, L"还没有 tmp 文件夹。请先点击“一键打包 NSP”。", L"提示", MB_OK | MB_ICONINFORMATION);
            return;
        }
    }
    ShellExecuteW(g_hwnd, L"open", tmp.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// ---------------------------------------------------------------------------
// Window procedure / entry point
// ---------------------------------------------------------------------------

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        g_hwnd = hwnd;
        CreateControls(hwnd);
        return 0;

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);
        if (code == BN_CLICKED) {
            switch (id) {
            case IDC_BTN_GAME: {
                std::wstring start = GetText(IDC_EDIT_GAME);
                if (start.empty()) {
                    if (fs::exists(L"F:\\Galgame")) start = L"F:\\Galgame";
                    else start = g_exeDir;
                }
                std::wstring p = BrowseFolder(hwnd, L"选择 BGI/Ethornell 游戏文件夹（含 system.arc）", start);
                if (!p.empty()) {
                    SetText(IDC_EDIT_GAME, p);
                    FillDetectedGame(false);
                }
                break;
            }
            case IDC_BTN_DETECT: {
                FillDetectedGame(true);
                break;
            }
            case IDC_BTN_ICON: {
                const wchar_t* filter =
                    L"图片 (*.jpg;*.jpeg;*.png;*.bmp;*.gif)\0*.jpg;*.jpeg;*.png;*.bmp;*.gif\0所有文件 (*.*)\0*.*\0\0";
                std::wstring p = BrowseFile(hwnd, L"选择图标图片（自动转换为 256×256 合规 JPEG）", filter, g_exeDir);
                if (!p.empty()) SetText(IDC_EDIT_ICON, p);
                break;
            }
            case IDC_BTN_OUTROOT: {
                std::wstring start = GetText(IDC_EDIT_OUTROOT);
                if (start.empty()) start = g_exeDir;
                std::wstring p = BrowseFolder(hwnd, L"选择输出根目录（将在其下创建 tmp）", start);
                if (!p.empty()) SetText(IDC_EDIT_OUTROOT, p);
                break;
            }
            case IDC_BTN_KEYS: {
                const wchar_t* filter = L"Switch 密钥 (*.keys;*.dat;*.txt)\0*.keys;*.dat;*.txt\0所有文件 (*.*)\0*.*\0\0";
                std::wstring p = BrowseFile(hwnd, L"选择自己的 prod.keys（绝不随程序分发）", filter, g_exeDir);
                if (!p.empty()) SetText(IDC_EDIT_KEYS, p);
                break;
            }
            case IDC_BTN_HBP: {
                const wchar_t* filter = L"可执行文件 (*.exe)\0*.exe\0所有文件 (*.*)\0*.*\0\0";
                std::wstring start = g_exeDir + L"\\tools";
                std::wstring p = BrowseFile(hwnd, L"选择已打版本补丁的 hacbrewpack.exe", filter, start);
                if (!p.empty()) SetText(IDC_EDIT_HBP, p);
                break;
            }
            case IDC_BTN_START:
                OnStart();
                break;
            case IDC_BTN_OPEN:
                OnOpenTmp();
                break;
            default:
                break;
            }
        }
        return 0;
    }

    case WM_APP_LOG: {
        std::unique_ptr<std::wstring> line(reinterpret_cast<std::wstring*>(lParam));
        if (line) AppendLog(*line);
        return 0;
    }

    case WM_APP_DONE: {
        auto* r = reinterpret_cast<BuildResult*>(lParam);
        if (r) OnDone(r);
        return 0;
    }

    case WM_CLOSE:
        if (g_building) {
            MessageBoxW(hwnd, L"正在打包，请等待完成后（成功或失败提示出现后）再关闭窗口。", L"正在打包",
                        MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        if (g_worker.joinable()) g_worker.join();
        if (g_font) {
            DeleteObject(g_font);
            g_font = nullptr;
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    g_exeDir = GetExecutableDir();
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    (void)hr;

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = kWndClass;
    RegisterClassExW(&wc);

    RECT rc{0, 0, 820, 792};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    AdjustWindowRect(&rc, style, FALSE);
    HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, kWndClass, kWndTitle, style, CW_USEDEFAULT, CW_USEDEFAULT,
                                rc.right - rc.left, rc.bottom - rc.top, nullptr, nullptr, hInstance, nullptr);
    if (!hwnd) return 1;
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    CoUninitialize();
    return (int)msg.wParam;
}
