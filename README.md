# PengVIn 中英双字幕

在 KDE Plasma 的 Wayland 会话中，识别 PengVIn 游戏画面里的简体中文，在**中文下方**显示英文。程序优先查找本地中英对照表，安装可选的离线引擎后还可以翻译词库外的对白。

- 通过 KDE 屏幕共享对话框授权，使用 PipeWire 和 GStreamer 接收视频。无需修改游戏文件或注入进程。
- 默认使用 Tesseract。增强模式额外使用 PP-OCRv4 识别文字，用 OPUS-MT 在 CPU 上翻译。运行时画面和字幕仅在本机处理。
- 用 Qt 6 和 LayerShellQt 绘制鼠标穿透、无键盘焦点的悬浮窗。1080p 默认 24px，长句自动换行、缩小，约 750 毫秒没有匹配后隐藏。
- 共享游戏窗口时，程序根据多帧画面估算中文字幕的背景不透明度。首用从 50% 开始，样本充足后调整，字号和估算值保存在本地的 `appearance.ini`。

## 安装发行版

适用于 x86_64 的 Arch Linux 或 CachyOS，桌面环境为 KDE Plasma Wayland。在 [v1.0.0 发布页](https://github.com/zhouxiang12138-dotcom/PengVIn-dualcaption/releases/tag/v1.0.0) 下载同一版本的安装脚本和 `SHA256SUMS`，在下载目录打开终端，运行以下命令。

```bash
sha256sum -c SHA256SUMS && bash PengVIn-dualcaption-1.0.0-linux-x86_64.sh
```

请用普通用户运行。安装器只在缺少系统依赖时请求管理员授权。首次安装需联网下载约 200 MB，建议预留 1.5 GB 空间。安装器在本机编译，准备独立的 Python 3.12、识别和翻译模型，并执行自检。

在 KDE 应用菜单打开「PengVIn 中英双字幕」，进入游戏后按提示选择游戏窗口。发行版含一条示例字幕和离线翻译功能，不附带游戏字幕库。自有的 `index.tsv` 和 `extra.tsv` 放在安装目录中，重启程序后生效。

- 默认安装目录为 `~/.local/share/pengvin-dualcaption-release/app`。若设置了 `XDG_DATA_HOME`，以该目录替代 `~/.local/share`。
- 更新前从托盘退出程序，再运行安装器。会保留已有字幕表与 `appearance.ini`。首次安装也会尝试从同级 `PengVIn-dualcaption` 目录复制这些文件。
- 卸载时从托盘退出，右键应用快捷方式选择「卸载双字幕」。也可以运行下方命令。字幕表和外观设置保留在安装目录的上一级。
- 安装失败时查看 `${XDG_STATE_HOME:-$HOME/.local/state}/pengvin-dualcaption-install.log`。

```bash
bash "${XDG_DATA_HOME:-$HOME/.local/share}/pengvin-dualcaption-release/app/packaging/uninstall.sh"
```

## 构建和预览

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

## 准备本地字幕表

仓库不包含游戏台词或游戏数据库。可以自行准备有权使用的 UTF-8 文件 `index.tsv`，每行一个中文键、一个制表符和一条英文译文。中文键仅保留汉字，至少三个字，避免同键多译。

已有本地 DualCaption 数据库时，可以替换示例路径后生成两份表。以下命令会覆盖同名输出文件，原数据库只读打开。

```bash
python build_index.py /path/to/story.db /path/to/timed-example.db
python build_extra.py /path/to/story.db
```

第一条命令读取 `cue(src,dest)` 中以 `z` 开头的记录。没有时间轴库时可省略第二个路径。第二条命令可选，读取剧情库的 `parallel(zh,en)`，为主表缺少的短句和部分有多种译法的对白生成 `extra.tsv`。遇到多种译法时选取出现次数最多且至少出现两次的译文，仍可能与实际场景有出入。

## 安装离线识别和翻译引擎（可选）

准备带 pip 和 venv 的 Python 3.12 以及 curl。以下命令在 Linux x86-64 上测试，首次安装需要联网下载 Python 依赖和模型。脚本核对模型包的 SHA-256，并在安装前启动本地进程自检。请保留用于安装的 Python 3.12 解释器。

```bash
python3.12 offline/setup.py
```

若系统 Python 版本不同，也可用 uv 建立独立的安装环境。

```bash
uv venv --python 3.12 --seed .venv
.venv/bin/python offline/setup.py
```

安装目录为 `offline/`，已有运行环境时脚本会停止，避免覆盖。未安装时仍可使用 Tesseract 和本地词库。识别结果需达到置信度和位置要求，连续两帧一致后才触发机器翻译。右键托盘可关闭这项功能。

## 日常使用

1. 启动游戏，开启简体中文字幕，建议先切换全屏或无边框全屏。
2. 运行 `./captions`，等待游戏进程和窗口就绪。程序读取本机进程名、启动参数及 PengVIn 的运行日志来判断时机。也可选择托盘中的“立即选择窗口”。
3. 在 KDE 对话框选择显示实际游戏内容的窗口，避开启动器和虚拟显示器。切换全屏后如果视频流降速，程序可能再次请求选窗。
4. 右键托盘可调整字号、重新选窗、切换实时调试或退出。调试面板会显示识别到的文本，分享整个桌面时请留意。

| 命令 | 功能 |
| --- | --- |
| `./captions --window` | 跳过启动检测，立即选择游戏窗口 |
| `./captions --screen` | 改为共享游戏所在的实体显示器 |
| `./captions --debug` | 查看帧率、识别区域、中英文、置信度和悬浮窗状态 |
| `./captions --demo` | 预览英文样式和位置 |
| `./captions --test` | 在三种分辨率下识别合成测试句 |
| `./captions --bench` | 每种分辨率最多抽取本地索引中的 20 条进行合成测试 |

可选的应用菜单快捷方式指向当前构建目录。移动目录后需重新生成。

```bash
mkdir -p ~/.local/share/applications
sed "s|@CAPTIONS@|$PWD/captions|g" pengvin-captions.desktop.in > ~/.local/share/applications/pengvin-captions.desktop
```

## 验证与限制

已在 KDE Wayland 上验证 1920×1080 游戏窗口捕获、词库匹配、离线翻译和悬浮窗显示与隐藏。程序主要扫描画面高度的 72% 至 96%，适合底部居中的亮色字幕。复杂背景、极短对白和非标准位置仍可能导致漏句。机器译文可能不同于游戏原文。背景透明度由像素估算，暗场或多行字幕可能影响结果。

可独立测试合成背景的不透明度估算。

```bash
g++ -std=c++20 -fPIC -I. tests/alpha.cpp -o /tmp/pengvin-alpha-test $(pkg-config --cflags --libs Qt6Gui)
/tmp/pengvin-alpha-test
```

## 第三方声明

- 本项目适配 DualCaption 的本地数据格式，保留相应的 [MIT 许可声明](LICENSE.DualCaption)。
- 可选的识别模型来自 RapidOCR 包内的 PP-OCRv4。翻译使用 Argos Translate 打包的中文到英文 OPUS-MT 1.9 模型，由 Jörg Tiedemann 和 Santhosh Thottingal 等人开发。其模型声明标注 [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)，安装后见 `offline/mt/README.md`。
- 模型、外部依赖、游戏字幕及其他数据的权利归各自权利人所有。
