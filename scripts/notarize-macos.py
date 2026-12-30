"""在独立目录中签名、公证并验证 macOS 分发包，保留中断时的提交记录。"""

import json
import os
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ENTITLEMENTS = Path(__file__).resolve().parents[1] / "packaging/macos/entitlements.plist"


def run(*args):
    subprocess.run(args, check=True)


def identity():
    listing = subprocess.check_output(["security", "find-identity", "-v", "-p", "codesigning"], text=True)
    matches = re.findall(r'([A-F0-9]{40}) "Developer ID Application: ([^"]+)"', listing)
    team = os.getenv("RHINE_TEAM_ID")
    choices = [key for key, name in matches if not team or name.endswith(f"({team})")]
    if len(choices) != 1:
        sys.exit("需要唯一有效的 Developer ID Application 身份，多团队请设置 RHINE_TEAM_ID")
    return choices[0]


def is_macho(target):
    # file 对 Universal Binary 会按架构输出多行，直接检查 Mach-O 和 FAT 文件头。
    with target.open("rb") as stream:
        header = stream.read(4)
    magic = {0xFEEDFACE, 0xFEEDFACF, 0xCAFEBABE, 0xCAFEBABF}
    return any(int.from_bytes(header, order) in magic for order in ("big", "little"))


def sign_app(app):
    signer = identity()
    node = app / "Contents/Resources/MusicBridge/node"

    def sign(target):
        args = ["codesign", "--force", "--sign", signer, "--options", "runtime", "--timestamp"]
        if target in (node, app):
            args.extend(["--entitlements", ENTITLEMENTS])
        for attempt in range(5):
            result = subprocess.run([*args, target], stderr=subprocess.PIPE, text=True)
            if result.returncode == 0:
                print(f"Signed {target.name}", flush=True)
                return
            print(result.stderr, file=sys.stderr)
            transient = ("timestamp", "input/output error", "operation not permitted")
            if attempt == 4 or not any(message in result.stderr.lower() for message in transient):
                result.check_returncode()
            time.sleep(2**attempt)

    # 框架和应用的主二进制由 codesign 签整个 bundle 时一并签署。
    bundles = []
    files = []
    for target in app.rglob("*"):
        if target.is_symlink():
            continue
        if target.is_dir() and target.suffix in (".framework", ".app", ".xpc", ".appex"):
            bundles.append(target)
        elif target.is_file():
            files.append(target)

    executables = set()
    for bundle in [app, *bundles]:
        framework = bundle.suffix == ".framework"
        base = bundle if framework else bundle / "Contents"
        info = base / ("Resources/Info.plist" if framework else "Info.plist")
        name = plistlib.loads(info.read_bytes())["CFBundleExecutable"]
        executables.add((base / name if framework else base / "MacOS" / name).resolve())

    # 不依赖扩展名或可执行位，覆盖 QML 插件、Node 和崩溃报告工具。
    binaries = [item for item in files if is_macho(item) and item.resolve() not in executables]
    if node not in binaries:
        sys.exit("未找到 MusicBridge 的 Mach-O Node 运行时")
    with ThreadPoolExecutor(max_workers=3) as pool:
        list(pool.map(sign, binaries))
        frameworks = [item for item in bundles if item.suffix == ".framework"]
        for depth in sorted({len(item.parts) for item in frameworks}, reverse=True):
            list(pool.map(sign, [item for item in frameworks if len(item.parts) == depth]))
    for bundle in sorted(bundles, key=lambda item: -len(item.parts)):
        if bundle.suffix != ".framework":
            sign(bundle)
    sign(app)
    run("codesign", "--verify", "--deep", "--strict", "--verbose=2", app)


def archive(app, destination):
    run("ditto", "-c", "-k", "--sequesterRsrc", "--keepParent", app, destination)


def notary_credentials(profile=None):
    key_path = os.getenv("RHINE_NOTARY_KEY_PATH")
    key_id = os.getenv("RHINE_NOTARY_KEY_ID")
    issuer = os.getenv("RHINE_NOTARY_ISSUER_ID")
    api_fields = (key_path, key_id, issuer)
    if any(api_fields):
        if not all(api_fields):
            sys.exit("API Key 公证需同时设置 RHINE_NOTARY_KEY_PATH、RHINE_NOTARY_KEY_ID 和 RHINE_NOTARY_ISSUER_ID")
        return ["--key", key_path, "--key-id", key_id, "--issuer", issuer]
    return ["--keychain-profile", profile or os.getenv("RHINE_NOTARY_PROFILE", "notary-profile")]


def submit(work, profile=None):
    credentials = notary_credentials(profile)
    report = work / "submission.json"
    with report.open("w") as stream:
        result = subprocess.run(
            [
                "xcrun",
                "notarytool",
                "submit",
                work / "upload.zip",
                "--wait",
                "--output-format",
                "json",
                *credentials,
            ],
            stdout=stream,
        )
    print(report.read_text(), flush=True)
    response = json.loads(report.read_text() or "{}")
    if response.get("status") == "Invalid":
        run("xcrun", "notarytool", "log", response["id"], *credentials, work / "notary-log.json")
    result.check_returncode()
    if response.get("status") != "Accepted":
        sys.exit(f"公证未通过，请检查 {work}")


def finish(app, destination):
    run("xcrun", "stapler", "staple", app)
    run("xcrun", "stapler", "validate", app)
    package = app.parent / "stapled.zip"
    archive(app, package)
    unpacked = app.parent / "verify"
    run("ditto", "-x", "-k", package, unpacked)
    restored = unpacked / app.name
    run("codesign", "--verify", "--deep", "--strict", restored)
    run("xcrun", "stapler", "validate", restored)
    run("spctl", "--assess", "--type", "execute", "--verbose=4", restored)
    package.replace(destination)
    print(destination)


def main(source, destination):
    version = plistlib.loads((source / "Contents/Info.plist").read_bytes())["CFBundleShortVersionString"]
    expected = os.getenv("RHINE_VERSION") or "0.0.0"
    if version != expected.lstrip("v"):
        sys.exit("应用版本与 RHINE_VERSION 不一致，请重新构建")
    work = Path(tempfile.mkdtemp(prefix="notary-", dir=destination.parent))
    print(work, flush=True)
    app = work / source.name
    run("ditto", source, app)
    sign_app(app)
    archive(app, work / "upload.zip")
    submit(work, os.getenv("RHINE_NOTARY_PROFILE", "notary-profile"))
    finish(app, destination)
    shutil.rmtree(work / "verify")
    (work / "upload.zip").unlink()


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).absolute())
