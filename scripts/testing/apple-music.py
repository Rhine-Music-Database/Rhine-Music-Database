"""macOS P0 离线验收。在两种发行版的资源准备完毕后，从仓库根目录运行。"""

import argparse
import difflib
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import sqlite3
import subprocess
import tempfile
import time
import xml.etree.ElementTree as ET

SOURCE = Path("Qt/tests/apple-music")
BUILD = Path("output/apple-p0")
RESULTS = Path("output/test-results/apple-music")
WEB = Path("Qt/community/MusicKitJS")
CTESTS = (
    "apple_music_core",
    "apple_music_catalog",
    "apple_music_import",
    "apple_music_write",
    "apple_music_song_info",
    "qt_community_web_music",
    "qt_community_web_import_index",
    "community_musickit_js",
    "community_musickit_js_session",
    "community_web_song_info",
    "qt_storage_regression",
)
SWIFT = (
    "Resources",
    "MusicService",
    "PlaybackState",
    "LocalLibrary",
    "LibraryWrites",
    "AppleMusicImportBackend",
    "Catalog",
)
# 共享执行器上只拦截数量级退化。精细的 5% 检查使用同机保存的 --compare 报告。
# (每批调用次数, 每次 P95 纳秒上限)
BUDGETS = {
    "normalize": (100, 250_000),
    "lrc": (20, 500_000),
    "ttml": (20, 500_000),
    "match": (5, 12_000_000),
    "cache": (100, 150_000),
    "hud": (1, 12_000_000),
}


def require(ok, reason):
    if not ok:
        raise AssertionError(reason)


def load(path):
    return json.loads(path.read_text(encoding="utf-8"))


def save(path, data):
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def run(*args, env=None, timeout=180, reject=None):
    print("+", *args, flush=True)
    result = subprocess.run(args, env=env, timeout=timeout, text=True, capture_output=bool(reject))
    if reject:
        require(
            result.returncode != 0 and reject in result.stdout + result.stderr,
            f"未检出指定故障 {reject}: {result.stdout[-300:]} {result.stderr[-300:]}",
        )
    else:
        result.check_returncode()


def equal(label, actual, expected):
    def lines(obj):
        return json.dumps(obj, sort_keys=True, indent=2, ensure_ascii=False).splitlines()

    diff = list(difflib.unified_diff(lines(expected), lines(actual), "expected", "actual", lineterm=""))
    require(not diff, label + "\n" + "\n".join(diff[:40]))


def cache_rows(path):
    # 测试进程退出后只读检查合成库。访问时间在读命中后可能被更新。
    require(path.is_file() and not Path(str(path) + "-wal").exists(), "合成缓存未完成落盘")
    with sqlite3.connect(path.resolve().as_uri() + "?mode=ro&immutable=1", uri=True) as db:
        rows = db.execute("SELECT namespace,provider,scope,version,request,payload,expires FROM cache_entry")
        return [
            (ns, provider, scope, version, request.hex(), json.loads(body), expires)
            for ns, provider, scope, version, request, body, expires in rows
        ]


