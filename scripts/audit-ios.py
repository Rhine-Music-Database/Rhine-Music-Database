"""检查最终 iOS 应用的架构、平台、资源和动态依赖；不代替真机功能验收。"""

import json
import ctypes
import os
import pathlib
import plistlib
import re
import subprocess
import sys

from audit_licenses import audit_opencc
from audit_render import audit_render

if not __debug__:
    raise RuntimeError("iOS audits require Python assertions")

app = pathlib.Path(sys.argv[1]).resolve()
simulator = "--simulator" in sys.argv
expected_platform = "IOSSIMULATOR" if simulator else "IOS"
info = plistlib.loads((app / "Info.plist").read_bytes())
distribution = {}
if "--distribution" in sys.argv:
    manifest = pathlib.Path(sys.argv[sys.argv.index("--distribution") + 1])
    distribution = json.loads(manifest.read_text(encoding="utf-8"))
store = distribution.get("profile") == "appstore"
musickit = store and "--siren-test" not in sys.argv
mock = "--mock" in sys.argv
local = "--local" in sys.argv
bundle_id = sys.argv[sys.argv.index("--bundle-id") + 1] if "--bundle-id" in sys.argv else "top.mikequ.rhinemusic"
product = "RhineMusicDatabase"
assert info["CFBundleIdentifier"] == (bundle_id if store else "rhine.music.database")
assert info["CFBundleExecutable"] == product
binary = (app / product).read_bytes()
audit_render(binary, "iOS")
archive = app.parents[2].suffix == ".xcarchive"
live_music = musickit and not (mock or local)
cmake_release = app.parent.name == "Release" and (app.parents[1] / f"{product}.xcodeproj").is_dir()
if store and (archive or (live_music and cmake_release)):
    def uuids(file):
        assert file.is_file(), f"Missing archive file: {file}"
        output = subprocess.check_output(["xcrun", "dwarfdump", "--uuid", file], text=True)
        entries = set(re.findall(r"^UUID: ([0-9A-Fa-f-]{36}) \(([^)]+)\)", output, re.MULTILINE))
        assert entries, f"No Mach-O UUID in {file}"
        return entries

    sdk = "iphonesimulator" if simulator else "iphoneos"
    symbols = app.parents[2] / "dSYMs" if archive else app.parents[1] / "build" / f"Release-{sdk}"
    dwarf = symbols / (app.name + ".dSYM") / "Contents/Resources/DWARF" / product
    expected, actual = uuids(app / product), uuids(dwarf)
    assert expected == actual, f"dSYM mismatch: app {expected}, dSYM {actual}"
    if live_music:
        # UUID 相同也可能丢失行号。逐一检查公共层、原生桥接和播放静态库。
        sources = subprocess.check_output(
            ["xcrun", "dwarfdump", "--show-sources", dwarf], text=True
        ).splitlines()
        for unit in (
            "apple-music/Catalog.cpp",
            "apple-music/SongInfo.cpp",
            "apple-music/ImportJob.cpp",
            "appstore/MusicKit/AppleMusic.cpp",
            "appstore/MusicKit/LiveMusicKitService.swift",
            "src/AppleAudioPlayer.mm",
            "src/AudioOutputFormatIOS.mm",
        ):
            assert any(
                source.endswith(unit) for source in sources
            ), f"Missing Apple Music debug information: {unit}"

