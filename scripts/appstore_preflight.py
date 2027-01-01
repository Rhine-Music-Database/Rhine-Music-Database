"""Re-run after building the Live device target on macOS. Never upload."""
import argparse
import json
import os
import plistlib
import re
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

root = Path(__file__).resolve().parents[1]
os.chdir(root)
build = Path('output/appstore/ios-device-build')
parser = argparse.ArgumentParser()
parser.add_argument('--app', type=Path, default=build / 'Release/RhineMusicDatabase.app')
app = parser.parse_args().app
project = build / 'RhineMusicDatabase.xcodeproj/project.pbxproj'
errors, checks, warnings = [], [], []
hits = defaultdict(list)


def command(*args, env=None):
    result = subprocess.run(args, capture_output=True, text=True, errors='replace', env=env)
    if result.returncode:
        errors.append(f'{args[0]} 检查失败，见 `{args[-1]}`。{result.stderr.strip()[-300:]}')
    return result.stdout


def locate(file, term):
    for i, line in enumerate(Path(file).read_text().splitlines(), 1):
        if term in line:
            return f'`{file}:{i}`'
    errors.append(f'`{file}:1` 缺少预期标记 {term}')
    return f'`{file}:1`'


def require(ok, message):
    if not ok:
        errors.append(message)


def sources():
    rules = {
        '私有框架或已知私有接口': r'PrivateFrameworks/|MobileInstallation\w+|LSApplicationWorkspace|SpringBoardServices|_UIApplication\w+',
        '动态符号': r'\b(dlopen|dlsym|NSSelectorFromString|performSelector)\b',
        '弃用接口候选': r'\b(UIWebView|UIAlertView|UIActionSheet|ALAssetsLibrary|ABAddressBook|MPMoviePlayerController|statusBarOrientation|keyWindow|tracksWithMediaType|openURL:)\b',
        '支付及跳转': r'赞赏|捐赠|打赏|付款码|收款码|购买会员|paypal\.me|ko-fi\.com|buymeacoffee|alipay|weixin://|patreon\.com|afdian\.',
        '插件与脚本执行': r'loadPluginModule|PluginInstaller::|QJSEngine|evaluateJavaScript|runIn(New)?Context|new Function\(|\beval\(',
        '更新下载': r'api.github.com/repos|/releases/(download|latest)|Sparkle|AppUpdater::',
        '音源入口': r'NodeMobile|music\.163\.com|y\.qq\.com|monster-siren|kugou\.com|kuwo\.cn|bilibili\.com|PluginRegistry\(',
        '默认设置': r'NSUserDefaults|UserDefaults\.|\bQSettings\b',
        '文件时间': r'\b(f?stat|lstat|lastModified|birthTime|fileModificationDate|creationDate|st_mtime)\b',
        '启动时间': r'systemUptime|mach_absolute_time|CLOCK_MONOTONIC|QElapsedTimer',
        '磁盘空间': r'\b(f?statfs|f?statvfs|QStorageInfo|volumeAvailableCapacity\w*|NSFileSystemFreeSize)\b',
        '键盘': r'activeInputModes',
    }
    regex = re.compile('|'.join(f'(?P<r{i}>{r})' for i, r in enumerate(rules.values())), re.I)
    count = 0
    for folder in ('Qt', 'MusicBridge', 'vendor', 'third_party', build / '_deps/taglib-src', build / '_deps/utfcpp-src'):
        for base, dirs, files in os.walk(folder):
            dirs[:] = [d for d in sorted(dirs) if d not in ('node_modules', 'target', '.git', 'build')]
            for name in sorted(files):
                file = Path(base) / name
                if file.suffix not in {'.h', '.cpp', '.hpp', '.c', '.cc', '.m', '.mm', '.swift', '.rs',
                                        '.js', '.cjs', '.mjs', '.qml', '.entitlements'}:
                    continue
                count += 1
                for match in regex.finditer(data := file.read_text(errors='replace')):
                    key = list(rules)[int(match.lastgroup[1:])]
                    entry = f'`{file}:{data.count(chr(10), 0, match.start())+1}`'
                    if not hits[key] or hits[key][-1] != entry:
                        hits[key].append(entry)
    checks.append(f'源码扫描 {count} 个文件，含 Qt、Swift、Objective-C++、Rust、MusicBridge 和第三方源码。命中可能来自其他平台或未编译分支。')
    mac_sandbox = []
    for file in root.rglob('*.entitlements'):
        if 'output' not in file.parts and 'com.apple.security.app-sandbox' in file.read_text():
            mac_sandbox.append(locate(file.relative_to(root), 'com.apple.security.app-sandbox'))
        if 'output' not in file.parts and 'com.apple.developer.musickit' in file.read_text():
            errors.append('移除手写权限 ' + locate(file.relative_to(root), 'com.apple.developer.musickit'))

    checks.append(('macOS 沙盒声明位于 ' + '、'.join(mac_sandbox) if mac_sandbox else '未找到 macOS 沙盒权限声明') + '。此脚本只预检 iOS 和 iPadOS，macOS 另行验收。' + locate('cmake/distributions/appstore.cmake', 'requires iOS'))


