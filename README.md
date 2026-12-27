# OpenBGI NSP Packer

- BGI / Ethornell Galgame 的 Nintendo Switch NSP 打包工具。程序不附带游戏文件或 <code>prod.keys</code>，请只使用自己合法拥有的内容。
- 游戏本体文件与 <code>prod.keys</code> 由用户自行提供，不得随本仓库提交或公开分发。
- 本工具不提供、不内置任何 Title Key / 游戏解密密钥；NSP 由用户自己的密钥签名/加密。

## 直接使用

1. 解压整个压缩包，不要单独移动 EXE。
2. 双击 <code>OpenBGI-NSP-Packer.exe</code>。
3. 选择含有 <code>system.arc</code> 的原版游戏文件夹。
4. 点击“自动识别”，程序会尝试填写 <code>match</code>、<code>profile</code> 和显示名。
5. 选择自己的 <code>prod.keys</code>，确认 Title ID、版本和输出目录。
6. 点击“一键打包 NSP”。最终文件在 <code>&lt;输出目录&gt;\tmp\nsp_out\</code>。

程序目录必须保持以下结构：

~~~text
OpenBGI-NSP-Packer.exe
OpenBGI-NSP-CLI.exe
assets\
tools\hacbrewpack.exe
~~~

输出目录建议使用 exFAT 或 NTFS，并预留约游戏体积三倍的空间。<code>prod.keys</code> 不会被打包进程序，也不会保留在成功构建后的 <code>tmp</code> 中。

## 自动识别

“自动识别”会扫描游戏目录中的 BGI EXE、<code>system.arc</code> 和 <code>sysprg.arc</code>，读取类似：

~~~text
Buriko General Interpreter for MagicalCharming!MLV is executing.
~~~

然后填写：

- <code>match</code>：游戏内部产品识别串，不是中文标题或 EXE 文件名；
- <code>profile</code>：根据 EXE 引擎版本选择最接近的 OpenBGI 配置；
- <code>name</code>：<code>games.json</code> 中的显示名称。

识别失败时不会猜值，直接手动填写即可。当前已验证《魔卡魅恋！》会识别为：

~~~text
match  = MagicalCharming!MLV
profile = 1.654
name   = Magical Charming!
~~~

## 命令行

只做识别：

~~~bat
OpenBGI-NSP-CLI.exe --detect "D:\Games\MyGame"
~~~

完整打包：

~~~bat
OpenBGI-NSP-CLI.exe ^
  --game-dir "D:\Games\MyGame" ^
  --save-name my_game ^
  --title "我的游戏" ^
  --author "OpenBGI" ^
  --title-id 0100B61000030000 ^
  --version 1.0.0 ^
  --keys "D:\Keys\prod.keys"
~~~

<code>--match</code>、<code>--profile</code>、<code>--game-name</code> 可以省略，程序会自动识别；识别失败时命令返回错误。运行 <code>OpenBGI-NSP-CLI.exe --help</code> 查看全部参数。

## 从源码构建

需要 MinGW-w64 的 <code>g++</code> 和 <code>windres</code>：

~~~bat
build.bat
~~~

脚本会生成 GUI 和 CLI 两个静态链接 EXE。源码包只包含源码、第三方源码和构建脚本，不包含运行时二进制；要直接使用请下载 Windows 成品包。OpenBGI Switch 运行文件来自 [postskt/openbgi-switch](https://github.com/postskt/openbgi-switch)。

## 已知限制

- 自动识别依赖原版 BGI EXE 中的产品字符串；没有该字符串时需要手动填写。
- 自动推断的 profile 是最接近的兼容配置，首次运行其他游戏仍建议在 Switch 上测试。

## 许可

本项目源码使用 GPL-2.0-only。请保留 <code>LICENSE</code>、<code>THIRD_PARTY_NOTICES.md</code> 及 <code>third_party</code> 中的许可声明。
