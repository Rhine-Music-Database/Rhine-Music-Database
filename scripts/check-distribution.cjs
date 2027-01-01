// 核对实际桌面应用和播放服务。静态 SDK 不会出现在动态库清单里，同时检查业务入口和随包文件。
const assert = require('node:assert/strict');
const fs = require('node:fs');
const { execFileSync } = require('node:child_process');
const path = require('node:path');
const { readDistribution } = require('./distribution.cjs');
const layout = require('./app-layout.cjs');

const { values, positionals } = require('node:util').parseArgs({
    options: { expect: { type: 'string' } },
    allowPositionals: true,
});
const [build = 'output/qt-build', app = layout.app] = positionals;
const config = readDistribution(build);
const mac = process.platform === 'darwin';
const win = process.platform === 'win32';
if (mac) {
    const flag = path.join(build, 'rhine-musickit-js.txt');
    const host = path.join(app, 'Contents/Helpers/RhineMusicWebHost.app');
    if (
        config.profile === 'appstore' ||
        (fs.existsSync(flag) && fs.readFileSync(flag, 'utf8').trim() === 'OFF')
    ) {
        assert(!fs.existsSync(host), 'Unexpected community helper: RhineMusicWebHost.app');
    }
}
if (win) {
    const flag = fs.readFileSync(path.join(build, 'rhine-musickit-js.txt'), 'utf8').trim();
    assert(['ON', 'OFF'].includes(flag), 'Invalid MusicKit JS build setting');
    if (values.expect === 'default') {
        assert.equal(flag, 'ON', 'Missing built-in Windows Apple Music');
    }
    if (flag === 'ON') {
        for (const name of [layout.executable, 'RhinePlaybackService.exe']) {
            const binary = fs.readFileSync(path.join(app, name));
            assert(binary.includes('apple.web', 0, 'utf16le'), name + ' missing Apple Music provider');
            if (values.expect === 'default') {
                // 直接依赖合并版 ICU 会使 1809 上的所有音源都无法启动。
                const imports = execFileSync('dumpbin.exe', ['/nologo', '/dependents', path.join(app, name)], {
                    encoding: 'utf8',
                });
                assert.doesNotMatch(imports, /^\s*icu\.dll\s*$/im, name + ' requires Windows 10 1903');
            }
        }
    }
    for (const file of [
        'RhineMusicWebHost.exe',
        'MusicKitJS/player.html',
        'MusicKitJS/LICENSE.txt',
        'MusicKitJS/NOTICE.txt',
    ]) {
        const target = path.join(app, file);
        assert.equal(fs.existsSync(target), flag === 'ON', 'Unexpected Windows Apple Music payload: ' + file);
        if (flag === 'ON') {
            assert(fs.readFileSync(target).equals(fs.readFileSync(path.join(build, file))), file);
        }
    }
    if (values.expect === 'default') {
        execFileSync(process.execPath, [
            path.join(__dirname, '../Qt/community/MusicKitJS/tests/session.mjs'),
            path.resolve(app, 'RhineMusicWebHost.exe'),
            '--package',
        ]);
    }
}
// CI 的预期独立于生成清单，防止配置和产物一起回退到默认值。
if (values.expect !== undefined) {
    assert(['default', 'trimmed'].includes(values.expect), 'Expected default or trimmed');
    const enabled = values.expect === 'default';
    assert.deepEqual(config, { profile: 'community', updater: enabled, sentry: enabled && (mac || win) });
    if (mac && enabled) {
        const host = path.join(app, 'Contents/Helpers/RhineMusicWebHost.app/Contents');
        for (const file of ['MacOS/RhineMusicWebHost', 'Resources/player.html']) {
            assert(fs.existsSync(path.join(host, file)), `Missing built-in Apple Music component: ${file}`);
        }
    }
}
const service = {
    darwin: 'Contents/Helpers/RhinePlaybackService.app/Contents/MacOS/RhinePlaybackService',
    win32: 'RhinePlaybackService.exe',
    linux: 'usr/bin/RhinePlaybackService',
}[process.platform];

function checkBinary(file, updater) {
    const bytes = fs.readFileSync(path.join(app, file));
    const contains = (text) => bytes.includes(text) || bytes.includes(text, 0, 'utf16le');
    for (const marker of ['AppUpdater', '/releases/latest/download/update.json', 'update:check']) {
        assert.equal(contains(marker), updater, `${file} unexpected presence or absence of ${marker}`);
    }
    if (!updater) {
        for (const action of ['update:auto', 'update:cancel', 'update:release']) {
            assert(!contains(action), `${file} contains disabled action ${action}`);
        }
    }
    assert.equal(contains('sentry-consent'), config.sentry, `${file} Sentry preference`);
    if (!config.sentry) {
        for (const marker of [
            'RhineSentry',
            'sentry_options_new',
            '--sentry-crash-test',
            'sentry:diagnose',
        ]) {
            assert(!contains(marker), `${file} contains disabled telemetry marker ${marker}`);
        }
    }
}