if store:
    camera = info.get("NSCameraUsageDescription")
    assert isinstance(camera, str) and camera.strip(), "ITMS-90683: missing NSCameraUsageDescription"
    encryption = os.environ.get("ITS_APP_USES_NON_EXEMPT_ENCRYPTION", "")
    assert info.get("ITSAppUsesNonExemptEncryption") is {"YES": True, "NO": False, "": None}[encryption]
    assert "UILaunchScreen" in info and info["MinimumOSVersion"] == "18.0"
    assert set(info["UIDeviceFamily"]) == {1, 2}
    assert info["CFBundleIcons~ipad"]["CFBundlePrimaryIcon"]["CFBundleIconName"] == "AppIcon"
    for module in ("Core", "Gui"):
        sdk_manifest = app / f"Qt{module}Privacy.bundle/PrivacyInfo.xcprivacy"
        assert plistlib.loads(sdk_manifest.read_bytes())["NSPrivacyAccessedAPITypes"]
    for fixture in ("MockLibrary.json", "EchoTone.wav"):
        assert (app / fixture).is_file() == mock, fixture
    assert info["CFBundleName"] == info["CFBundleDisplayName"] == "Track 0"
    if musickit:
        for marker in ("autoeq_catalog.json", "jaakkopasanen/AutoEq", "settings:autoeq"):
            for encoding in ("utf-8", "utf-16-le", "utf-16-be"):
                assert marker.encode(encoding) not in binary, marker
        purpose = info["NSAppleMusicUsageDescription"]
        assert "Apple Music" in purpose and "资料库" in purpose and "网易云" not in purpose
    assert not (app / "EchoAssets").exists()
    assert distribution["updater"] is False and distribution["sentry"] is False
    assert "CFBundleDocumentTypes" not in info and "UTExportedTypeDeclarations" not in info
    assert info["CFBundleIcons"]["CFBundlePrimaryIcon"]["CFBundleIconName"] == "AppIcon"
    assert (app / "Assets.car").is_file()
    privacy = plistlib.loads((app / "PrivacyInfo.xcprivacy").read_bytes())
    assert not privacy["NSPrivacyTracking"] and privacy["NSPrivacyAccessedAPITypes"]
    assert not (app / "RhineAssets/MusicBridge").exists()
    assert not (app / "Frameworks/NodeMobile.framework").exists()
    assert not any(app.rglob("*.cjs"))
    if musickit and not mock:
        assert b"Echo MusicKit bridge smoke passed" not in binary
else:
    plugin_type = "rhine.music.database.plugin-package"
    assert info.get("UISupportsDocumentBrowser") and info.get("LSSupportsOpeningDocumentsInPlace")
    assert any(
        plugin_type in value.get("LSItemContentTypes", [])
        for value in info.get("CFBundleDocumentTypes", [])
    ), "Missing iOS plugin package document handler"
    assert any(
        value.get("UTTypeIdentifier") == plugin_type
        and "rhineplugin" in value.get("UTTypeTagSpecification", {}).get("public.filename-extension", [])
        for value in info.get("UTExportedTypeDeclarations", [])
    ), "Missing iOS plugin package type declaration"
assert ("audio" in info.get("UIBackgroundModes", [])) == (not store or musickit)
assert bool(info.get("NSAppleMusicUsageDescription")) == musickit
landscape_orientations = {"UIInterfaceOrientationLandscapeLeft", "UIInterfaceOrientationLandscapeRight"}
phone_orientations = info["UISupportedInterfaceOrientations"]
assert set(phone_orientations) == {"UIInterfaceOrientationPortrait"} | landscape_orientations, (
    "iPhone must declare portrait and Duo landscape fallback"
)
ipad_orientations = info["UISupportedInterfaceOrientations~ipad"]
assert set(ipad_orientations) == landscape_orientations, "iPad must be landscape only"
assert info.get("UIRequiresFullScreen") is True
assert info.get("CADisableMinimumFrameDurationOnPhone") is True, "iPhone ProMotion refresh must be enabled"


