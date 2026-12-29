"""Install optional CPU models and dependencies beside worker.py."""
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import venv
import zipfile

ROOT = Path(__file__).resolve().parent
OCR_SHA = "971d7d5f223a7a808662229df1ef69893809d8457d834e6373d3854bc1782cbf"
MT_SHA = "62e7af5a3a48b530e47b7b3e5c78c2de79073ecd815750d2bf3ab35b4a67da2d"


def verify(path, digest):
    with path.open("rb") as src:
        if hashlib.file_digest(src, "sha256").hexdigest() != digest:
            raise SystemExit(f"Checksum mismatch for {path.name}")


def install(tmp):
    pip = [sys.executable, "-m", "pip", "--disable-pip-version-check"]
    subprocess.run(pip + ["install", "--only-binary=:all:", "--no-compile",
                          "--target", str(tmp / "deps"), "-r",
                          str(ROOT / "requirements.txt")], check=True)
    subprocess.run(pip + ["download", "--no-deps", "--only-binary=:all:",
                          "--dest", str(tmp), "rapidocr_onnxruntime==1.4.4"], check=True)
    wheel = next(tmp.glob("rapidocr*.whl"))
    verify(wheel, OCR_SHA)
    with zipfile.ZipFile(wheel) as archive:
        name = "rapidocr_onnxruntime/models/ch_PP-OCRv4_rec_infer.onnx"
        (tmp / "rec.onnx").write_bytes(archive.read(name))
    package = tmp / "model.zip"
    subprocess.run(["curl", "-fLsS", "--retry", "2", "--max-time", "180",
                    "--proto", "=https", "-o", str(package),
                    "https://argos-net.com/v1/translate-zh_en-1_9.argosmodel"], check=True)
    verify(package, MT_SHA)
    with zipfile.ZipFile(package) as archive:
        for name in ("README.md", "metadata.json", "sentencepiece.model",
                     "model/config.json", "model/model.bin", "model/shared_vocabulary.json"):
            dst = tmp / "mt" / name
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_bytes(archive.read("translate-zh_en-1_9/" + name))
    venv.create(tmp / "python", symlinks=True, with_pip=False)
    shutil.copyfile(ROOT / "worker.py", tmp / "worker.py")
    reply = subprocess.check_output(
        [tmp / "python/bin/python3", "-ISB", tmp / "worker.py"], input=b"P\n")
    if b'"ok"' not in reply:
        raise SystemExit("Offline worker self-test failed")
    for name in ("deps", "rec.onnx", "mt", "python"):
        (tmp / name).rename(ROOT / name)


if __name__ == "__main__":
    if sys.version_info[:2] != (3, 12):
        raise SystemExit("Use Python 3.12 with pip")
    if any((ROOT / name).exists() for name in ("python", "deps", "mt", "rec.onnx")):
        raise SystemExit("Existing runtime found. Back it up and move it before reinstalling.")
    with tempfile.TemporaryDirectory(dir=ROOT) as directory:
        install(Path(directory))
    print("Offline engine ready")
