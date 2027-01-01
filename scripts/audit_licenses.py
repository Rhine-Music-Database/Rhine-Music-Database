"""核对随歌词字典分发的许可及来源声明。"""

from pathlib import Path


def audit_opencc(resources):
    source = Path(__file__).resolve().parents[1] / "licenses/OpenCC"
    for name in ("LICENSE", "NOTICE.txt"):
        packaged = resources / "third-party/OpenCC" / name
        assert packaged.is_file() and packaged.read_bytes() == (source / name).read_bytes(), (
            f"Missing or altered OpenCC attribution: {packaged}"
        )
