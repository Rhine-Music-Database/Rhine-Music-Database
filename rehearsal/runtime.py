"""Prepare RHINE's per-user analysis environment using the verified native uv."""
import argparse
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import platform
import subprocess
import sys

HERE = Path(__file__).resolve().parent
HOME = Path.home() / ".rhine-rehearsal"
INSTALL_TIMEOUT = 300


def cache_dir():
    return HOME / "sessions"


def _python(folder):
    return folder / ("Scripts/python.exe" if sys.platform == "win32" else "bin/python")


def _ready(folder):
    python = _python(folder)
    return (folder / "ready").is_file() and python.is_file() and os.access(python, os.X_OK)


def _environment():
    # The original key hashed raw requirements bytes. Releases built on
    # different hosts used both line endings, so look for either old key.
    requirements = (HERE / "requirements.txt").read_bytes()
    if not requirements:
        raise FileNotFoundError("找不到音乐工作室组件依赖清单")
    lf = requirements.replace(b"\r\n", b"\n")
    crlf = lf.replace(b"\n", b"\r\n")
    candidates = (crlf, lf) if sys.platform == "win32" else (lf, crlf)
    folders = [HOME / ("engine-" + hashlib.sha256(data).hexdigest()[:12]) for data in candidates]
    return next((folder for folder in folders if _ready(folder)), folders[0])


@contextmanager
def _install_lock():
    # Also guard standalone invocations and installer children that outlive
    # their GUI. The OS drops this lock even if the installer crashes.
    with (HOME / "runtime.lock").open("a+b") as lock:
        try:
            if os.name == "nt":
                import msvcrt
                lock.seek(0)
                msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as exc:
            raise RuntimeError("另一个进程正在安装音乐工作室组件，请稍后重试") from exc
        yield


def install(uv):
    folder = _environment()
    if _ready(folder):
        return 0
    if os.environ.get("POLYTRACK_OFFLINE") == "1":
        raise RuntimeError("离线模式下无法安装音乐工作室组件")
    machine = platform.machine().lower().replace("amd64", "x86_64").replace("aarch64", "arm64")
    bootstrap = json.loads((HERE / "bootstrap.json").read_text(encoding="utf-8"))
    target = bootstrap["platforms"].get(f"{sys.platform}-{machine}")
    if not target:
        raise RuntimeError(f"尚无适配此平台的音乐工作室组件 · {sys.platform} {machine}")
    if not uv.is_absolute() or not uv.is_file():
        raise ValueError("需要播放器已校验的 uv 可执行文件绝对路径")

    HOME.mkdir(exist_ok=True, mode=0o700)
    env = dict(os.environ, UV_PYTHON_INSTALL_DIR=str(HOME / "python"), UV_PYTHON_INSTALL_BIN="0")
    env.update(UV_HTTP_TIMEOUT="60", UV_HTTP_RETRIES="2")
    for name in ("PYTHONHOME", "PYTHONPATH", "VIRTUAL_ENV", "CONDA_PREFIX"):
        env.pop(name, None)

    def run(*args):
        try:
            subprocess.run([uv, "--no-config", "--no-cache", *args], check=True, env=env,
                           timeout=INSTALL_TIMEOUT, stderr=subprocess.PIPE,
                           creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        except subprocess.TimeoutExpired as exc:
            raise RuntimeError("安装音乐工作室组件超时，请检查网络后重试") from exc

    # Retry partial installations in place. Never mark a failed install ready.
    with _install_lock():
        if _ready(folder):
            return 0
        (folder / "ready").unlink(missing_ok=True)
        run("venv", "--managed-python", "--allow-existing", "--python", target["python"], folder)
        run("pip", "install", "--require-hashes", "--only-binary", ":all:", "--python", _python(folder),
            "-r", HERE / "requirements.txt")
        if not _python(folder).is_file() or not os.access(_python(folder), os.X_OK):
            raise FileNotFoundError("音乐工作室组件安装后未找到解释器")
        (folder / "ready").touch()
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--uv", type=Path, required=True, help="Absolute path to RHINE's verified uv")
    args = parser.parse_args()
    try:
        return install(args.uv)
    except subprocess.CalledProcessError as exc:
        print(f"分析组件安装失败，安装程序返回 {exc.returncode}，请检查网络和磁盘空间", file=sys.stderr)
        return 1
    except (OSError, ValueError, RuntimeError) as exc:
        print(exc, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
