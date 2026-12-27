# 测试与验证记录

记录日期：2026-12-27  
环境：Windows（中文系统）、MinGW-w64 GCC 14.2.0、Python 3.10（仅用于验证脚本，打包工具本身不需要 Python）、F: 为 exFAT 分区。  
原则：**只写实际做过的验证**。“已静态/结构验证”不等于“已在真实 Switch 上安装运行”。

## 1. 构建产物

| 文件 | 大小（字节） | SHA-256 |
|---|---:|---|
| `OpenBGI-NSP-Packer.exe`（GUI） | 3,532,094 | `3521E18F0C24AADC2F27E0DE3BDC44728619E8F0EC1D7BB1B9FB8D23457EC38A` |
| `OpenBGI-NSP-CLI.exe`（CLI） | 3,128,816 | `BF3FDA90A2D13555BDED13953862BA5DB858CA7780D41A6396FD8331ABA540B6` |
| `tools/hacbrewpack.exe`（补丁版 v3.05） | 497,321 | `619C3E40D60E8164B892F24D0C7D2311DFDEDCF5C2492849F9D1DF48CEDB2E09` |

工具链：`g++ -std=c++17 -O2 -Wall -Wextra`，最终构建无警告；GUI 使用 `-mwindows -static`，CLI 使用 `-static`，均为静态链接（不依赖 MinGW 运行库）。`build.bat` 使用 `-Wl,--no-insert-timestamp`，连续构建得到相同 SHA-256。

## 2. 基础资源校验

| 文件 | 大小（字节） | SHA-256 | 说明 |
|---|---:|---|---|
| `assets/main.bin` | 2,287,729 | `9C2B8628A56156A4647D3835B90230FABA7D6F2C984E76A5F0836FD0E7DBB9C5` | OpenBGI Switch v0.2.0 原始 `bgi.nso`，与 `v0.2.0_SHA256.txt` 一致 |
| `assets/bgi.nro` | 3,407,928 | `5488378215EC1712B28CE3C85E17CB340EA60404D26CED1E704D6920684D09A7` | OpenBGI Switch v0.2.0 原始 `bgi.nro`，与 `v0.2.0_SHA256.txt` 一致 |
| `assets/main.npdm` | 972 | `BE40E0DF7350E585782CDEAF0D278BAE8EF48057F84D51EB7F2CE0CC8C3D057F` | Title ID 为 `0100B61000030000` 的 NPDM 模板 |
| `assets/control.nacp` | 16,384 | `11DB9EAA2503517ADB02BC728327C8D81004B330E069E1F5982826E28F00A3F2` | 基础 NACP 模板 |
| `assets/default_icon.jpg` | 7,367 | `3FD8ABC566B77A339E43A20D427B1FFDB4FAE737BD3DD08BBE2457F9557099C2` | 本项目生成的 256×256 合规默认图标 |

默认图标 JPEG 标记序列：`FFE0(16) FFDB(67) FFDB(67) FFC0(17) FFC4(31) FFC4(181) FFC4(31) FFC4(181) FFDA(12)`，结尾 `FFD9`；
256×256、8-bit、SOF0 基线、3 分量 Y 4:2:0、两张量化表、四张标准 Huffman 表、无 EXIF/ICC/COM/DRI。

## 3. 核心补丁对照测试

用测试程序直接包含 `src/packer.cpp`（不经过 GUI/CLI）验证：

- **NSO 存档目录补丁**：输入 `assets/main.bin`，存档名 `magical_charming` → 输出 `main` 大小 2,278,592 字节，
  SHA-256 `6708374609BDA42FCE0014F5361906509315AA5FBC6CF2FCB76D9B45C3D7213C`。
  与《魔卡魅恋！》此前手工构建并已实机确认过存档路径的参考 `assets\main` **完全一致**。
- **NRO 存档目录补丁**：输入 `assets/bgi.nro`，存档名 `magical_charming` → 输出大小 3,407,928 字节，
  SHA-256 `EB1690A006C60A781C48AC16BE1800DFC8D5C5C2771DEB7D52EB25A4580A1311`。
  与旧参考 `assets\bgi.nro` **完全一致**。