def check_cache(edition, rows, start, end):
    native = edition == "native"
    expected = {
        "versioned": 300_000,
        "plain": 30_000,
        "album": 300_000,
        "fresh": 300_000,
        "auto": 86_400_000,
        "manual": 86_400_000,
    }
    # 来自迁移前两套缓存的合成条目，覆盖歌词来源、详情种类、歌单版本和账号隔离。
    legacy_keys = {
        "native": {
            "versioned": "0255d3744b202e99047272863156b1d0209fc56a8155c9b19294a602f60194f3b8",
            "plain": "0232b2138bdcd7dd546699106a1abc298c4af11ce14f3e783d8b171ac51c348f57",
            "album": "01cab8d88126895285847995e795612148ff3e6b837995221e926b1d0eb2e91b0d",
            "auto": "00c37e0e4504c1b3966104270e567101bffe86763d4ec05f89b85a30ce7caff08c",
            "manual": "00b4395f1967026c620c79a3e270c3055001e54c5e1a49cc60eed1f366fb310d3e",
            "fresh": "01508e01202acb44133559d279b0fd2f5553ee9d9ed4cdaa1ee194eb6c0c540df8",
        },
        "web": {
            "versioned": "754754c911500faafa01e5d919d7d71e8629bed2ee1209898615598924a4095b",
            "plain": "16f498fa1326dd46383421fc3fefe36b8c48f76e1f2368538a4a7171af47fd6c",
            "album": "ef7b5ef426ed995eedbcf39e7aee2263b8926fe8e5c7781d3d053ff7fe6f0033",
            "auto": "ffbf73a14d6b6c8507022a952aab77f3ea6bbfa3e2b964e9dceb0780da81dabe",
            "manual": "6760b1bcb5ceb80b97cbd9fed507b6c1048c6b1f75c6cbb85be5d5db23b4e5c7",
            "fresh": "6c000239917ae563118b1b9485ac4eec752bf378f59fedf60fb2ca3dd58b5ca3",
        },
    }
    seen = {}
    for ns, provider, scope, version, request, body, expires in rows:
        label = body["value"]["label"]
        require(label in expected and label not in seen, f"意外持久化或重复 {label}")
        require(request == legacy_keys[edition][label], f"旧缓存键不兼容 {edition} {label}")
        ttl = expected[label]
        group = "lyrics" if label in ("auto", "manual") else "metadata"
        key = (
            (group, "apple", "mock", "response-v1")
            if native
            else (
                "apple.web." + group,
                "apple.web",
                "fixture",
                "response-v1" if group == "lyrics" else "response-v2",
            )
        )
        require((ns, provider, scope, version) == key, f"缓存隔离错误 {edition} {label}")
        require(
            body["code"] == 200 and start <= body["expires"] - ttl <= end and start <= expires - ttl <= end,
            f"缓存有效期错误 {edition} {label}",
        )
        seen[label] = ttl
    equal("持久化白名单", seen, expected)
    return seen


def summarize(name, raw):
    # 公共目录层按一整页计时，独立于原有的单条 SDK 投影指标。
    batch, budget = (1, 5_000_000) if name.endswith(".catalog") else BUDGETS[name.split(".")[1]]
    samples = raw["ns"]
    require(
        raw["batch"] == batch and len(samples) == 101 and all(type(n) is int and n > 0 for n in samples),
        f"无效采样 {name}",
    )
    ordered = sorted(samples)
    stats = {f"p{p}": round(ordered[p] / batch, 2) for p in (50, 95, 99)}
    require(stats["p95"] <= budget, f"性能超出上限 {name} {stats}")
    return stats


def compare(report, reference):
    equal("对照环境不匹配", report["environment"], reference["environment"])
    equal("同机 HUD 图像变化", report["hud_png_sha256"], reference["hud_png_sha256"])
    equal("同机缓存策略变化", report["cache_ttl_ms"], reference["cache_ttl_ms"])
    exceeded = []
    # 旧版 P0 没有 C++ 目录层，其余指标必须完整。用新版作为参考时也要逐项比较整页耗时。
    groups = ["ns_per_operation"]
    if "catalog_page_ns" in reference:
        groups.append("catalog_page_ns")
    for group in groups:
        equal("性能项目变化", sorted(report.get(group, {})), sorted(reference[group]))
        for name, values in report[group].items():
            old = reference[group][name]["p95"]
            if values["p95"] > old * 1.05:
                exceeded.append(f"{name} {old} -> {values['p95']}")
    require(not exceeded, "同机 P95 变化超过 5%，需要复测排查 " + ", ".join(exceeded))


def build_configuration(directories):
    # 两个发行版可复用本机已有构建。保留全 Release 历史报告的格式，混合配置逐项标明。
    settings = {}
    for edition, directory in directories.items():
        cache = Path(directory) / "CMakeCache.txt"
        lines = cache.read_text(encoding="utf-8").splitlines()
        value = next(
            (line.partition("=")[2].strip() for line in lines if line.startswith("CMAKE_BUILD_TYPE:")), ""
        )
        require(value, f"无法确定 {edition} 的构建配置 {cache}")
        settings[edition] = value
    return "Release" if set(settings.values()) == {"Release"} else settings


