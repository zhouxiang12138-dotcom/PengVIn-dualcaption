# GTA VI（GTA6）中英双字幕助手 · PengVIn 启动器 Linux 版

**PengVIn DualCaption** 为通过 **PengVIn 启动器**运行的《Grand Theft Auto VI》（GTA 6）添加英文字幕。英文显示在原有简体中文字幕下方，字幕表里查不到的对白也能在本机翻译。

[下载安装包](https://github.com/zhouxiang12138-dotcom/PengVIn-dualcaption/releases/tag/v1.1.0) · [快速开始](#快速开始) · [本地字幕表](#本地字幕表) · [测试与限制](#测试与限制) · [数据与隐私](#数据与隐私) · [Windows 版](https://github.com/zhouxiang12138-dotcom/GTA6-Chinese-English-Subtitles)

适用于 **Arch Linux / CachyOS x86_64 · KDE Plasma Wayland**，支持**简中 → 英文**。通过 KDE 屏幕共享读取 PengVIn 的游戏画面，无需修改游戏文件或注入进程。

![海边灯塔前的双字幕排版示例，上方是中文“我们现在就出发吧”，下方是英文“Let's head out now.”](docs/preview.png)

*灯塔场景为自制示意图。英文由项目的字幕控件绘制，画面经过局部放大，未使用游戏截图。*

## 没有字幕库，也能显示英文吗？

可以。发行版自带离线翻译功能。识别到中文字幕后，助手先查本地对照表，查不到时再尝试机器翻译。两种方式都能在断网时使用。

| 画面上的中文 | 下方显示的英文 | 来源 |
| --- | --- | --- |
| 我们现在就出发吧。 | Let's head out now. | [内置示例表](example.txt) |
| 我们明天去公园。 | We'll go to the park tomorrow. | 离线引擎测试输出 |

- **优先使用已有译文**。如果你有自己的中英字幕表，可以直接沿用。托盘中也可以关闭「词库未命中时使用离线翻译」。
- **减少画面杂字干扰**。位置符合要求且 OCR 置信度达到 96 时，未命中的对白可直接翻译。较低置信度的候选仍需连续两帧一致。
- **跟随原字幕排版**。1080p 下英文默认 24 px，长句自动换行或缩小。共享游戏窗口时，程序会根据多帧画面估算原字幕的背景不透明度。
- **不抢游戏焦点**。字幕悬浮窗支持鼠标穿透，不接收键盘输入。约 750 毫秒没有匹配后自动隐藏。

> 发行包仅附一条示例对白，不包含游戏或游戏台词库。助手读取画面上的文字，不听写语音。机器译文可能与游戏原文不同。

## 快速开始

### 1. 安装

在 [v1.1.0 发布页](https://github.com/zhouxiang12138-dotcom/PengVIn-dualcaption/releases/tag/v1.1.0) 的 **Assets** 下载 [Linux 安装脚本](https://github.com/zhouxiang12138-dotcom/PengVIn-dualcaption/releases/download/v1.1.0/PengVIn-dualcaption-1.1.0-linux-x86_64.sh) 和 [SHA256SUMS](https://github.com/zhouxiang12138-dotcom/PengVIn-dualcaption/releases/download/v1.1.0/SHA256SUMS)，放在同一目录。在该目录打开终端，用普通用户执行以下命令。

```bash
sha256sum -c SHA256SUMS && bash PengVIn-dualcaption-1.1.0-linux-x86_64.sh
```

首次安装需联网下载约 **200 MB**，建议预留 **1.5 GB** 空间。安装器在本机编译程序，准备独立的 Python 3.12 环境、识别和翻译模型，并执行自检。只有缺少系统依赖时才会请求管理员授权。

**没开游戏也能预览。** 在 KDE 应用菜单中找到「PengVIn 中英双字幕」，右键选择「预览英文字幕」，确认英文位置和字号。

### 2. 选择游戏窗口

1. 通过 **PengVIn 启动器**启动 **GTA VI**，在游戏内打开**简体中文字幕**，先切换到准备使用的全屏或无边框模式。
2. 从 KDE 应用菜单打开 **PengVIn 中英双字幕**。程序会等待游戏画面就绪，也可右键托盘图标选择「立即选择窗口」。
3. 在 KDE 共享对话框中选择**正在显示游戏画面的窗口**，避开 PengVIn 启动器窗口和虚拟显示器。出现中文对白时，英文会显示在下方。

### 3. 调整与排查

| 遇到的情况 | 可以这样做 |
| --- | --- |
| 英文字号不合适 | 右键托盘 →「英文字号」，在 16、18、20、22、24 px 中选择 |
| 切换全屏后字幕停了 | 右键托盘 →「重新选择游戏窗口」，重新授权当前窗口 |
| 有中文却没有英文 | 开启「实时调试」，查看帧率、识别区域、文字和置信度，再检查离线翻译开关 |
| 只想显示自己的译文 | 准备[本地字幕表](#本地字幕表)，关闭「词库未命中时使用离线翻译」 |
| 安装中断 | 查看 `${XDG_STATE_HOME:-$HOME/.local/state}/pengvin-dualcaption-install.log` |

## 本地字幕表

发行版已经准备好示例表。要使用自己的译文，将 UTF-8 编码的 `index.tsv` 和可选的 `extra.tsv` 放进安装目录，退出并重新打开助手。每行用一个制表符分隔中文键和英文译文。中文键仅保留汉字，至少三个字，尽量避免同键多译。

```text
我们现在就出发吧	Let's head out now.
```

<details>
<summary>从已有的 DualCaption 数据库生成字幕表</summary>

请只使用有权读取的本地资源。在脚本所在目录备份已有字幕表，再将下方路径替换为本地数据库路径。脚本只读打开数据库，会覆盖同名输出文件。

```bash
python build_index.py /path/to/story.db /path/to/timed-example.db
python build_extra.py /path/to/story.db
```

第一条命令读取 `cue(src,dest)` 中以 `z` 开头的记录。没有时间轴库时可省略第二个路径。第二条命令可选，读取剧情库的 `parallel(zh,en)`，为主表缺少的短句和部分有多种译法的对白生成 `extra.tsv`。遇到多种译法时选取出现次数最多且至少出现两次的译文，仍可能与实际场景有出入。

</details>

## 测试与限制

v1.1.0 增加短句和双行对白识别，保留汉字间的数字与英文字母。字幕字形稳定时复用译文，最多 550 毫秒后重新识别。画面变化、字幕增减行或切换翻译选项都可能提前触发识别。引擎超时后会结束卡住的进程，后续请求按 0.25 到 4 秒的退避间隔重试。

新版在合成画面上测试了单字、双字、快速换句、两行独立对白、跨行长句和带编号的对白。极短句缺少语境，机器翻译可能不准确。下文的游戏窗口验证来自早期版本。

v1.0.1 仅复制字幕区域，各轮识别共用同一份图像。黑屏和画面变化检测仍在整帧范围内稀疏采样。以 4K、每像素 4 字节、每秒处理 8.7 帧估算，送入识别线程的图像数据从 288.65 MB/s 降到 52.60 MB/s。此数值不含采样、格式转换和 OCR 开销。

v1.0.0 安装自检在 **720p、1080p 和 1440p** 三种分辨率下都识别出了同一句合成对白。离线翻译、升级和卸载也通过了独立测试，升级与卸载后字幕表和外观设置的校验值保持一致。

在 KDE Wayland 的 1920×1080 游戏窗口中，已验证窗口捕获、词库匹配、离线翻译和字幕显示与隐藏。合成样例只能验证处理流程，无法代表全剧情准确率。程序主要扫描画面高度的 72% 至 96%，极短对白、复杂背景或偏离底部的字幕仍可能漏读。暗场和多行对白也可能影响背景透明度估算。

<details>
<summary>命令行选项与背景透明度测试</summary>

在安装目录或编译目录中运行。

| 命令 | 功能 |
| --- | --- |
| `./captions --window` | 跳过启动检测，立即选择游戏窗口 |
| `./captions --screen` | 改为共享游戏所在的实体显示器 |
| `./captions --debug` | 查看帧率、识别区域、中英文、置信度和悬浮窗状态 |
| `./captions --demo` | 预览英文样式和位置 |
| `./captions --test` | 在三种分辨率下识别合成测试句 |
| `./captions --bench` | 每种分辨率最多抽取本地索引中的 20 条进行合成测试 |

在源码仓库根目录可单独运行背景不透明度测试。

```bash
g++ -std=c++20 -fPIC -I. tests/alpha.cpp -o /tmp/pengvin-alpha-test $(pkg-config --cflags --libs Qt6Gui)
/tmp/pengvin-alpha-test
```

</details>

## 数据与隐私

运行时，画面识别和翻译均在本机进行。为判断何时请求选窗，程序会读取本机进程名、启动参数及 PengVIn 运行日志。实时调试面板会显示识别到的文字，分享桌面或提交问题截图时请留意隐私。

默认安装目录为 `~/.local/share/pengvin-dualcaption-release/app`。设置了 `XDG_DATA_HOME` 时，以该路径替代 `~/.local/share`。

| 文件 | 用途 |
| --- | --- |
| `index.tsv`、`extra.tsv` | 本地主表和补充字幕表 |
| `.grams-v1` | 大型主表的本地索引缓存，主表变化或校验失败时自动重建，可删除 |
| `appearance.ini` | 英文字号与背景不透明度估算值 |
| `offline/` | 本地 Python 环境、识别与翻译模型 |

**更新**时先从托盘退出，再运行安装器。安装器会保留上述字幕表和外观设置，首次安装也会尝试从同级 `PengVIn-dualcaption` 目录复制这些文件。

**卸载**时先退出程序，右键应用快捷方式选择「卸载双字幕」，或执行下方命令。字幕表和外观设置将保留在安装目录的上一级。

```bash
bash "${XDG_DATA_HOME:-$HOME/.local/share}/pengvin-dualcaption-release/app/packaging/uninstall.sh"
```

## 从源码构建

<details>
<summary>编译、预览和创建 KDE 快捷方式</summary>

目标环境为 CachyOS 或 Arch Linux、KDE Plasma Wayland、PipeWire、WirePlumber 和 KDE 桌面门户。请在可写的仓库根目录执行以下命令。

```bash
sudo pacman -S --needed base-devel python qt6-base layer-shell-qt tesseract tesseract-data-chi_sim noto-fonts-cjk gstreamer gst-plugins-base gst-plugin-pipewire xdg-desktop-portal-kde
./build.sh
cp /usr/share/tessdata/chi_sim.traineddata .
test -f index.tsv || cp example.txt index.tsv
./captions --test
./captions --demo
```

示例表只有一句测试对白。游戏中使用时，建议准备本地字幕表并安装离线引擎。即使只使用机器翻译，当前版本仍需要有效的 `index.tsv` 和中文语言包。

可选的应用菜单快捷方式指向当前构建目录。移动目录后需重新生成。

```bash
mkdir -p ~/.local/share/applications
sed "s|@CAPTIONS@|$PWD/captions|g" pengvin-captions.desktop.in > ~/.local/share/applications/pengvin-captions.desktop
```

</details>

<details>
<summary>为源码版安装离线引擎（发行版已包含）</summary>

准备带 pip 和 venv 的 Python 3.12 以及 curl。以下命令在 Linux x86-64 上测试，首次安装需要联网下载 Python 依赖和模型。脚本核对模型包的 SHA-256，并在安装前启动本地进程自检。请保留用于安装的 Python 3.12 解释器。

```bash
python3.12 offline/setup.py
```

若系统 Python 版本不同，也可用 uv 建立独立的安装环境。

```bash
uv venv --python 3.12 --seed .venv
.venv/bin/python offline/setup.py
```

安装目录为 `offline/`，已有运行环境时脚本会停止，避免覆盖。未安装时仍可使用 Tesseract 和本地词库。识别结果需达到置信度和位置要求，置信度低于 96 的候选还需连续两帧一致。右键托盘可关闭这项功能。

</details>

## 第三方声明

- 本项目适配 DualCaption 的本地数据格式，保留相应的 [MIT 许可声明](LICENSE.DualCaption)。
- 离线识别模型来自 RapidOCR 包内的 PP-OCRv4。翻译使用 Argos Translate 打包的中文到英文 OPUS-MT 1.9 模型，由 Jörg Tiedemann 和 Santhosh Thottingal 等人开发。其模型声明标注 [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)，安装后见 `offline/mt/README.md`。
- 模型、外部依赖、游戏字幕及其他数据的权利归各自权利人所有。

本项目为非官方工具，与 Rockstar Games 无隶属关系。