- **NPDM Title ID 补丁**：输出 SHA-256 `BE40E0DF7350E585782CDEAF0D278BAE8EF48057F84D51EB7F2CE0CC8C3D057F`，与参考 NPDM 完全一致。
- **NACP 标题/作者**：标题「魔卡魅恋！」、作者「Lump of Sugar / OpenBGI」时输出 SHA-256
  `8CDC076B1A03CD3E968A98A65B362B7FBF3F8C02E60FECBA9580C422A5554D79`。
  后续完整打包生成的 `tmp\backup\*_control.nacp`（即交给 hacbrewpack 写入前的 NACP）哈希同样为 `8CDC076B…4D79`。

## 4. 《魔卡魅恋！》端到端打包（CLI）

命令核心参数（密钥路径省略为 `<自己的 prod.keys>`）：

```bat
OpenBGI-NSP-CLI.exe --game-dir "F:\Galgame\Lump of Sugar 方糖社\魔卡魅恋！" ^
  --save-name magical_charming --title "魔卡魅恋！" --author "Lump of Sugar / OpenBGI" ^
  --title-id 0100b61000030000 --version 2.0.0 ^
  --match "MagicalCharming!MLV" --profile 1.654 --game-name "Magical Charming!" ^
  --icon "assets\icon_AmericanEnglish.dat" ^
  --output-root "F:\OpenBGI_Packer_Test" --keys "<自己的 prod.keys>"
```

结果：

- 退出码 0，`build.log` 记录 `HBP_TITLE_VERSION=131072`，过滤 33 个 17 字节密钥（231 行保留 198 行）。
- 45 个游戏文件（4.06 GB）全部复制到 `tmp\romfs`（F: 为 exFAT，不支持硬链接）；排除了 `install.json`、`magicha.exe`、`UserData/`。
- `tmp\romfs` 共 46 个文件 = 45 个游戏文件 + `games.json`（138 字节，
  SHA-256 `8B98D8CF3BC92E6648897C8315980CF238DDC5A8CD592619E44E640B26C7D1E1`，与旧参考 `assets/games.json` 逐字节一致，CRLF、无末尾换行）。
- 输出 NSP：`F:\OpenBGI_Packer_Test\tmp\nsp_out\0100b61000030000.nsp`
  - 大小 **4,366,956,760 字节**
  - SHA-256 `FB56D76F7DEE4ABBFE2541F150ADFEDE24EC2BD816A5169EE6952C393016F38B`（本次构建的哈希；见下方关于哈希随机的说明）
- 结构验证（147 项检查全部通过，`VERIFY: OK`）：
  - 外层 PFS0：3 个文件，数据区起点 `0xD8`，末尾与文件大小对齐（diff 0）。
  - Program NCA：类型 0，4,366,720,000 字节；本次 NCA ID `cfcafc4e44ed98d55c96a26551abe9f7`。
  - Control NCA：类型 2，232,448 字节，NCA SHA-256 `8e2f78af7ab9a013fa8788a119a6de7be130d471710ed1adae12e5d1fba226a0`，
    **与旧手工构建的最终 v2.0.0 包中的 Control NCA 哈希完全一致**。
  - Meta/CNMT NCA：4,096 字节；`Application_0100b61000030000.cnmt`，Title ID `0100B61000030000`，
    `title_version = 131072`（`0x00020000` = 2.0.0），2 条内容记录分别匹配 Program 与 Control NCA 的 SHA-256 和大小。
  - ExeFS：`main`（2,278,592 字节，SHA-256 `6708374609BDA42FCE0014F5361906509315AA5FBC6CF2FCB76D9B45C3D7213C`）与
    `main.npdm`（972 字节），与 `tmp\exefs` 完全一致；`main` 与已实机确认过的打过存档补丁的 MC `main` 完全一致。
  - Program RomFS：文件列表 = `tmp\romfs` 的 46 个文件；所有文件大小与暂存目录一致；
    其中 6 个小于 512 KiB 的文件做完整解密 SHA-256 对比，其余大文件做头部+尾部各 8 KiB 对比并校验大小（纯 Python AES 验证较慢，未对 4 GB 全部解密）。
    `games.json` 完整解密内容与参考逐字节一致。
  - Control RomFS：`control.nacp`（16,384 字节）、`icon_AmericanEnglish.dat`、`icon_Japanese.dat`（均 57,949 字节）
    与 `tmp\control` 逐字节一致。
  - NACP 16 个语言槽全部为标题「魔卡魅恋！」、发布者「Lump of Sugar / OpenBGI」。
  - 图标完整解密哈希 `2088FE033A365C2C3931618AA8B0FB8AC01F77E47DBD0F3070ECAA9CA42B724A`，与提供的参考图标一致；
    标记序列合规（SOI + APP0(JFIF) + 2×DQT + SOF0 + 4×DHT + SOS）。
