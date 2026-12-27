# 第三方组件与许可说明 / Third-party notices

本仓库（OpenBGI NSP Packer）本身按 **GNU GPL v2** 发布，完整条款见根目录 `LICENSE`。

本项目不包含任何商业游戏的素材、脚本或存档。打包时使用你自己合法拥有的游戏文件，
并由你提供自己主机导出的 `prod.keys`；本仓库不包含任何密钥。

## 1. OpenBGI Switch v0.2.0 运行文件

- 项目：OpenBGI（Switch 移植版），发行仓库：<https://github.com/postskt/openbgi-switch>
- 上游项目：<https://github.com/Cytlan/openbgi>
- 许可：GNU GPL v2
- 本仓库已包含对应的 v0.2.0 源码快照，位于 `third_party/openbgi-switch/`；来源提交为
  `84d97168950917e9b2101f33e23883e2ea4249be`。
- 说明：`assets/main.bin` 与 `assets/bgi.nro` 是原样取自 OpenBGI Switch v0.2.0 发行包的
  未修改二进制（SHA-256 见 `third_party/openbgi-switch/v0.2.0_SHA256.txt`）；这些文件来自
  `postskt/openbgi-switch` 的 v0.2.0 发行包。`NOTICES.txt` 为原发行包所附第三方声明。
- 随本工具分发的文件：
  - `assets/main.bin`：OpenBGI v0.2.0 `bgi.nso`（原始未改存档路径版本）
  - `assets/bgi.nro`：OpenBGI v0.2.0 `bgi.nro`（仅用于可选 SD 卡 NRO 直装，不放进 NSP）
  - `assets/control.nacp`：OpenBGI 发行包中的基础 `control.nacp` 模板
  - `assets/main.npdm`：OpenBGI Switch 程序的 NPDM 元数据模板
- 许可证与第三方声明原文见：
  - `third_party/openbgi-switch/LICENSE.txt`
  - `third_party/openbgi-switch/NOTICES.txt`
  - `third_party/openbgi-switch/v0.2.0_SHA256.txt`
- `NOTICES.txt` 中列出的字体（BIZ UD 系列，SIL OFL 1.1）、stb_vorbis、libretro.h、
  Anime4K、FFmpeg 等组件，其版权与许可声明随上述文件一并保留。再分发本工具或其
  二进制时，请保留这些文件。

## 2. hacBrewPack v3.05（含本地补丁）

- 上游：<https://github.com/rlaphoenix/hacBrewPack>
- 基线提交：`745b16ecfc9ce055743067d200572204cb2aac6c`
- 许可：GNU GPL v2
- 随本工具分发的文件：
  - `tools/hacbrewpack.exe`：由下列源码编译的补丁版二进制
  - `third_party/hacBrewPack/`：完整对应源码、构建文件、`LICENSE`、`LICENSES/` 与
    `mbedtls/`
- 本地修改：`main.c` 增加可选环境变量 `HBP_TITLE_VERSION` 以覆盖 CNMT 的
  `title_version`。详见 `third_party/hacBrewPack/PATCH_NOTES.md`。

## 3. 本项目自制内容

- `assets/default_icon.jpg`：本项目用 GDI+ 生成的 256×256 默认图标（OpenBGI NSP Packer
  文字图标），无第三方图片素材。
- `src/`、`build.bat`、文档等：GPL v2。

## 4. 用户需自行确保合法的事项

- 游戏本体文件与 `prod.keys` 由用户自行提供，不得随本仓库提交或公开分发。
- 本工具不提供、不内置任何 Title Key / 游戏解密密钥；NSP 由用户自己的密钥签名/加密，
  仅用于用户本人设备上的自制软件与个人备份用途。
- 请遵守你所在地区的法律以及 OpenBGI、hacBrewPack 的许可证条款。
