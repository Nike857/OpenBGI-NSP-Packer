# OpenBGI NSP Packer 使用教程：把 BGI/Ethornell Galgame 打包成 Nintendo Switch NSP

> 本文介绍 OpenBGI NSP Packer 的完整使用流程，包括游戏识别、`match` 与 `profile` 的含义、图形界面操作、命令行打包以及常见问题。

## 一、工具简介

OpenBGI NSP Packer 用于将自己合法拥有的 BGI / Ethornell Galgame 游戏文件，制作成可以在 Nintendo Switch 自制环境中使用的 NSP。

它主要完成以下工作：

- 扫描原版 BGI 游戏目录并自动识别 OpenBGI 参数；
- 准备 `romfs`、`exefs` 和 `control.nacp` 等 NSP 内容；
- 调用 hacBrewPack 生成最终 NSP；
- 在输出目录中保留构建日志，便于排查问题。

本工具不包含商业游戏文件、`prod.keys`、Title Key 或其他解密密钥。请只处理自己合法拥有的游戏和密钥，并遵守当地法律及相关开源项目许可证。

项目地址：[Nike857/OpenBGI-NSP-Packer](https://github.com/Nike857/OpenBGI-NSP-Packer)

## 二、准备文件

### 1. 游戏目录

准备原版 BGI 游戏文件夹。通常应能在目录中看到 `system.arc`，有些游戏还会包含 `sysprg.arc` 以及一个或多个 BGI EXE 文件。

建议使用简单的英文路径，例如：

```text
D:\Games\MagicalCharming
├─ system.arc
├─ sysprg.arc
├─ magicha.exe
└─ 其他游戏文件
```

不要只复制一个 EXE。游戏脚本、资源和归档文件都需要保留在原始目录结构中。

### 2. `prod.keys`

准备从自己的设备合法导出的 `prod.keys`。它只在本地打包时使用，不要上传到 GitHub、博客或压缩包中。

### 3. 工具目录结构

可直接运行的 Windows 成品包应保持类似下面的结构，不要单独移动 EXE：

```text
OpenBGI-NSP-Packer.exe
OpenBGI-NSP-CLI.exe
assets\
└─ OpenBGI 运行时文件
tools\
└─ hacbrewpack.exe
```

源码仓库只保留源码、构建脚本和第三方源码，不包含这些运行时二进制。需要直接使用时，应下载完整成品包；需要自行构建时，再按项目说明准备运行时文件。

## 三、使用图形界面打包

### 第一步：启动程序

双击 `OpenBGI-NSP-Packer.exe`。如果 Windows 弹出安全提示，请确认文件来源可靠后再运行。

### 第二步：选择游戏目录

点击游戏目录选择按钮，选择包含 `system.arc` 的原版游戏文件夹。

### 第三步：自动识别 OpenBGI 参数

点击“自动识别”。程序会扫描游戏目录中的 BGI EXE、`system.arc` 和 `sysprg.arc`，尝试读取游戏内部的产品识别串和引擎版本。

识别成功后，程序会自动填写：

| 字段 | 含义 |
| --- | --- |
| `match` | `games.json` 使用的内部产品识别串，不是中文标题，也不是 EXE 文件名 |
| `profile` | 与原版 BGI 引擎版本最接近的 OpenBGI 配置，例如 `1.654` |
| 游戏名称 | 写入 `games.json` 的显示名称 |

例如，某个游戏可能识别为：

```text
match   = MagicalCharming!MLV
profile = 1.654
name    = Magical Charming!
```

这也是为什么不能随便填写 `match`：它必须与 OpenBGI 的游戏识别规则对应。正常情况下优先使用“自动识别”结果。

### 第四步：填写 NSP 信息

按自己的需要填写：

- NSP 标题：Switch 菜单中显示的名称；
- 作者：显示在程序信息中的发布者；
- Title ID：16 位十六进制 ID，建议为自己的项目使用唯一值；
- 版本：例如 `1.0.0`；
- 存档目录名：用于保存游戏存档的目录名；
- 图标：可选，使用自己的图片。

如果自动识别失败，可以手动填写 `match`、`profile` 和游戏显示名。但手动填写的值必须与对应的 OpenBGI 版本兼容，否则可能出现无法启动、黑屏或脚本异常。

### 第五步：选择密钥与输出目录

选择自己的 `prod.keys`，再选择一个独立的输出根目录。不要把输出目录放在游戏目录内部，也不要直接选择磁盘根目录。

建议输出目录使用 NTFS 或 exFAT 分区，并预留约为游戏体积三倍的可用空间。部分 NSP 会超过 4 GB，FAT32 分区不适合作为输出位置。

### 第六步：开始打包

点击“一键打包 NSP”。程序会在输出根目录下创建 `tmp`，并生成中间文件、构建日志和最终 NSP：

```text
<输出根目录>\tmp\
├─ exefs\
├─ romfs\
├─ control\
├─ nsp_out\
└─ build.log
```

最终 NSP 通常位于：

```text
<输出根目录>\tmp\nsp_out\
```

打包成功后，先检查 `build.log`，再将 NSP 复制到自己的测试环境中验证。

## 四、使用命令行

### 1. 只识别游戏

```bat
OpenBGI-NSP-CLI.exe --detect "D:\Games\MagicalCharming"
```

识别成功时会输出类似内容：

```text
match=MagicalCharming!MLV
profile=1.654
name=Magical Charming!
evidence=magicha.exe（引擎文件版本 1.656.3）
```

### 2. 完整打包

```bat
OpenBGI-NSP-CLI.exe ^
  --game-dir "D:\Games\MagicalCharming" ^
  --save-name magical_charming ^
  --title "Magical Charming!" ^
  --author "OpenBGI" ^
  --title-id 0100B61000030000 ^
  --version 1.0.0 ^
  --keys "D:\Keys\prod.keys"
```

`--match`、`--profile` 和 `--game-name` 可以省略，程序会尝试自动识别。也可以显式指定：

```bat
OpenBGI-NSP-CLI.exe ^
  --game-dir "D:\Games\MyGame" ^
  --save-name my_game ^
  --title "My Game" ^
  --title-id 0100B61000030000 ^
  --keys "D:\Keys\prod.keys" ^
  --match "MyGame!MLV" ^
  --profile 1.654 ^
  --game-name "My Game"
```

查看全部参数：

```bat
OpenBGI-NSP-CLI.exe --help
```

## 五、从源码构建

源码构建需要 Windows、MinGW-w64、`g++` 和 `windres`。如果工具链安装在 `C:\mingw64\bin`，仓库中的 `build.bat` 会自动尝试使用它。

在源码根目录执行：

```bat
build.bat
```

成功后会生成：

```text
OpenBGI-NSP-Packer.exe
OpenBGI-NSP-CLI.exe
```

仅编译这两个 EXE 还不能完成 NSP 打包。完整打包还需要 `tools\hacbrewpack.exe`、`assets\` 中的 OpenBGI 运行时文件和自己的 `prod.keys`。源码仓库不提交运行时二进制，是为了避免把构建产物与源码混在一起；请使用项目提供的合法成品包，或按照第三方项目的许可自行构建对应组件。

## 六、常见问题

### 自动识别失败怎么办？

确认选择的是完整游戏目录，而不是只包含 EXE 的目录，并检查目录中是否有 `system.arc`。如果游戏 EXE 被加壳、产品字符串被修改，或者游戏版本不在识别规则中，程序可能无法自动推断。这时可以先用 `--detect` 查看错误信息，再手动填写 `match`、`profile` 和显示名。

### `match` 应该填什么？

`match` 是游戏内部的 OpenBGI 产品识别串，例如 `MagicalCharming!MLV`。它不是游戏标题、文件夹名或 EXE 文件名。优先点击“自动识别”，不要根据中文标题自行猜测。

### 打包时报找不到 hacbrewpack？

确认 `hacbrewpack.exe` 位于程序目录下的 `tools\hacbrewpack.exe`。如果放在其他位置，可在命令行使用 `--hacbrewpack "完整路径\hacbrewpack.exe"` 指定。

### 打包时报密钥错误？

确认选择的是自己导出的、文件名为 `prod.keys` 的密钥，并检查路径中是否选错了其他密钥文件。本工具不会生成、提供或修复密钥。

### NSP 生成后无法启动？

先查看 `tmp\build.log`，确认打包过程没有错误；再检查 `match`、`profile` 是否与游戏版本匹配。不同游戏和不同引擎版本的兼容性可能不同，自动推断结果也建议在自己的测试设备上验证。

### 输出路径包含中文会有问题吗？

建议输出根目录使用纯英文和数字路径。部分第三方打包工具是 ANSI 程序，在特定系统代码页下处理中文路径可能失败。

## 七、许可与分发说明

本项目源码使用 GPL-2.0-only。仓库中包含 OpenBGI Switch 与 hacBrewPack 的源码和对应许可说明，重新分发时请保留 `LICENSE`、`THIRD_PARTY_NOTICES.md` 以及 `third_party` 目录中的相关声明。

请不要在博客、网盘或 GitHub 中上传：

- 商业游戏本体、脚本和资源；
- 自己设备导出的 `prod.keys`；
- 任何 Title Key 或其他解密密钥。

博客文章可以只介绍工具、源码和使用方法，并让读者自行准备合法的游戏文件与密钥。
