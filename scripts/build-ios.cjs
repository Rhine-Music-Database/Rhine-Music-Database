const fs = require('node:fs');
const path = require('node:path');
const os = require('node:os');
const { createHash } = require('node:crypto');
const { spawnSync } = require('node:child_process');
const { buildVersion, packageIdentity, sentryEnvironment } = require('./release-version.cjs');
const { distributionArgs, readDistribution } = require('./distribution.cjs');
const root = path.resolve(__dirname, '..');
process.chdir(root);
const simulator = process.argv.includes('--simulator');
const prepareOnly = process.argv.includes('--prepare-only');
const qtVersion = '6.12.0';
const kit =
    process.env.RHINE_IOS_QT ||
    path.join(os.homedir(), 'Qt', qtVersion, simulator ? 'ios_simulator_arm64' : 'ios_device');
const dependencies = path.resolve('output/dependencies/node-mobile');
if (process.argv.includes('--appstore')) {
    process.env.RHINE_DISTRIBUTION = 'appstore';
}
const store = process.env.RHINE_DISTRIBUTION === 'appstore';
if (store && fs.existsSync('.appstore.local')) {
    process.loadEnvFile('.appstore.local');
}
const mock = process.env.USE_MUSICKIT_MOCK === '1';
const local = process.env.USE_MUSICKIT_LOCAL === '1';
const team = !simulator ? process.env.DEVELOPMENT_TEAM || '' : '';
const bundleID = store ? process.env.PRODUCT_BUNDLE_IDENTIFIER || 'top.mikequ.rhinemusic' : 'rhine.music.database';
const buildNumber = store ? process.env.CURRENT_PROJECT_VERSION || '1' : '1';
const signed = !simulator && !!team && process.argv.includes('--signed');
const cmakeTeam = store || signed ? team : '';
const cmakeProfile = store || signed ? process.env.PROVISIONING_PROFILE_SPECIFIER || '' : '';
const sirenTest = process.argv.includes('--siren-test');
const bundle = path.resolve('output/ios-bridge-build');
const output = path.resolve(store ? 'output/appstore' : 'output');
const variant = mock ? 'mock' : local ? 'local' : sirenTest ? 'siren-test' : '';
const artifactRoot = path.join(output, variant);
const resources = path.join(artifactRoot, 'ios-resources');
const build = path.join(artifactRoot, simulator ? 'ios-simulator-build' : 'ios-device-build');
const product = 'RhineMusicDatabase';
const app = path.join(build, 'Release', product + '.app');
const config = 'Release';
// Signed App Store builds use the same version source as archive-appstore.cjs.
const storeRelease = store && signed && !variant;
if (storeRelease && !process.env.MARKETING_VERSION) {
    throw new Error('Set MARKETING_VERSION in .appstore.local for a signed App Store build');
}
const version = buildVersion(storeRelease ? process.env.MARKETING_VERSION : process.env.RHINE_VERSION);
if ((mock || local) && (!store || version.release || sirenTest || (mock && local))) {
    throw new Error('Choose one local MusicKit mode for a non-release appstore build');
}
if (store && (!/^[a-zA-Z0-9-]+(?:[.][a-zA-Z0-9-]+)+$/.test(bundleID) ||
    !/^[1-9][0-9]*$/.test(buildNumber) || (team && !/^[A-Z0-9]{10}$/.test(team)))) {
    throw new Error('Invalid iOS bundle ID, build number or development team');
}
if (process.argv.includes('--signed') && !signed) throw new Error('Set DEVELOPMENT_TEAM for device signing');
if (sirenTest && (!store || version.release)) {
    throw new Error('--siren-test requires a non-release appstore build');
}
const release = require('../vendor/nodejs-mobile/source.json');

/** 串行准备资源、生成 Xcode 工程和编译；iOS 不写入桌面构建目录。 */
function run(command, args, options = {}) {
    const result = spawnSync(command, args, { stdio: 'inherit', ...options });
    if (result.error) {
        throw result.error;
    }
    if (result.status !== 0) {
        throw new Error(`${command} exited with ${result.status}`);
    }
}