def system_bundle_identifier(directory):
    """通过安装服务同源的 CFBundle 识别布局，避免只解析 plist 而漏掉系统拒绝。"""
    core = ctypes.CDLL(
        "/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation"
    )
    pointer = ctypes.c_void_p
    core.CFURLCreateFromFileSystemRepresentation.argtypes = [
        pointer,
        ctypes.c_char_p,
        ctypes.c_long,
        ctypes.c_bool,
    ]
    core.CFURLCreateFromFileSystemRepresentation.restype = pointer
    core.CFBundleCreate.argtypes = [pointer, pointer]
    core.CFBundleCreate.restype = pointer
    core.CFBundleGetIdentifier.argtypes = [pointer]
    core.CFBundleGetIdentifier.restype = pointer
    core.CFStringGetCString.argtypes = [
        pointer,
        ctypes.c_char_p,
        ctypes.c_long,
        ctypes.c_uint32,
    ]
    core.CFStringGetCString.restype = ctypes.c_bool
    core.CFRelease.argtypes = [pointer]
    encoded = os.fsencode(directory)
    url = core.CFURLCreateFromFileSystemRepresentation(
        None, encoded, len(encoded), True
    )
    if not url:
        return ""
    bundle = core.CFBundleCreate(None, url)
    try:
        if not bundle:
            return ""
        identifier = core.CFBundleGetIdentifier(bundle)
        buffer = ctypes.create_string_buffer(1024)
        if identifier and core.CFStringGetCString(
            identifier, buffer, len(buffer), 0x08000100
        ):
            return buffer.value.decode("utf-8")
        return ""
    finally:
        if bundle:
            core.CFRelease(bundle)
        core.CFRelease(url)


recognized_identifier = system_bundle_identifier(app)
assert recognized_identifier == info["CFBundleIdentifier"], (
    "Apple CFBundle cannot identify application"
)
assert not any(child.name.lower() == "resources" for child in app.iterdir()), (
    "Legacy bundle layout"
)
resources = app / "RhineAssets"
audit_opencc(resources)
bridge_files = [
    "MusicBridge/worker.cjs",
    "MusicBridge/ios-runtime.cjs",
    "MusicBridge/NODE-LICENSE",
    "third-party/nodejs-mobile/source.json",
]
if store:
    notice = (resources / "NOTICE").read_text(encoding="utf-8")
    assert "网易云" not in notice
    if musickit:
        assert "AutoEq" not in notice
    for name in ("boot-lettering-art.json", "misans-glyphs.json", "MiSans-license.pdf"):
        assert not (resources / name).exists(), name
    assert not list(resources.rglob("*MiSans*"))
    fonts = {"HarmonyOS_Sans_SC_" + weight + ".ttf" for weight in ("Light", "Regular", "Medium", "Bold")}
    fonts.add("LICENSE.txt")
    assert {file.name for file in (resources / "fonts").iterdir()} == fonts
    for font in fonts:
        original = pathlib.Path(__file__).resolve().parents[1] / "Assets/appstore/fonts" / font
        assert (resources / "fonts" / font).read_bytes() == original.read_bytes(), font
    for model in ("archive-assembly", "archive-cassette"):
        meshes = json.loads((resources / (model + ".json")).read_text())["meshes"]
        assert all(mesh["name"] != "Moulded_Lettering" for mesh in meshes), model
    for label in ("startup-voice-", "boot-tracks.json", "明日方舟", "Rhine MiSans", "网易云"):
        for encoding in ("utf-8", "utf-16-le", "utf-16-be"):
            assert label.encode(encoding) not in binary, label
else:
    bridge_files.append("RhineMiSans-regular.otf")
for name in ["slots.json"] + ([] if store else bridge_files):
    assert (resources / name).is_file(), f"Missing iOS resource: {name}"
assert not (resources / "MusicBridge/node").exists()
frameworks = app / "Frameworks"
ffmpeg = (
    "libavcodec",
    "libavformat",
    "libavutil",
    "libswresample",
    "libswscale",
)
if store:
    assert b"QDarwinMediaPlugin" in binary, "Missing native Apple media plugin"
    for file in app.rglob("*"):
        assert not file.name.lower().startswith(("ffmpeg", "libffmpeg", *ffmpeg)), file
for name in (() if store else ("NodeMobile", *ffmpeg)):
    assert (frameworks / f"{name}.framework" / name).is_file(), (
        f"Missing framework: {name}"
    )
