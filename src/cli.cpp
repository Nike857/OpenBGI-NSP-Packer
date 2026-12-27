// OpenBGI NSP Packer - command line front-end (for scripting / testing)
// SPDX-License-Identifier: GPL-2.0-only
#include "packer.h"

#include <windows.h>
#include <cstdio>
#include <string>

static void PrintLine(const std::wstring& line) {
    std::wstring s = line + L"\n";
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (h != INVALID_HANDLE_VALUE && h != nullptr && GetConsoleMode(h, &mode)) {
        DWORD written = 0;
        WriteConsoleW(h, s.data(), (DWORD)s.size(), &written, nullptr);
    } else {
        std::string u = WideToUtf8(s);
        if (h != INVALID_HANDLE_VALUE && h != nullptr) {
            DWORD written = 0;
            WriteFile(h, u.data(), (DWORD)u.size(), &written, nullptr);
        }
    }
}

static void Usage() {
    PrintLine(L"OpenBGI NSP Packer CLI");
    PrintLine(L"");
    PrintLine(L"用法:");
    PrintLine(L"  OpenBGI-NSP-CLI.exe --detect <游戏目录>");
    PrintLine(L"");
    PrintLine(L"  OpenBGI-NSP-CLI.exe --game-dir <游戏目录> --save-name <存档目录名>");
    PrintLine(L"      --title <NSP标题> --author <发布者> --title-id <16位十六进制>");
    PrintLine(L"      --match <games.json match> --profile <games.json profile> --game-name <显示名>");
    PrintLine(L"      --keys <自己的prod.keys> [--version 2.0.0] [--icon <图片>]");
    PrintLine(L"      [--output-root <输出根目录，其下建立tmp>] [--hacbrewpack <hacbrewpack.exe>]");
    PrintLine(L"      [--assets <assets目录>]");
    PrintLine(L"");
    PrintLine(L"不写 --output-root / --hacbrewpack / --assets 时，默认使用程序所在目录下的 output / tools / assets。");
    PrintLine(L"不写 --version 时默认 2.0.0；不写 --title-id 时默认 0100B61000030000。");
}

static std::wstring NeedValue(int argc, wchar_t** argv, int& i, const wchar_t* name) {
    if (i + 1 >= argc) {
        PrintLine(std::wstring(L"[!] 参数缺少值: ") + name);
        ExitProcess(2);
    }
    return argv[++i];
}

int wmain(int argc, wchar_t** argv) {
    std::wstring exeDir = GetExecutableDir();
    BuildOptions opt;
    opt.outputRoot = exeDir + L"\\output";
    opt.hacbrewpackPath = exeDir + L"\\tools\\hacbrewpack.exe";
    opt.assetsDir = exeDir + L"\\assets";
    opt.versionString = L"2.0.0";
    opt.titleId = L"0100B61000030000";
    opt.author = L"OpenBGI";
    std::wstring detectDir;

    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--help" || a == L"-h" || a == L"/?") {
            Usage();
            return 0;
        } else if (a == L"--detect") {
            detectDir = NeedValue(argc, argv, i, a.c_str());
        } else if (a == L"--game-dir") {
            opt.gameDir = NeedValue(argc, argv, i, a.c_str());
        } else if (a == L"--save-name") {
            opt.saveName = NeedValue(argc, argv, i, a.c_str());
        } else if (a == L"--title") {
            opt.title = NeedValue(argc, argv, i, a.c_str());
        } else if (a == L"--author") {
            opt.author = NeedValue(argc, argv, i, a.c_str());
        } else if (a == L"--title-id") {
            opt.titleId = NeedValue(argc, argv, i, a.c_str());
        } else if (a == L"--version") {
            opt.versionString = NeedValue(argc, argv, i, a.c_str());
        } else if (a == L"--match") {
            opt.matchName = NeedValue(argc, argv, i, a.c_str());
        } else if (a == L"--profile") {
            opt.profile = NeedValue(argc, argv, i, a.c_str());
        } else if (a == L"--game-name") {
            opt.gameName = NeedValue(argc, argv, i, a.c_str());
        } else if (a == L"--icon") {
            opt.iconPath = NeedValue(argc, argv, i, a.c_str());
        } else if (a == L"--output-root") {
            opt.outputRoot = NeedValue(argc, argv, i, a.c_str());
        } else if (a == L"--keys") {
            opt.keysPath = NeedValue(argc, argv, i, a.c_str());
        } else if (a == L"--hacbrewpack") {
            opt.hacbrewpackPath = NeedValue(argc, argv, i, a.c_str());
        } else if (a == L"--assets") {
            opt.assetsDir = NeedValue(argc, argv, i, a.c_str());
        } else {
            PrintLine(L"[!] 未知参数: " + a);
            Usage();
            return 2;
        }
    }

    if (!detectDir.empty()) {
        GameDetectionResult detected;
        std::wstring err;
        if (!DetectGame(detectDir, detected, err)) {
            PrintLine(L"[!] 自动识别失败: " + err);
            return 1;
        }
        PrintLine(L"match=" + detected.matchName);
        PrintLine(L"profile=" + detected.profile);
        PrintLine(L"name=" + detected.gameName);
        PrintLine(L"evidence=" + detected.evidence);
        return 0;
    }

    BuildResult r = RunBuild(opt, [](const std::wstring& line) { PrintLine(line); });
    if (!r.ok) {
        PrintLine(L"");
        PrintLine(L"RESULT: FAILED");
        return 1;
    }
    PrintLine(L"");
    PrintLine(L"RESULT: OK");
    PrintLine(L"NSP: " + r.nspPath);
    PrintLine(L"SHA256: " + r.nspSha256);
    return 0;
}