- `tmp\bgi.nro`：SHA-256 `EB1690A006C60A781C48AC16BE1800DFC8D5C5C2771DEB7D52EB25A4580A1311`，与旧参考 MC `bgi.nro` 完全一致。
- `tmp\exefs\main.npdm`（进入 hacbrewpack 前）：SHA-256 `BE40E0DF7350E585782CDEAF0D278BAE8EF48057F84D51EB7F2CE0CC8C3D057F`，与参考 NPDM 一致。
  hacbrewpack 在打包过程中会修补 exefs 中的 NPDM，因此打包结束后 `tmp\exefs\main.npdm` 变成 `4D169D7F…D9320DA45D`；
  `tmp\backup` 中保留了修补前的 `*_main.npdm` 和 `*_control.nacp`。
- `tmp` 最终条目：`backup`、`bgi.nro`、`build.log`、`control`、`exefs`、`nsp_out`、`romfs`；
  **没有** `keys.hacbrewpack.keys`，日志明确记录临时过滤密钥文件已删除。`temp`、`nca` 临时目录由 hacbrewpack 自动删除。

### 关于 NSP SHA-256 每次不同

hacBrewPack v3.05 在生成 Program NCA 时调用 `rsa_sign()`，签名算法是 **RSA-PSS（随机盐）**，所以即使输入完全相同，
Program NCA、Meta NCA 以及整个 NSP 的 SHA-256 每次构建都会变化；Control NCA 不受影响，哈希保持稳定。
因此：

- 本次工具生成的 MC NSP 哈希 `FB56D76F…16F38B` 与之前手工构建的旧包哈希 `4941700F…1588EF` 不同是**正常现象**；
- 两者大小完全相同（4,366,956,760 字节），Control NCA 哈希相同，ExeFS `main`、`games.json`、`bgi.nro`、NACP、图标等内容逐项核对一致；
- 不能靠比较整个 NSP 的 SHA-256 判断两次构建内容是否一致，应比较内容或用本工具日志/结构验证。

## 5. 图形界面端到端测试