sentry = frameworks / "SentryObjC.framework"
if distribution:
    for marker in (b"AppUpdater", b"update:check", b"/releases/latest/download/update.json"):
        assert (marker in binary) == distribution["updater"], marker
    assert (app / "PrivacyInfo.xcprivacy").exists() == (store or distribution["sentry"])
    for resource in (sentry, app / "SentryCocoa-LICENSE.md"):
        assert resource.exists() == distribution["sentry"], resource
    assert (b"SentryObjC.framework" in binary) == distribution["sentry"]
if sentry.exists():
    assert (app / "PrivacyInfo.xcprivacy").is_file(), "Missing iOS privacy manifest"
    plistlib.loads((app / "PrivacyInfo.xcprivacy").read_bytes())
    load_commands = subprocess.check_output(
        ["otool", "-l", str(app / product)], text=True
    )
    assert any(
        line.split()[:2] == ["path", "@executable_path/Frameworks"]
        for line in load_commands.splitlines()
    ), "Missing application framework runpath"
swift_runtime_required = False
executables = [app / product] + [
    folder / folder.stem for folder in frameworks.glob("*.framework")
]
for executable in executables:
    if store:
        data = binary if executable == app / product else executable.read_bytes()
        for marker in (b"QFFmpeg", b"ffmpegmediaplugin", b"_avcodec_", b"_avformat_", b"_av_aes_crypt"):
            assert marker not in data, f"Unexpected FFmpeg marker {marker} in {executable}"
    platform = subprocess.check_output(
        ["xcrun", "vtool", "-show-build", executable], text=True
    )
    assert f"platform {expected_platform}\n" in platform, (
        f"Wrong platform: {executable}"
    )
    architectures = subprocess.check_output(
        ["lipo", "-archs", executable], text=True
    ).strip()
    allowed_architectures = {"arm64", "x86_64"} if simulator else {"arm64"}
    assert "arm64" in architectures.split(), f"Missing arm64: {executable}"
    assert set(architectures.split()) <= allowed_architectures, executable
    dependencies = subprocess.check_output(
        ["otool", "-arch", "arm64", "-L", executable], text=True
    ).splitlines()[1:]
    if executable == app / product:
        assert any("/MusicKit.framework/MusicKit " in line for line in dependencies) == (musickit and not mock)
        if musickit and not (mock or local):
            assert any("/Translation.framework/Translation " in line for line in dependencies)
    for dependency in dependencies:
        library = dependency.strip().split(" (", 1)[0]
        if store:
            assert not any(name in library.lower() for name in (*ffmpeg, "ffmpeg")), library
        if "swift" in library.lower():
            assert (executable == sentry / "SentryObjC" or (musickit and executable == app / product)) and (
                library.startswith("/usr/lib/swift/libswift")
                or library == "/System/Library/Frameworks/SwiftUI.framework/SwiftUI"
                or (musickit and executable == app / product and
                    library in {"/System/Library/Frameworks/_Translation_SwiftUI.framework/_Translation_SwiftUI",
                                "/System/Library/Frameworks/_MusicKit_SwiftUI.framework/_MusicKit_SwiftUI",
                                "/System/Library/Frameworks/SwiftUICore.framework/SwiftUICore"})
            ), f"Unexpected Swift runtime: {executable}: {library}"
            swift_runtime_required = True
        assert library.startswith(("@rpath/", "/usr/lib/", "/System/Library/")), library
        if library.startswith("@rpath/"):
            assert (frameworks / library.removeprefix("@rpath/")).is_file(), library
for file in app.rglob("*"):
    assert file.name not in {
        "node_modules",
        "credentials.json",
        "cookies.json",
        ".DS_Store",
    }, file
report = {
    "platform": expected_platform,
    "system_bundle_identifier": recognized_identifier,
    "architecture": "arm64",
    "frameworks_checked": len(executables) - 1,
    "swift_runtime_required": swift_runtime_required,
    "device_functionality_verified": False,
}
print(json.dumps(report, indent=4))
