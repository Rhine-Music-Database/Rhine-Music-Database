#!/usr/bin/env python3
"""检查 Android ELF 共享库是否满足 16 KB 页对齐。

Android 15 起支持 16 KB 内存页，所有共享库的 PT_LOAD 段都必须按
16 KB 的整数倍对齐，且 p_vaddr 与 p_offset 对 p_align 同余。脚本同时支持：
  * 单个 .so / 其他 ELF 文件；
  * 递归扫描目录下的 .so；
  * 直接读取 APK/AAB/ZIP 中的 lib/**/*.so（无需先解压到磁盘）。

用法：python3 scripts/check-android-16kb.py [PATH ...]
不传 PATH 时检查仓库里已经产出的 libnode、Qt kit、staging 与 Flutter APK。
退出码：0 通过，1 产物不合格，2 用法或目标缺失。
"""

from __future__ import annotations

import pathlib
import struct
import sys
import zipfile

PAGE_SIZE = 16 * 1024
PT_LOAD = 1
ELF_MAGIC = b"\x7fELF"
ROOT = pathlib.Path(__file__).resolve().parent.parent


def _unpack(fmt: str, data: bytes, offset: int) -> tuple[int, ...]:
    size = struct.calcsize(fmt)
    if offset < 0 or offset + size > len(data):
        raise ValueError("ELF 头或程序头被截断")
    return struct.unpack_from(fmt, data, offset)


def elf_load_segments(data: bytes) -> list[tuple[int, int, int]]:
    """返回所有 PT_LOAD 段 (p_offset, p_vaddr, p_align)。"""
    if len(data) < 52 or data[:4] != ELF_MAGIC:
        raise ValueError("不是 ELF 文件")
    elf_class = data[4]
    data_encoding = data[5]
    if data_encoding not in (1, 2):
        raise ValueError("未知的 ELF 字节序")
    endian = "<" if data_encoding == 1 else ">"

    if elf_class == 2:
        if len(data) < 64:
            raise ValueError("ELF64 头被截断")
        e_phoff = _unpack(endian + "Q", data, 32)[0]
        e_phentsize = _unpack(endian + "H", data, 54)[0]
        e_phnum = _unpack(endian + "H", data, 56)[0]
        if e_phentsize < 56:
            raise ValueError(f"ELF64 程序头大小异常: {e_phentsize}")
    elif elf_class == 1:
        e_phoff = _unpack(endian + "I", data, 28)[0]
        e_phentsize = _unpack(endian + "H", data, 42)[0]
        e_phnum = _unpack(endian + "H", data, 44)[0]
        if e_phentsize < 32:
            raise ValueError(f"ELF32 程序头大小异常: {e_phentsize}")
    else:
        raise ValueError(f"未知的 ELF class: {elf_class}")

    if e_phnum == 0:
        raise ValueError("ELF 没有程序头")
    if e_phoff + e_phentsize * e_phnum > len(data):
        raise ValueError("ELF 程序头表被截断")

    loads: list[tuple[int, int, int]] = []
    for index in range(e_phnum):
        base = e_phoff + index * e_phentsize
        if elf_class == 2:
            p_type, _p_flags, p_offset, p_vaddr, _p_paddr, _p_filesz, _p_memsz, p_align = (
                _unpack(endian + "IIQQQQQQ", data, base)
            )
        else:
            p_type, p_offset, p_vaddr, _p_paddr, _p_filesz, _p_memsz, _p_flags, p_align = (
                _unpack(endian + "IIIIIIII", data, base)
            )
        if p_type == PT_LOAD:
            loads.append((p_offset, p_vaddr, p_align))
    if not loads:
        raise ValueError("ELF 没有 PT_LOAD 段")
    return loads


def elf_16kb_problems(data: bytes, label: str) -> list[str]:
    try:
        loads = elf_load_segments(data)
    except ValueError as error:
        return [f"{label}: {error}"]

    problems: list[str] = []
    for index, (offset, vaddr, align) in enumerate(loads):
        if align < PAGE_SIZE or align % PAGE_SIZE != 0:
            problems.append(
                f"{label}: LOAD[{index}] align={align:#x}，要求 >= 0x4000 且为 0x4000 的整数倍"
            )
            continue
        if (vaddr - offset) % align != 0:
            problems.append(
                f"{label}: LOAD[{index}] 的 vaddr({vaddr:#x})-offset({offset:#x}) "
                f"未按 align={align:#x} 对齐"
            )
    return problems


def check_file(path: pathlib.Path) -> tuple[int, list[str]]:
    problems = elf_16kb_problems(path.read_bytes(), str(path))
    return 1, problems


def check_directory(path: pathlib.Path) -> tuple[int, list[str]]:
    files = sorted(item for item in path.rglob("*.so") if item.is_file())
    problems: list[str] = []
    for file in files:
        problems.extend(elf_16kb_problems(file.read_bytes(), str(file)))
    return len(files), problems


def check_zip(path: pathlib.Path) -> tuple[int, list[str]]:
    problems: list[str] = []
    entries: list[str] = []
    try:
        with zipfile.ZipFile(path) as archive:
            entries = sorted(
                name
                for name in archive.namelist()
                if name.endswith(".so")
                and ("lib/" in name)
                and not name.startswith(("assets/", "res/"))
            )
            if not entries:
                return 0, [f"{path}: 压缩包内没有 lib/**/*.so"]
            for name in entries:
                problems.extend(elf_16kb_problems(archive.read(name), f"{path}:{name}"))
    except (OSError, zipfile.BadZipFile) as error:
        return 0, [f"{path}: 无法读取 ZIP/APK: {error}"]
    return len(entries), problems


def default_targets() -> list[pathlib.Path]:
    candidates = [
        ROOT / "output/native/arm64-v8a/libnode.so",
        ROOT / "output/dependencies/node-mobile/bin/arm64-v8a/libnode.so",
        ROOT / "output/dependencies/qt-android",
        ROOT / "output/qt-android-flutter/Qt/android-build/libs/arm64-v8a",
    ]
    candidates.extend(sorted((ROOT / "build/app/outputs/flutter-apk").glob("*.apk")))
    return [
        path
        for path in candidates
        if path.is_file() or (path.is_dir() and any(path.rglob("*.so")))
    ]


def main(argv: list[str]) -> int:
    raw_targets = argv[1:]
    if raw_targets:
        targets = [pathlib.Path(item).expanduser() for item in raw_targets]
    else:
        targets = default_targets()
        if not targets:
            print(
                "没有找到可检查的 Android 产物；先构建，或显式传入 .so/目录/APK 路径。",
                file=sys.stderr,
            )
            return 2

    checked = 0
    problems: list[str] = []
    for target in targets:
        if not target.exists():
            problems.append(f"{target}: 路径不存在")
            continue
        if target.is_dir():
            count, target_problems = check_directory(target)
            if count == 0:
                problems.append(f"{target}: 目录下没有 .so")
            checked += count
            problems.extend(target_problems)
        elif target.suffix.lower() in {".apk", ".aab", ".zip"} or zipfile.is_zipfile(target):
            count, target_problems = check_zip(target)
            checked += count
            problems.extend(target_problems)
        else:
            count, target_problems = check_file(target)
            checked += count
            problems.extend(target_problems)

    if checked == 0 and not problems:
        problems.append("没有找到任何 .so 库")
    if problems:
        print(
            f"16 KB ELF alignment failed: {len(problems)} problem(s):",
            file=sys.stderr,
        )
        for problem in problems:
            print(f"  - {problem}", file=sys.stderr)
        return 1
    print(f"16 KB ELF alignment OK: {checked} libraries")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