用 Win32 消息脚本驱动 `OpenBGI-NSP-Packer.exe`（填写 12 个字段并点击“一键打包 NSP”），输入一个合成的假游戏目录：
含 `system.arc`(2 MiB)、`data01.arc`(1 MiB)、`BGI.gdb`、`movie.mpg`，以及应被排除的 `game.exe`、`BHVC.exe`、`install.json`、`UserData\`。

结果：

- GUI 弹出完成对话框，状态文本为「打包成功」；NSP 存在于测试机的临时输出目录
  `<临时目录>\guiapp_out\tmp\nsp_out\0100b61000099999.nsp`。
- 大小 5,650,648 字节；SHA-256 `9DC9E76D05CE8BF2B87C2520382C2FD9CC8A0B97D9CD31CA34F37057B41F72B5`。
- CNMT：Title ID `0100B61000099999`、版本 `0x00010203` = 1.2.3。
- Program RomFS 只含 `BGI.gdb`、`data01.arc`、`games.json`、`movie.mpg`、`system.arc` 共 5 个文件；
  `game.exe`、`BHVC.exe`、`install.json`、`UserData` 未进入包中。
- NACP 标题 `GUI Test Game`、发布者 `OpenBGI Test`；使用默认图标（7,367 字节，SHA-256 `3FD8ABC5…57099C2`）。
- `tmp\keys.hacbrewpack.keys` 已被自动删除；`tmp` 其他条目齐全。
- 结构验证 63 项全部通过（`VERIFY: OK`）。

> 备注：GUI 自动化脚本使用 Win32 消息填写字段并点击打包，最终进程退出码为 0；产物通过上述全部 63 项结构验证。

## 6. 自定义图标转换测试

输入一张用 GDI+ 生成的 320×180 PNG（3,557 字节）作为 `--icon`，用 CLI 打包假游戏：

- 标题 `PNG Icon Test`，Title ID `0100B61000099998`，版本 `0.1.0`，存档名 `png_icon_test`。
- 工具识别出原图不合规并用 GDI+ 转换，输出图标 8,987 字节，
  SHA-256 `06797D870ED6E7120AB5F6E5A93E5CBF8ECB6F1869C1627CF9C8306C416F9CCD`，
  两个图标文件内容相同。
- 转换后标记序列：`FFE0(16) FFDB(67) FFDB(67) FFC0(17) FFC4(31) FFC4(181) FFC4(31) FFC4(181) FFDA(12)`，结尾 `FFD9`，通过内置严格校验。
- NSP 大小 5,667,032 字节，SHA-256 `0C9373F7D246DC7CC1AE2DA4E4DBAF77147973EF71EA7B026E444DC7D40A848D`；
  结构验证 63 项全部通过（`VERIFY: OK`）。

## 7. 错误路径与清理行为

- 存档目录名填 `bad/name`：CLI 退出码 1，提示存档目录名只能包含允许字符；**没有创建或清空** `tmp` 目录（参数校验在清理旧 `tmp` 之前）。
- 释放空间检查：代码在复制前检查分区剩余空间，估算最小需求 `2 × 游戏文件总大小 + 700 MiB`、建议需求 `3 × + 800 MiB`；
  FAT32 分区且游戏文件总大小 > 3.5 GB 时直接拒绝。本次 MC 打包 F: 可用空间约 130 GB，通过预检；F: 上产物超过 4 GiB，说明“超过 4 GiB 提示”分支实际触发并打印。
- 构建结束（成功）后临时过滤密钥文件自动删除，已通过 GUI/CLI/PNG 三次测试确认。
- 若进程被强制结束或系统断电，`tmp\keys.hacbrewpack.keys` 可能残留；README 已提示手动删除，`.gitignore` 已忽略 `*.keys`、`tmp/`。

## 8. 已验证 vs 未验证

**已验证：**

- 全部 C++ 核心补丁与既有《魔卡魅恋！》已知可用文件一致（`main`、`bgi.nro`、`main.npdm`、NACP）。
- 新工具 CLI 完整打包 MC 的 NSP 大小、结构、CNMT 版本、内容记录、ExeFS、Control RomFS、Program RomFS 关键内容、NACP、图标、`games.json` 均检查通过。
- GUI 的完整“填表 → 点击一键打包 → 完成弹窗 → 产物落盘”自动化路径已跑通并验证产物。
- PNG 自定义图标转换路径、存档名校验错误路径、密钥文件清理路径已跑通。
- GUI 窗口在本机启动并截图检查布局（`docs/screenshot.png`），字体/控件显示正常。
- 自动识别：CLI 和共享核心在真实《魔卡魅恋！》目录中识别出 `MagicalCharming!MLV`、`1.654`、`Magical Charming!`，依据为 `magicha.exe` 的产品字符串与文件版本；GUI 提供同一检测能力。

**未验证（需要你自行确认）：**

- 本工具新生成的 NSP/任何 NSP **未在真实 Switch 上安装运行**；此前实机确认的是旧流程打出的《魔卡魅恋！》包（存档目录补丁、图标显示）。
- 其他 BGI 游戏：不同引擎版本对应的 `profile`、`match`、`games.json` 可能需要调整；只跑过《魔卡魅恋！》真实游戏和合成假游戏。
- 中文/非 ASCII 输出根目录：内置 `hacbrewpack.exe` 为 ANSI 程序，只在中文代码页的 Windows 上理论上可用，未做完整测试；建议输出目录用纯英文/数字。
- 高 DPI 缩放：清单声明 DPI unaware，未在 125%/150% 缩放下肉眼检查。
- 图形界面未用鼠标人工完整点击（使用 Win32 消息自动填表/点击）。