function prepareNodeMobile() {
    const archive = path.join(dependencies, 'nodejs-mobile-ios.zip');
    fs.mkdirSync(dependencies, { recursive: true });
    if (!fs.existsSync(archive)) {
        run('curl', ['-L', '--fail', '--retry', '3', release.download, '-o', archive]);
    }
    const hash = createHash('sha256').update(fs.readFileSync(archive)).digest('hex');
    if (hash !== release.sha256) {
        throw new Error('NodeMobile archive checksum mismatch; remove the archive and retry');
    }
    run('unzip', ['-q', '-o', archive, '-d', dependencies]);
}

function prepareResources() {
    const env = { ...process.env, RHINE_IOS_BUILD: '1' };
    const args = store ? ['--appstore'] : [];
    run(process.execPath, ['scripts/build.cjs', '--resources-only', ...args], { env });
    // 沿用桌面资源白名单和许可证闭包，再用 iOS 专用 bundle 替换协议层。
    fs.rmSync(resources, { recursive: true, force: true });
    run(process.execPath, ['scripts/package-resources.cjs', resources, ...args]);
    if (!store) {
        prepareBridge();
    }
    fs.cpSync('licenses/Qt', path.join(resources, 'Qt-Licenses'), { recursive: true });
    fs.copyFileSync('LICENSE', path.join(resources, 'LICENSE'));
    if (!store) {
        fs.cpSync('licenses/FFmpeg', path.join(resources, 'third-party/FFmpeg'), { recursive: true });
        fs.copyFileSync('vendor/ffmpeg/source.json', path.join(resources, 'third-party/FFmpeg/source.json'));
    }
    fs.copyFileSync('vendor/qrcodegen/qrcodegen.hpp', path.join(resources, 'qrcodegen-LICENSE.hpp'));
    for (const name of ['taglib', 'utfcpp']) {
        fs.cpSync(path.join('vendor', name), path.join(resources, 'third-party', name), {
            recursive: true,
            filter: (source) => !source.endsWith('.tar.gz'),
        });
    }
}

function prepareBridge() {
    const icons = path.resolve('output/ios-icons');
    fs.mkdirSync(icons, { recursive: true });
    for (const size of [76, 120, 152, 167, 180]) {
        run('sips', [
            '-z',
            String(size),
            String(size),
            'Assets/icons/icon-1024.png',
            '--out',
            path.join(icons, `app-icon-${size}.png`),
        ]);
    }
    const env = { ...process.env, RHINE_IOS_BUILD: '1' };
    run(process.execPath, ['scripts/bundle-bridge.cjs', 'output/resources/MusicBridge', bundle], { env });
    const bridge = path.join(resources, 'MusicBridge');
    fs.rmSync(path.join(bridge, 'node'), { force: true });
    for (const name of ['worker.cjs', 'plugin-control-cli.cjs']) {
        fs.copyFileSync(path.join(bundle, 'MusicBridge', name), path.join(bridge, name));
    }
    fs.copyFileSync('MusicBridge/ios-runtime.cjs', path.join(bridge, 'ios-runtime.cjs'));
    fs.cpSync('licenses/nodejs-mobile', path.join(resources, 'third-party/nodejs-mobile'), {
        recursive: true,
    });
    fs.copyFileSync(
        'vendor/nodejs-mobile/source.json',
        path.join(resources, 'third-party/nodejs-mobile/source.json'),
    );
    fs.copyFileSync('licenses/nodejs-mobile/LICENSE', path.join(bridge, 'NODE-LICENSE'));
    // iOS 专用 fetch 及其新增依赖保留版本、来源和原始许可证。
    const fetchPackages = [
        'node-fetch',
        'node-fetch/node_modules/tr46',
        'node-fetch/node_modules/webidl-conversions',
        'node-fetch/node_modules/whatwg-url',
    ];
    for (const name of fetchPackages) {
        const source = path.join('output/resources/MusicBridge/node_modules', name);
        const manifest = JSON.parse(fs.readFileSync(path.join(source, 'package.json'), 'utf8'));
        const destination = path.join(
            resources,
            'third-party/ios-fetch',
            `${manifest.name}-${manifest.version}`,
        );
        fs.mkdirSync(destination, { recursive: true });
        for (const file of fs.readdirSync(source)) {
            if (file === 'package.json' || /^(?:license|copying|readme)(?:\.|$)/i.test(file)) {
                fs.copyFileSync(path.join(source, file), path.join(destination, file));
            }
        }
    }
}

