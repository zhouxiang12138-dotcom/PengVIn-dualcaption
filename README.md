# PengVIn 中英双字幕

在 KDE Plasma 的 Wayland 会话中识别游戏窗口下方的简体中文字幕，查找本地中英对照表，在中文上方显示英文。英文随对白更新，连续约 750 毫秒没有匹配时自动隐藏。

程序通过 KDE 的屏幕共享对话框获取授权，用 PipeWire 和 GStreamer 接收视频帧，使用 Tesseract 做本地 OCR。Qt 6 和 LayerShellQt 负责显示不抢焦点、允许鼠标穿透的悬浮窗。无需注入游戏进程或调用在线翻译服务。

## 在 CachyOS 或 Arch Linux 上构建

需要 KDE Plasma Wayland、PipeWire、WirePlumber 和 KDE 桌面门户。以下命令在仓库根目录执行。

```bash
sudo pacman -S --needed base-devel python qt6-base layer-shell-qt tesseract tesseract-data-chi_sim noto-fonts-cjk gstreamer gst-plugins-base gst-plugin-pipewire xdg-desktop-portal-kde
./build.sh
cp /usr/share/tessdata/chi_sim.traineddata .
cp example.txt index.tsv
./captions --test
./captions --demo
```

示例文件仅包含一句测试对白。请将程序放在当前用户可写的目录中，以便创建运行锁。

## 准备自己的字幕

仓库不含游戏台词、游戏文件或 OCR 模型。正常使用需要自行提供有权使用的字幕数据。把 UTF-8 格式的 `index.tsv` 放在 `captions` 旁边，每行一对，中间用一个制表符分隔。中文键只保留汉字，至少三个字。请为每个中文键提供唯一的英文译文。

也可使用本地 DualCaption SQLite 数据库生成索引。请把下面的示例路径替换为实际路径。脚本会覆盖当前目录中的 `index.tsv`。

```bash
python build_index.py /path/to/story.db /path/to/timed-example.db
```

脚本只读打开一个或多个数据库，读取 `cue(src, dest)` 里以 `z` 开头的中文记录，过滤空译文、过短和对应多种译文的条目。仅有剧情库时可省略第二个路径。

## 使用

1. 打开游戏，启用简体中文字幕，建议全屏或无边框全屏。
2. 启动 `./captions`，在 KDE 共享窗口中选择实际游戏画面，避开启动器和虚拟显示器。
3. 右键托盘图标可切换实时调试或退出。调试面板显示帧率、识别范围、文本、相似度、耗时、悬浮窗状态和错误。共享整个桌面时，其他人也可能看到这些信息。

| 命令 | 功能 |
| --- | --- |
| `./captions --debug` | 启动并显示实时调试面板 |
| `./captions --screen` | 改为共享显示器，选择游戏所在的实体屏幕 |
| `./captions --demo` | 短暂预览英文悬浮窗 |
| `./captions --test` | 在三个分辨率下识别合成测试句 |
| `./captions --bench` | 每种分辨率最多抽取索引中的 20 条合成字幕进行测试 |

可选的应用菜单快捷方式会指向当前构建目录。移动目录后请重新生成。

```bash
mkdir -p ~/.local/share/applications
sed "s|@CAPTIONS@|$PWD/captions|g" pengvin-captions.desktop.in > ~/.local/share/applications/pengvin-captions.desktop
```

## 识别范围和已知限制

- 默认扫描画面高度的 72% 至 96%，优先识别居中、带暗色轮廓的亮色字幕。字幕字号、背景和位置会影响 OCR。
- 依次尝试精确匹配、去除说话人前缀和有限的模糊匹配。相似度表示文本接近程度，不能衡量译文质量。词库缺少对应条目时不会自动翻译。
- 已在 CachyOS 和 KDE Wayland 上用模拟窗口验证 PipeWire 捕获、单行及双行识别、英文切换与隐藏。实际游戏剧情仍待验证。

## 第三方声明

本项目适配 DualCaption 的本地数据格式。仓库保留了 [DualCaption 的 MIT 许可声明](LICENSE.DualCaption)，适用于相应的第三方内容。游戏字幕和其他外部数据的权利归各自权利人所有。