def check_comparison(report):
    # 在真实基线的副本中逐项破坏结果，保证 --compare 会拒绝漏测、画面变化和同机退化。
    compare(report, report)
    images = dict(report["hud_png_sha256"])
    images["web.detail.light"] = "0" * 64
    ttl = dict(report["cache_ttl_ms"])
    ttl["native"] = dict(ttl["native"], album=1)
    timings = dict(report["ns_per_operation"])
    hidden = dict(timings)
    del hidden["web.cache"]
    timings["native.hud"] = dict(timings["native.hud"], p95=timings["native.hud"]["p95"] * 1.06)
    for changes, reason in (
        (dict(environment=dict(report["environment"], build="Debug-other")), "对照环境"),
        (dict(hud_png_sha256=images), "同机 HUD"),
        (dict(cache_ttl_ms=ttl), "同机缓存"),
        (dict(ns_per_operation=hidden), "性能项目"),
        (dict(ns_per_operation=timings), "同机 P95"),
    ):
        try:
            compare(dict(report, **changes), report)
        except AssertionError as error:
            require(reason in str(error), str(error))
        else:
            raise AssertionError("未检出对照异常 " + reason)
    with tempfile.TemporaryDirectory(dir=BUILD) as directory:
        root = Path(directory)
        paths = {name: root / name for name in ("web", "native", "mock")}
        for path in paths.values():
            path.mkdir()
            (path / "CMakeCache.txt").write_text("CMAKE_BUILD_TYPE:STRING=Release\n")
        equal("历史环境格式", build_configuration(paths), "Release")
        (paths["web"] / "CMakeCache.txt").write_text("CMAKE_BUILD_TYPE:STRING=RelWithDebInfo\n")
        equal(
            "混合环境",
            build_configuration(paths),
            dict(web="RelWithDebInfo", native="Release", mock="Release"),
        )
    print("已检出构建配置、HUD 图像变化、缓存策略变化、性能漏测和同机 P95 退化")


def check_inputs(build, edition):
    # 导出主应用实际依赖的输入；不扫描生成的清理命令或同一构建树里的测试目标。
    inputs = subprocess.check_output(
        ["ninja", "-C", build, "-t", "inputs", "RhineMusicDatabase"], text=True, timeout=30
    )
    files = {f for f in inputs.splitlines() if f.endswith((".cpp", ".mm", ".swift"))}
    web = edition == "web"
    store = edition in ("native", "mock", "local")
    live = edition in ("web", "native")
    require(any(f.endswith(".swift") for f in files) == store, f"{edition} Swift 构建隔离错误")
    for prefix, expected in (
        ("Qt/community/MusicKitJS/", web),
        ("Qt/appstore/MusicKit/", store),
        ("Qt/apple-music/", web or store),
        ("Qt/apple-music/Mutation.cpp", live),
        ("Qt/src/AppleImportSession.cpp", live),
        ("Qt/appstore/MusicKit/MockMusicKitService.swift", edition == "mock"),
        ("Qt/appstore/MusicKit/NativeSongRequests.cpp", edition == "native"),
    ):
        require(any("/" + prefix in "/" + f for f in files) == expected, f"{edition} 构建隔离错误 {prefix}")
    print("已检查主应用构建输入", edition)


def build(qt, probe):
    run(
        "cmake",
        "-S",
        ".",
        "-B",
        BUILD / "mock",
        "-G",
        "Ninja",
        f"-DCMAKE_PREFIX_PATH={qt}",
        "-DCMAKE_BUILD_TYPE=Release",
        "-DRHINE_DISTRIBUTION=appstore",
        "-DRHINE_PACKAGE_APP=OFF",
        "-DUSE_MUSICKIT_MOCK=ON",
        "-DRHINE_MAC_BUNDLE_ID=org.rhine.tests.applep0",
    )
    run("cmake", "--build", BUILD / "mock", "--target", "RhineAppleBaseline", "--parallel", "4", timeout=1200)
    run(
        "cmake",
        "--build",
        "output/qt-build",
        "--target",
        "RhineAppleMusicChecks",
        "RhineAppleCatalogChecks",
        "RhineAppleImportChecks",
        "RhineAppleMutationChecks",
        "RhineAppleSongInfoChecks",
        "RhineWebSongChecks",
        "RhineWebMusicChecks",
        "RhineMusicWebHost",
        "RhineStorageRegression",
        "--parallel",
        "4",
        timeout=900,
    )
    edit = BUILD / "PlaylistEdit.o"
    run("clang++", "-std=c++20", "-O2", "-c", "Qt/apple-music/PlaylistEdit.cpp", "-o", edit)
    run(
        "swiftc",
        "-O",
        "-D",
        "RHINE_PLAYLIST_EDIT",
        "-import-objc-header",
        "Qt/appstore/MusicKit/MusicKitRules.h",
        edit,
        "-lc++",
        *(Path("Qt/appstore/MusicKit") / (name + ".swift") for name in SWIFT),
        "Qt/tests/MusicKitChecks.swift",
        "-o",
        probe,
    )
    run(probe)
    native_import = BUILD / "NativeImportChecks"
    run(
        "swiftc",
        "-D",
        "RHINE_NATIVE_IMPORT_CHECKS",
        "Qt/appstore/MusicKit/Resources.swift",
        "Qt/appstore/MusicKit/AppleMusicImportBackend.swift",
        "Qt/tests/MusicKitChecks.swift",
        "-o",
        native_import,
    )
    run(native_import)