if (!store) {
    prepareNodeMobile();
}
prepareResources();
const ffmpeg = !store && simulator ? path.resolve('output/dependencies/ffmpeg-simulator/frameworks') : '';
if (ffmpeg && !prepareOnly) {
    run(process.execPath, ['scripts/prepare-ios-ffmpeg.cjs']);
}
if (prepareOnly) {
    process.exit(0);
}
// Xcode archive leaves product aliases pointing into its temporary install root.
// Unlink only those generated aliases before touching the ordinary build products.
if (store && !simulator && fs.existsSync(build)) {
    run('find', [build, '-type', 'l', '-lname', '*/ArchiveIntermediates/RhineMusicDatabase/*', '-delete']);
}
// Xcode retains removed frameworks and resources across incremental builds.
if (store || simulator) {
    for (const name of ['avcodec', 'avformat', 'avutil', 'swresample', 'swscale']) {
        const framework = `lib${name}.framework`;
        fs.rmSync(path.join(build, 'Release', framework), { recursive: true, force: true });
        if (store) fs.rmSync(path.join(app, 'Frameworks', framework), { recursive: true, force: true });
    }
}
if (store) {
    fs.rmSync(path.join(app, 'RhineAssets/third-party/FFmpeg'), { recursive: true, force: true });
}
// 旧资源目录会让系统把 iOS 应用误识别为旧式 Bundle，增量构建也必须清理。
fs.rmSync(path.join(app, 'resources'), { recursive: true, force: true });
// 删除旧归属副本，避免依赖布局变化后增量打包残留已移除的目录。
fs.rmSync(path.join(app, 'RhineAssets/third-party/ios-fetch'), {
    recursive: true,
    force: true,
});
run(path.join(kit, 'bin/qt-cmake'), [
    '-S',
    '.',
    '-B',
    build,
    '-G',
    'Xcode',
    `-DCMAKE_OSX_SYSROOT=${simulator ? 'iphonesimulator' : 'iphoneos'}`,
    '-DCMAKE_OSX_ARCHITECTURES=arm64',
    '-DCMAKE_OSX_DEPLOYMENT_TARGET=18.0',
    '-DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO',
    ...(store ? [] : [`-DRHINE_NODE_MOBILE_ROOT=${dependencies}`]),
    `-DRHINE_IOS_RESOURCES=${resources}`,
    store ? '-URHINE_IOS_FFMPEG_ROOT' : `-DRHINE_IOS_FFMPEG_ROOT=${ffmpeg}`,
    '-DRHINE_PACKAGE_APP=OFF',
    ...distributionArgs(),
    `-DRHINE_IOS_TEAM=${cmakeTeam}`,
    `-DRHINE_IOS_PROFILE=${cmakeProfile}`,
    ...(store ? [
        '-DCMAKE_XCODE_ATTRIBUTE_SKIP_INSTALL=YES',
        `-DRHINE_NON_EXEMPT_ENCRYPTION=${process.env.ITS_APP_USES_NON_EXEMPT_ENCRYPTION || ''}`,
        `-DUSE_MUSICKIT_MOCK=${mock ? 'ON' : 'OFF'}`,
        `-DUSE_MUSICKIT_LOCAL=${local ? 'ON' : 'OFF'}`,
        `-DRHINE_IOS_BUNDLE_ID=${bundleID}`,
        `-DRHINE_IOS_BUILD_NUMBER=${buildNumber}`,
    ] : []),
    `-DRHINE_ECHO_SIREN_TEST=${sirenTest ? 'ON' : 'OFF'}`,
    ...(store && process.env.RHINE_PRIVACY_URL ? [`-DRHINE_PRIVACY_URL=${process.env.RHINE_PRIVACY_URL}`] : []),
    `-DRHINE_SENTRY_ENVIRONMENT=${sentryEnvironment(version)}`,
    `-DRHINE_VERSION=${store && !version.release ? process.env.MARKETING_VERSION || version.version : version.version}`,
    `-DRHINE_RELEASE_BUILD=${version.release ? 'ON' : 'OFF'}`,
]);
const distribution = readDistribution(build);
if (distribution.profile !== (store ? 'appstore' : 'community')) {
    throw new Error('Unexpected iOS distribution profile');
}
if (!distribution.sentry) {
    fs.rmSync(path.join(app, 'PrivacyInfo.xcprivacy'), { force: true });
    fs.rmSync(path.join(app, 'SentryCocoa-LICENSE.md'), { force: true });
    fs.rmSync(path.join(app, 'Frameworks/SentryObjC.framework'), {
        recursive: true,
        force: true,
    });
}
run('cmake', [
    '--build',
    build,
    '--config',
    config,
    '--target',
    'RhineMusicDatabase',
    '--',
    '-jobs',
    process.env.RHINE_BUILD_JOBS || '4',
    ...(signed ? ['-allowProvisioningUpdates'] : ['CODE_SIGNING_ALLOWED=NO']),
]);
if (!fs.existsSync(app)) {
    throw new Error(`Built application missing: ${app}`);
}
// Xcode 增量构建会保留已从资源清单移除的旧文件，审计前只清理成品中的 Finder 元数据。
run('find', [app, '-type', 'f', '-name', '.DS_Store', '-delete']);
run(process.env.PYTHON || 'python3', [
    'scripts/audit-ios.py',
    app,
    '--distribution',
    path.join(build, 'rhine-distribution.json'),
    ...(simulator ? ['--simulator'] : []),
    ...(sirenTest ? ['--siren-test'] : []),
    ...(mock ? ['--mock'] : []),
    ...(local ? ['--local'] : []),
    ...(store ? ['--bundle-id', bundleID] : []),
]);
if (signed) {
    run('codesign', ['--verify', '--deep', '--strict', app]);
    const staging = path.join(artifactRoot, 'ios-signed');
    fs.rmSync(staging, { recursive: true, force: true });
    fs.mkdirSync(path.join(staging, 'Payload'), { recursive: true });
    fs.cpSync(app, path.join(staging, 'Payload', product + '.app'), { recursive: true });
    const ipa = path.join(artifactRoot, product + '-ios-signed.ipa');
    fs.rmSync(ipa, { force: true });
    run('ditto', ['-c', '-k', '--norsrc', '--noextattr', '--noqtn', '--keepParent', 'Payload', ipa], {
        cwd: staging,
    });
    console.log(`Signed device app: ${app}`);
    console.log(`Signed IPA: ${ipa}`);
} else if (simulator) {
    run('codesign', ['--force', '--deep', '--sign', '-', app]);
    console.log(`Simulator app: ${app}`);
} else {
    const staging = path.join(artifactRoot, 'ios-unsigned');
    fs.rmSync(staging, { recursive: true, force: true });
    fs.mkdirSync(path.join(staging, 'Payload'), { recursive: true });
    fs.cpSync(app, path.join(staging, 'Payload', product + '.app'), { recursive: true });
    const ipa = path.join(artifactRoot, product + '-ios-unsigned.ipa');
    fs.rmSync(ipa, { force: true });
    run('ditto', ['-c', '-k', '--norsrc', '--noextattr', '--noqtn', '--keepParent', 'Payload', ipa], {
        cwd: staging,
    });
    fs.copyFileSync(
        ipa,
        path.join(artifactRoot, `${product}-${packageIdentity(version)}-ios-unsigned.ipa`),
    );
    console.log(`Unsigned IPA (requires signing before installation): ${ipa}`);
}