checkBinary(layout.executable, config.updater);
if (config.profile === 'appstore') {
    assert(mac && !config.updater && !config.sentry, 'Unexpected Mac App Store profile');
    for (const file of [
        service, 'Contents/Helpers/RhinePlaybackService.app', 'Contents/MacOS/RhinePlaybackService',
        'Contents/Resources/MusicBridge', 'Contents/PlugIns/multimedia/libffmpegmediaplugin.dylib',
        'Contents/MacOS/crashpad_handler', 'Contents/Resources/MockLibrary.json', 'Contents/Resources/EchoTone.wav',
    ]) {
        assert(!fs.existsSync(path.join(app, file)), `Unexpected store payload: ${file}`);
    }
    for (const file of ['PrivacyInfo.xcprivacy', 'slots.json', 'fonts/HarmonyOS_Sans_SC_Regular.ttf']) {
        assert(fs.existsSync(path.join(app, layout.resourceDirectory, file)), `Missing store resource: ${file}`);
    }
    for (const name of ['LICENSE', 'NOTICE.txt']) {
        const file = path.join(app, layout.resourceDirectory, 'third-party/OpenCC', name);
        assert(
            fs.readFileSync(file).equals(fs.readFileSync(path.join(__dirname, '../licenses/OpenCC', name))),
            `Altered OpenCC attribution: ${file}`,
        );
    }
    const info = JSON.parse(execFileSync('plutil', [
        '-convert', 'json', '-o', '-', path.join(app, 'Contents/Info.plist'),
    ]));
    const binary = fs.readFileSync(path.join(app, layout.executable));
    for (const marker of ['autoeq_catalog.json', 'jaakkopasanen/AutoEq', 'settings:autoeq']) {
        const wide = Buffer.from(marker, 'utf16le');
        assert(!binary.includes(marker) && !binary.includes(wide) && !binary.includes(wide.swap16()), marker);
    }
    const label = Buffer.from('网易云', 'utf16le');
    assert(!binary.includes('网易云') && !binary.includes(label) && !binary.includes(label.swap16()));
    assert.doesNotMatch(fs.readFileSync(path.join(app, layout.resourceDirectory, 'NOTICE'), 'utf8'), /网易云|AutoEq/);
    assert.doesNotMatch(info.NSAppleMusicUsageDescription, /网易云/);
    assert.equal(info.CFBundleName, 'Track 0');
    assert.equal(info.CFBundleDisplayName, 'Track 0');
    const cache = fs.readFileSync(path.join(build, 'CMakeCache.txt'), 'utf8');
    assert.equal(info.CFBundleIdentifier, cache.match(/^RHINE_MAC_BUNDLE_ID:[^=]+=(.*)$/m)?.[1]);
    const answer = cache.match(/^RHINE_NON_EXEMPT_ENCRYPTION:[^=]+=(.*)$/m)?.[1] || '';
    assert.equal(info.ITSAppUsesNonExemptEncryption, { YES: true, NO: false, '': undefined }[answer]);
    assert(info.NSAppleMusicUsageDescription && !info.CFBundleDocumentTypes && !info.UIBackgroundModes);
    const libraries = execFileSync('otool', ['-L', path.join(app, layout.executable)], { encoding: 'utf8' });
    assert.match(libraries, /MusicKit\.framework/);
    assert.match(libraries, /MetalFX\.framework/);
    // otool 首行是待检查文件自身的路径，仅检查缩进的依赖行。
    assert.doesNotMatch(libraries, /^\s+(?:.*NodeMobile|.*Sentry|\/Users\/)/m);
} else {
    checkBinary(service, false);
}
const helpers = mac
    ? ['Contents/MacOS/sentry-crash', 'Contents/Resources/Sentry-LICENSE']
    : ['sentry-crash.exe', 'sentry-wer.dll', 'Sentry-LICENSE'];
if (mac || win) {
    for (const file of helpers) {
        assert.equal(
            fs.existsSync(path.join(app, file)),
            config.sentry,
            `Unexpected package layout: ${file}`,
        );
    }
}
console.log('Distribution package verified', config);