def binaries(pbx):
    static = set(build.glob('Release-iphoneos/*.a')) | set(build.glob('_deps/**/Release-iphoneos/*.a'))
    # 子目录静态库不会落到工程顶层，单独核验 Live 目标的公共业务层。
    common = build / 'Qt/apple-music/Release-iphoneos/libRhineAppleMusicCore.a'
    require(common.is_file() and common.name in pbx, '缺少 Apple Music 公共库，见 ' +
            locate('Qt/apple-music/CMakeLists.txt', 'RhineAppleMusicCore STATIC'))
    if common.is_file():
        static.add(common)
    for path in re.findall(r'/\* (/[^*\n]+?\.(?:framework|a)) \*/ = {isa = PBXFileReference', pbx):
        lib = Path(path)
        if lib.suffix == '.framework':
            lib /= lib.stem
        if lib.is_file():
            static.add(lib)
    main = app / 'RhineMusicDatabase'
    dynamic = [main] + [f / f.stem for f in sorted((app / 'Frameworks').glob('*.framework'))]
    require(any(f.name == 'QtCore' for f in static), '未找到 Qt 静态框架，检查 ' + locate('Qt/IOS.cmake', 'Qt6Core_DIR'))
    pattern = re.compile(r'\b_(?:dlopen|dlsym|NSSelectorFromString|UIWebView|OBJC_CLASS_\$_(?:UIWebView|UIAlertView|LSApplicationWorkspace)|statfs|fstatfs|stat|fstat|mach_absolute_time|CCCrypt|av_aes_crypt)\b')
    for file in dynamic + sorted(static):
        # Match Mach-O objects that Apple ld consumes. Rust embeds newer LLVM bitcode as well.
        symbols = command('nm', '--no-llvm-bc', '-g', str(file))
        names = sorted(set(pattern.findall(symbols)))
        label = str(file).replace(str(root) + '/', '').replace(str(Path.home()), '~')
        if names:
            hits['二进制符号'].append(f'`{label}` → ' + ', '.join(names))
        if file in dynamic:
            linked = command('otool', '-L', str(file))
            require(not re.search('PrivateFrameworks/|NodeMobile|Sparkle|Sentry|LSApplicationWorkspace', linked + ' '.join(names)),
                    f'高风险链接或符号 `{label}`，见 ' + locate('Qt/IOS.cmake', 'target_link_libraries'))
            paths = re.findall(r'cmd LC_RPATH\s+cmdsize \d+\s+path (\S+)', command('otool', '-l', str(file)))
            require(all(p.startswith(('@executable_path/', '@loader_path/', '/usr/lib/swift')) for p in paths)
                    and (file != main or '@rpath/' not in linked or '@executable_path/Frameworks' in paths), f'运行路径异常 `{label}` {paths}')
        if file == main or file.name in ('libRhineCore.a', 'libRhineMusicKit.a', common.name):
            require(not re.search(r'PluginInstaller|PluginMarketSource|AppUpdater|MockMusicKitService|NodeMobile|EchoSiren|RhineMusicWebHost|WebResponseCache', symbols),
                    f'发现禁用模块符号 `{label}`，检查 ' + locate('CMakeLists.txt', 'REMOVE_ITEM RHINE_PLAYBACK_SOURCES'))
    checks.append(f'检查主程序、{len(dynamic)-1} 个嵌入框架和 {len(static)} 个静态库。nm 读取 Mach-O 符号，跳过嵌入的 LLVM bitcode，静态库命中不代表最终链接。')
    raw = main.read_bytes()
    for marker in [b'PrivateFrameworks/', b'api.github.com/repos/', b'/releases/latest/download/',
                   b'NodeMobile.framework', b'MockLibrary.json', b'paypal.me', b'weixin://', b'afdian.com']:
        require(marker not in raw and marker.decode().encode('utf-16le') not in raw,
                f'主程序含高风险字符串 {marker!r}，见 ' + locate('CMakeLists.txt', 'RHINE_APP_STORE=1'))