def check_hud(temp, edition):
    # 原生 Mock 没有评论接口。它的标签宽度不能套用到正式版或社区版。
    tabs = (
        [("tab:overview", 872, 346.5), ("tab:history", 1218.5, 346.5)]
        if edition == "native"
        else [("tab:overview", 872, 297), ("tab:comments", 1169, 198), ("tab:history", 1367, 198)]
    )
    images = {}
    for page in ("detail", "album"):
        for theme in ("light", "dark"):
            name = f"{edition}.{page}.{theme}"
            hits = load(temp / (name + ".json"))
            row = [
                (hit["action"], round(hit["x"], 2), round(hit["width"], 2))
                for hit in hits
                if hit["y"] == 220 and hit["height"] == 43
            ]
            require(row == tabs, f"{name} 标签命中区变化 {row}，期望 {tabs}")
            image = temp / (name + ".png")
            images[name] = hashlib.sha256(image.read_bytes()).hexdigest()
            shutil.copy(image, RESULTS)
    require(len(set(images.values())) == 4, f"页面或主题没有切换 {edition}")
    return images


def capture(temp, probe):
    env = dict(os.environ, RHINE_APPLE_P0_OUTPUT=str(temp), RHINE_DISABLE_PLATFORM_CREDENTIALS="1")
    native = dict(
        env,
        QT_QPA_PLATFORM="cocoa",
        MUSICKIT_SCENARIO="normal",
        RHINE_RESOURCES=str(Path("output/appstore/resources").resolve()),
    )
    app = BUILD / "mock/RhineAppleBaseline.app"
    binary = Path("Contents/MacOS/RhineAppleBaseline")
    start = time.time_ns() // 1_000_000
    run(app / binary, env=native)
    run(app / binary, env=dict(native, MUSICKIT_SCENARIO="denied"))
    junit = RESULTS.resolve() / "p0.xml"
    run(
        "ctest",
        "--test-dir",
        "output/qt-build",
        "--output-on-failure",
        "--no-tests=error",
        "--output-junit",
        junit,
        "-R",
        "^(" + "|".join(CTESTS) + ")$",
        env=env,
    )
    cases = ET.parse(junit).findall(".//testcase")
    for image in ("web.settings.png", "web.pending.png"):
        shutil.copy(temp / image, RESULTS)
    equal(
        "CTest 必须全部运行",
        sorted(c.get("name") for c in cases if c.find("skipped") is None),
        sorted(CTESTS),
    )
    end = time.time_ns() // 1_000_000
    run(probe, "--baseline", temp)
    run("node", SOURCE / "WebChecks.mjs", temp)
    run(
        "output/qt-build/Qt/community/MusicKitJS/RhineWebSongChecks",
        "--baseline",
        SOURCE / "MockLibrary.json",
        env=env,
    )
    run("output/qt-build/Qt/apple-music/RhineAppleCatalogChecks", temp, env=env)
    expected = load(SOURCE / "Expected.json")
    results = {
        "native": {**load(temp / "native.presented.json"), **load(temp / "native.song.json")},
        "web": {**load(temp / "web.presented.json"), **load(temp / "web.song.json")},
    }
    timings, raw, caches, latency, images = {}, {}, {}, {}, {}
    usage = {}
    catalog = {}
    for edition, result in results.items():
        equal(edition, result, dict(expected["song"], items=expected["items"][edition]))
        images.update(check_hud(temp, edition))
        usage[edition] = load(temp / (edition + ".usage.json"))
        require(usage[edition]["peak_rss_bytes"] > 0 and usage[edition]["user_us"] > 0, edition)
        rows = cache_rows(temp / (edition + ".sqlite"))
        caches[edition] = check_cache(edition, rows, start, end)
        for test in BUDGETS:
            name = edition + "." + test
            raw[name] = load(temp / (name + ".json"))
            timings[name] = summarize(name, raw[name])
        page = edition + ".catalog"
        raw[page] = load(temp / (page + ".json"))
        catalog[page] = summarize(page, raw[page])
        for stage in ("login", "detail", "play"):
            name = edition + "." + stage
            latency[name] = int((temp / (name + ".ns")).read_text())
            require(latency[name] > 0, name)
    save(RESULTS / "samples.json", raw)
    save(RESULTS / "contracts.json", results)
    check_faults(temp, app, binary, native, start, end)
    return dict(
        ns_per_operation=timings,
        catalog_page_ns=catalog,
        cache_ttl_ms=caches,
        mock_observation_ns=latency,
        hud_png_sha256=images,
        test_process=usage,
    )


