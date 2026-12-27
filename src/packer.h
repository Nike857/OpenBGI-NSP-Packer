// OpenBGI NSP Packer - shared build core declarations
// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <cstdint>
#include <functional>
#include <string>

struct BuildOptions {
    std::wstring gameDir;
    std::wstring saveName;       // directory name under sdmc:/switch/, 1..16 chars [A-Za-z0-9_-]
    std::wstring title;          // NACP title (UTF-8 capable)
    std::wstring author;         // NACP publisher (UTF-8 capable)
    std::wstring titleId;        // 16 hex digits
    std::wstring versionString;  // "2.0.0"
    std::wstring matchName;      // games.json "match"
    std::wstring profile;        // games.json "profile", e.g. "1.654"
    std::wstring gameName;       // games.json "name"
    std::wstring iconPath;       // empty = bundled default icon
    std::wstring outputRoot;     // a "tmp" folder is created below this directory
    std::wstring keysPath;       // user's own prod.keys / keys.dat
    std::wstring hacbrewpackPath;
    std::wstring assetsDir;      // directory containing main.bin, bgi.nro, main.npdm, ...
};

struct BuildResult {
    bool ok = false;
    std::wstring error;
    std::wstring tmpDir;
    std::wstring nspPath;
    uint64_t nspSize = 0;
    std::wstring nspSha256;
    uint32_t titleVersion = 0;
};

struct GameDetectionResult {
    bool found = false;
    std::wstring matchName;
    std::wstring profile;
    std::wstring gameName;
    std::wstring evidence;
};

using LogFn = std::function<void(const std::wstring&)>;

// Parse "major.minor.patch" into the Switch title version encoding
// (major << 16) | (minor << 8) | patch.
bool ParseVersionString(const std::wstring& text, uint32_t& out, std::wstring& err);
std::wstring FormatTitleVersion(uint32_t version);
std::wstring FormatByteSize(uint64_t bytes);

// Helper used by both GUI and CLI.
std::wstring GetExecutableDir();
std::wstring Utf8ToWide(const std::string& s);
std::string WideToUtf8(const std::wstring& s);
std::wstring Sha256FileHex(const std::wstring& path);

// Detect the BGI product name and a compatible OpenBGI profile from a game folder.
bool DetectGame(const std::wstring& gameDir, GameDetectionResult& out, std::wstring& err);

// Validate an icon file after conversion (also useful for diagnostics).
bool ValidateCompliantIcon(const std::wstring& jpegPath, std::wstring& detail, std::wstring& err);

// Full one-click build. Never throws; errors are returned in BuildResult.
BuildResult RunBuild(const BuildOptions& opt, const LogFn& log);