def device():
    pbx = project.read_text()
    cache = (build / 'CMakeCache.txt').read_text()
    media = locate('Qt/IOS.cmake', 'Qt6::QDarwinMediaPlugin')
    require('libdarwinmediaplugin' in pbx and not re.search(
        r'ffmpegmediaplugin|lib(?:avcodec|avformat|avutil|swresample|swscale)\.(?:xc)?framework', pbx, re.I),
        '商店工程必须只使用原生 Darwin 多媒体插件，检查 ' + media)
    checks.append('核查 Darwin 媒体插件，并禁止 FFmpeg 插件、框架、动态链接和许可资源。' + media + '、' + locate('scripts/audit-ios.py', 'Unexpected FFmpeg marker'))
    require('RHINE_ENABLE_SQL_CACHE:BOOL=ON' in cache, '缺少 SQL_CACHE，见 ' +
            locate('cmake/distributions/appstore.cmake', 'SQL_CACHE'))
    require(not any(marker in pbx for marker in ('librhine_dsp.a', 'AutoEq.cpp', 'autoeq_catalog.json',
                                                'qrc_rhine_autoeq', 'AcousticTuning.cpp')),
            'MusicKit 商店工程不应包含声学调音和耳机预设')
    for name in ('WebMusic.cpp', 'WebMusicHost.mm', 'WebMusicPlayback.cpp', 'WebResponseCache.cpp',
                 'MockMusicKitService.swift', 'EchoSiren.cpp', 'BridgeProcessIOS.cpp', 'PluginService.cpp',
                 'PluginInstaller.cpp', 'PluginControl.cpp', 'PluginMarketSource.cpp', 'PluginPackage.cpp',
                 'HostPlugins.cpp', 'AppUpdater.cpp', 'MusicPlayerTelemetry.cpp', 'NodeMobile.framework'):
        require(not any(name in line and 'isa = PBXBuildFile' in line for line in pbx.splitlines()),
                f'禁用项仍在编译 {name}，检查 ' + locate('CMakeLists.txt', 'REMOVE_ITEM RHINE_PLAYBACK_SOURCES'))
    require('AppleMusic.cpp' in pbx and 'HostPluginsDisabled.cpp' in pbx and 'BridgeProcessDisabled.cpp' in pbx,
            '未使用 Apple Music 与插件禁用实现，见 ' + locate('Qt/IOS.cmake', 'BridgeProcessDisabled.cpp'))
    require('LiveMusicKitService.swift' in pbx and 'USE_MUSICKIT_LOCAL=1' not in pbx and 'USE_MUSICKIT_MOCK=1' not in pbx,
            '目标非 Live，见 ' + locate('Qt/MusicKit.cmake', 'option(USE_MUSICKIT_MOCK'))
    distribution = build / 'rhine-distribution.json'
    require(json.loads(distribution.read_text()) == dict(profile='appstore', updater=False, sentry=False),
            '渠道不正确，见 ' + locate('cmake/distributions/appstore.cmake', 'SQL_CACHE'))
    info = plistlib.loads((app / 'Info.plist').read_bytes())
    for key, cache_name in [('CFBundleVersion', 'RHINE_IOS_BUILD_NUMBER'), ('CFBundleShortVersionString', 'RHINE_VERSION')]:
        value = re.search(r'^' + cache_name + r':[^=]+=(.*)$', cache, re.M)
        require(value and value[1] == info[key], '版本与配置不符 ' + locate('Qt/InfoIOS.plist.in', key))
    bundle = re.search(r'^RHINE_IOS_BUNDLE_ID:[^=]+=(.*)$', cache, re.M)[1]
    encryption = re.search(r'^RHINE_NON_EXEMPT_ENCRYPTION:[^=]+=(.*)$', cache, re.M)
    command(sys.executable, 'scripts/audit-ios.py', str(app), '--distribution', str(distribution), '--bundle-id', bundle,
            env={**os.environ, 'ITS_APP_USES_NON_EXEMPT_ENCRYPTION': encryption[1] if encryption else ''})
    require(not any(f.suffix in ('.js', '.cjs', '.mjs', '.rhineplugin', '.p8') for f in app.rglob('*')),
            '发现脚本、插件或私钥，见 ' + locate('scripts/build-ios.cjs', 'prepareResources()'))
    if info['CFBundleShortVersionString'] == '0.0.0' or 'RHINE_RELEASE_BUILD:BOOL=ON' not in cache:
        checks.append('当前是开发构建，归档脚本将使用填写的正式版本号并开启发行检查。' + locate('scripts/archive-appstore.cjs', 'env.RHINE_VERSION ='))
    checks.append(f'设备包 `{bundle}`，{info["CFBundleShortVersionString"]} ({info["CFBundleVersion"]})，iOS {info["MinimumOSVersion"]}+，arm64。出口加密声明为{info.get("ITSAppUsesNonExemptEncryption", "未填写")}。')
    for f in sorted(app.rglob('PrivacyInfo.xcprivacy')):
        reasons = plistlib.loads(f.read_bytes())['NSPrivacyAccessedAPITypes']
        checks.append(f'`{f.relative_to(app)}` 包含 ' + '、'.join(
            v['NSPrivacyAccessedAPIType'].replace('NSPrivacyAccessedAPICategory', '') + ' ' + ','.join(v['NSPrivacyAccessedAPITypeReasons']) for v in reasons))
    assets = sorted(str(f.relative_to(app)) for f in app.rglob('*')
                    if f.suffix.lower() in {'.png', '.jpeg', '.jpg', '.svg', '.car', '.ttf', '.otf', '.wav', '.mp3', '.m4a', '.mp4'})
    hits['商标和版权素材'] = [f'`{name}`' for name in assets]
    for asset in assets:
        if re.search('donat|payment|sponsor|alipay|wechat|打赏|收款|赞赏', asset, re.I):
            errors.append(f'疑似支付素材 `{asset}`，检查 ' + locate('scripts/build-ios.cjs', 'prepareResources()'))
    signing = locate('Qt/IOS.cmake', 'XCODE_ATTRIBUTE_DEVELOPMENT_TEAM')
    if (app / 'embedded.mobileprovision').exists():
        command('codesign', '--verify', '--deep', '--strict', str(app))
        entitlements = command('codesign', '-d', '--entitlements', '-', str(app))
        require('com.apple.developer.musickit' not in entitlements, '发现多余的 MusicKit 签名权限 ' + signing)
        checks.append('存在嵌入描述文件，检查签名与权限。' + signing)
    else:
        checks.append('未嵌入签名描述文件，当前只验证无签名工程。若 Personal Team 无法登录，请在 Xcode 的 Accounts 中重新认证，连接开发设备并生成匹配包名的描述文件。' + signing)
    binaries(pbx)


