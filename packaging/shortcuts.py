"""Generate KDE launchers for the final location, even if it contains spaces."""
import os
from pathlib import Path
import subprocess
import sys

base = Path(sys.argv[1])
menu = base.parent / "applications"
name = "pengvin-dualcaption-release.desktop"
marker = "X-PengVIn-Managed=true"


def quoted(path):
    text = str(path)
    if any(c in text for c in "\n\r\t"):
        raise ValueError("Unsupported path")
    for c in ('\\', '"', '$', '`'):
        text = text.replace(c, '\\' + c)
    return '"' + text.replace('\\', '\\\\').replace('%', '%%') + '"'


def write(directory):
    target = directory / name
    if target.is_symlink() or (target.exists() and marker not in target.read_text()):
        raise SystemExit(f"Refusing to overwrite {target}")
    directory.mkdir(parents=True, exist_ok=True)
    program = quoted(base / "app" / "captions")
    target.write_text(f"""[Desktop Entry]
Type=Application
Name=PengVIn 中英双字幕
Comment=在游戏中文字幕下方显示英文
Exec={program}
Icon=preferences-desktop-locale
Terminal=false
Categories=Game;
Actions=Preview;Pick;Debug;Remove;
{marker}

[Desktop Action Preview]
Name=预览英文字幕
Exec={program} --demo

[Desktop Action Pick]
Name=立即选择窗口
Exec={program} --window

[Desktop Action Debug]
Name=实时调试
Exec={program} --debug

[Desktop Action Remove]
Name=卸载双字幕
Exec=/usr/bin/bash {quoted(base / "app" / "packaging" / "uninstall.sh")}
""", encoding="utf-8")
    target.chmod(0o755)


write(menu)
try:
    desktop = Path(subprocess.check_output(["xdg-user-dir", "DESKTOP"], text=True).strip())
    if desktop.is_absolute() and desktop != Path.home() and desktop.is_dir():
        write(desktop)
except (OSError, subprocess.CalledProcessError, SystemExit) as error:
    print(f"Desktop shortcut skipped: {error}", file=sys.stderr)