def check_faults(temp, app, binary, native, start, end):
    # 只改临时副本。编译失败、进程崩溃或缺文件都不算命中指定断言。
    test_app = temp / "MissingAlbum.app"
    shutil.copytree(app, test_app)
    path = test_app / "Contents/Resources/MockLibrary.json"
    fixture = load(path)
    del fixture["data"][0]["relationships"]["albums"]
    save(path, fixture)
    run(test_app / binary, env=native, reject='music.current["albumID"] == "9002"')

    test_dir = temp / SOURCE
    test_dir.mkdir(parents=True)
    for name in ("WebChecks.mjs", "MockLibrary.json"):
        shutil.copy(SOURCE / name, test_dir)
    js = temp / WEB / "web"
    js.mkdir(parents=True)
    shutil.copy(WEB / "web/sdk.mjs", js)
    source = (WEB / "web/catalog.mjs").read_text()
    require(source.count("more = result.more;") == 1, "需要重新定位分页故障注入点")
    (js / "catalog.mjs").write_text(source.replace("more = result.more;", "more = false;"))
    run("node", test_dir / "WebChecks.mjs", test_dir, reject="missing page at 51")

    rows = cache_rows(temp / "web.sqlite")
    try:
        check_cache("web", [(*row[:4], "00", *row[5:]) for row in rows], start, end)
    except AssertionError as error:
        require("旧缓存键不兼容" in str(error), str(error))
    else:
        raise AssertionError("未检出旧缓存键变化")
    wrong = [(*row[:-1], row[-1] + 3_600_000) for row in rows]
    try:
        check_cache("web", wrong, start, end)
    except AssertionError as error:
        require("缓存有效期错误" in str(error), str(error))
    else:
        raise AssertionError("未检出缓存过期时间异常")
    try:
        summarize("native.hud", {"batch": 1, "ns": [100_000_000] * 101})
    except AssertionError as error:
        require("性能超出上限" in str(error), str(error))
    else:
        raise AssertionError("未检出 HUD 性能异常")
    print("已检出专辑缺失、分页截断、旧缓存键、缓存过期时间和 HUD 耗时故障")


def version(*args):
    return subprocess.check_output(args, text=True).splitlines()[0]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compare", type=Path, help="同一台机器上保留的基准报告")
    options = parser.parse_args()
    reference = load(options.compare) if options.compare else None
    qt = Path(os.environ.get("QT_ROOT") or Path.home() / "Qt/6.12.0/macos")
    probe = BUILD / "AppleResources"
    RESULTS.mkdir(exist_ok=True, parents=True)
    build(qt, probe)
    directories = dict(web="output/qt-build", native="output/appstore/mac-build", mock=BUILD / "mock")
    for edition, directory in directories.items():
        check_inputs(directory, edition)
    configuration = build_configuration(directories)
    with tempfile.TemporaryDirectory(dir=BUILD) as directory:
        report = capture(Path(directory).resolve(), probe)
    report["environment"] = dict(
        macOS=platform.mac_ver()[0],
        cpu=version("sysctl", "-n", "machdep.cpu.brand_string"),
        qt=version(qt / "bin/qmake", "-query", "QT_VERSION"),
        node=version("node", "-v"),
        swift=version("swiftc", "--version"),
        build=configuration,
        fixture=hashlib.sha256((SOURCE / "MockLibrary.json").read_bytes()).hexdigest(),
    )
    report["revision"] = version("git", "rev-parse", "HEAD")
    report["dirty"] = bool(subprocess.check_output(["git", "--no-optional-locks", "status", "--porcelain"]))
    check_comparison(report)
    save(RESULTS / "baseline.json", report)
    print(json.dumps(report, indent=2, ensure_ascii=False))
    if reference:
        compare(report, reference)


if __name__ == "__main__":
    main()