def report():
    p0 = [
        '确认显式 App ID、MusicKit 服务、签名和真机订阅。未签名包不能提审。' + locate('Qt/IOS.cmake', 'XCODE_ATTRIBUTE_DEVELOPMENT_TEAM'),
        '分别核实 MusicKit 使用范围、歌词展示与翻译权、评论及回复、百科和外部歌单解析许可，未解决前暂缓提交。' + locate('Qt/src/LyricsController.cpp', 'api("apple").call("lyrics"'),
        '发布隐私政策并核对歌词、评论和 Playlist Out 的留存情况及商店隐私问卷。' + locate('Qt/MusicKit.cmake', 'set(RHINE_PRIVACY_URL') + '、' + locate('Qt/apple-music/SongInfo.cpp', 'bikonoo'),
        '根据最终依赖和实际加密用途确认出口分类与对应声明。' + locate('Qt/MusicKit.cmake', 'set(RHINE_NON_EXEMPT_ENCRYPTION'),
    ]
    if any('AppleTransitionAudio.mm' in line for line in hits['弃用接口候选']):
        warnings.append('共享音频库使用 iOS 18 弃用的 tracksWithMediaType，后续改为异步加载。MusicKit 播放经系统播放器。' + locate('Qt/src/AppleTransitionAudio.mm', 'tracksWithMediaType') + '、' + locate('Qt/appstore/MusicKit/Playback.swift', 'ApplicationMusicPlayer.shared'))
    for group in ('支付及跳转', '私有框架或已知私有接口'):
        if hits.get(group):
            warnings.append(f'请核实{group}候选是否进入 Live 调用路径。' + '、'.join(hits[group][:5]))
    warnings.extend([
        '逐项复核下方动态符号和弃用候选。Qt 的窗口访问、框架内部加载及静态库未使用对象均可能命中。' + locate('Qt/IOS.cmake', 'Qt6Core_DIR'),
        '人工确认 Track 0 名称、包名、Apple Music 字样、图标、字体、HUD 素材与 Qt 授权。' + locate('CMakeLists.txt', 'set(RHINE_IOS_BUNDLE_ID') + '、' + locate('Qt/IOS.cmake', 'Assets/appstore/AppIcon.png') + '、' + locate('Qt/IOS.cmake', 'set(iosName') + '、' + locate('scripts/build-ios.cjs', 'licenses/Qt') + '。测试音与封面仅限 Mock。' + locate('scripts/echo-tone.py', 'frequency') + '、' + locate('Qt/appstore/MusicKit/MockLibrary.json', 'mock://cover'),
        '用 Xcode Privacy Report 对照真实数据使用。SDK 专用理由保留在各自资源包中。' + locate('Qt/appstore/PrivacyInfo.xcprivacy', 'NSPrivacyAccessedAPITypes') + '、' + locate('Qt/IOS.cmake', 'foreach(module Core Gui)'),
    ])
    checks.extend([
        '插件入口 ' + locate('MusicBridge/core/registry.cjs', 'await loadPluginModule') + '，更新入口 ' + locate('Qt/src/AppUpdater.cpp', 'releases/latest') + '。对照生成工程、渠道清单和二进制检查。' + locate('CMakeLists.txt', 'REMOVE_ITEM RHINE_PLAYBACK_SOURCES'),
        '核查媒体权限、后台音频、启动画面、图标目录、最低版本、架构、运行路径和动态依赖。' + locate('Qt/MusicKit.cmake', 'NSAppleMusicUsageDescription') + '、' + locate('Qt/InfoIOS.plist.in', 'UILaunchScreen') + '、' + locate('scripts/audit-ios.py', 'vtool'),
    ])
    lines = ['# Track 0 上架预检', '', '运行 `python3 scripts/appstore_preflight.py`。目标为 Live 设备构建。自动项' +
             ('有阻断' if errors else '通过') + '，人工 P0 仍需确认。静态规则不能代替签名、真机、版权核查或 Apple 验证。', '']
    for title, items in [('P0 阻断审核项', errors + p0), ('P1 建议优化项', warnings), ('工程与包检查范围', checks)]:
        lines.extend(['## ' + title, ''] + ['- ' + item for item in items] + [''])
    lines.extend(['## 构建证据', '', f'本次检查 `{str(app).replace(str(root) + "/", "")}`。如刚执行过归档，可通过 `--app` 指定 xcarchive 内的 Products/Applications/RhineMusicDatabase.app。', ''])
    lines.extend(['## 付费账号激活后 5 分钟上线步骤', '',
        '以下是启动流程的操作时间，预先准备好 [提审材料](APPSTORE_METADATA_CHECKLIST.md)。构建、服务生效、测试和审核另计。', '',
        '1. 在开发者后台为显式 App ID 开启 MusicKit，在 Xcode 登录团队并确认协议有效。',
        '2. 复制 `.appstore.local.example` 到 `.appstore.local`，填写 Team、包名、版本、递增构建号和隐私政策。清除两个测试开关。',
        '3. 执行 `RHINE_DISTRIBUTION=appstore npm run build:ios -- --signed`，按清单上机验证。',
        '4. 解决 P0 后运行 `node scripts/archive-appstore.cjs`。在 Organizer 验证归档，再经 Transporter 或 Organizer 上传，完成 TestFlight 验收后手动送审。', '',
        '## 扫描证据', '', '源码按类别列出首批位置，完整记录见本机 `output/appstore/preflight-evidence.json`。二进制无源码行号，以库路径和符号定位。', ''])
    for key, values in sorted(hits.items()):
        lines.append(f'- {key}（{len(values)}） ' + '、'.join(values[:6]))
    if hits['支付及跳转']:
        lines.append('- 核对支付候选的调用路径与可见范围，确认没有外部支付入口。')
    if not hits['支付及跳转']:
        lines.append('- 未命中已知外部支付文案及链接。图片中的支付码需人工复核。')
    if not hits['私有框架或已知私有接口']:
        lines.append('- 源码未命中已知私有框架或私有接口规则。')
    Path('output/appstore').mkdir(parents=True, exist_ok=True)
    Path('output/appstore/preflight-evidence.json').write_text(json.dumps(hits, ensure_ascii=False, indent=2))
    Path('APPSTORE_PREFLIGHT_REPORT.md').write_text('\n'.join(lines) + '\n')
    print('APPSTORE_PREFLIGHT_REPORT.md', len(errors), 'technical blockers')
    for error in errors:
        print(error)


if __name__ == '__main__':
    try:
        sources()
        icon = command('sips', '-g', 'pixelWidth', '-g', 'pixelHeight', '-g', 'hasAlpha', 'Assets/appstore/AppIcon.png')
        require(all(x in icon for x in ('pixelWidth: 1024', 'pixelHeight: 1024', 'hasAlpha: no')), '检查 Assets/appstore/AppIcon.png，见 Qt/IOS.cmake:1')
        device()
    except (OSError, ValueError, KeyError, TypeError, IndexError) as exc:
        errors.append(f'设备产物检查未完成，先执行 Live 构建。scripts/build-ios.cjs:1。{exc}')
    report()
    sys.exit(bool(errors))
