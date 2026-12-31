// 沿用 iOS 商店版的本地团队、应用标识和版本。手动描述文件按平台独立指定。
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { execFileSync } = require('node:child_process');
const { buildVersion } = require('./release-version.cjs');
const { unlinkArchiveProducts } = require('./xcode-products.cjs');

process.chdir(path.resolve(__dirname, '..'));
if (fs.existsSync('.appstore.local')) {
    process.loadEnvFile('.appstore.local');
}
const env = process.env;
if ([env.USE_MUSICKIT_MOCK, env.USE_MUSICKIT_LOCAL, env.RHINE_ECHO_SIREN_TEST].some(
    flag => flag && !['0', 'OFF'].includes(flag))) {
    throw new Error('Live MusicKit only');
}
const team = env.DEVELOPMENT_TEAM;
const bundle = env.PRODUCT_BUNDLE_IDENTIFIER || 'top.mikequ.rhinemusic';
const number = env.CURRENT_PROJECT_VERSION || '1';
if (!/^[A-Z0-9]{10}$/.test(team || '') || !/^[a-zA-Z0-9-]+(?:[.][a-zA-Z0-9-]+)+$/.test(bundle)
    || !/^[1-9][0-9]*$/.test(number) || !env.MARKETING_VERSION) {
    throw new Error('Check DEVELOPMENT_TEAM, PRODUCT_BUNDLE_IDENTIFIER and version fields in .appstore.local');
}
const version = buildVersion(env.MARKETING_VERSION);
const build = 'output/appstore/mac-xcode';
const qt = env.QT_ROOT || path.join(os.homedir(), 'Qt/6.12.0/macos');
execFileSync('cmake', [
    '-S', '.', '-B', build, '-G', 'Xcode',
    `-DCMAKE_PREFIX_PATH=${qt}`,
    '-DRHINE_DISTRIBUTION=appstore',
    `-DRHINE_NON_EXEMPT_ENCRYPTION=${env.ITS_APP_USES_NON_EXEMPT_ENCRYPTION || ''}`,
    '-DRHINE_RELEASE_BUILD=ON',
    '-DRHINE_PACKAGE_APP=ON',
    '-DCMAKE_XCODE_ATTRIBUTE_SKIP_INSTALL=YES',
    `-DRHINE_VERSION=${version.version}`,
    `-DRHINE_MAC_BUILD_NUMBER=${number}`,
    `-DRHINE_MAC_TEAM=${team}`,
    `-DRHINE_MAC_BUNDLE_ID=${bundle}`,
    `-DRHINE_MAC_PROFILE=${env.RHINE_MAC_PROFILE || ''}`,
    ...(env.RHINE_PRIVACY_URL ? [`-DRHINE_PRIVACY_URL=${env.RHINE_PRIVACY_URL}`] : ['-URHINE_PRIVACY_URL']),
], { stdio: 'inherit' });
if (!process.argv.includes('--prepare-only')) {
    unlinkArchiveProducts(build);
    execFileSync('xcodebuild', [
        '-project', path.join(build, 'RhineMusicDatabase.xcodeproj'),
        '-scheme', 'RhineMusicDatabase', '-configuration', 'Release', '-destination', 'platform=macOS',
        ...(env.RHINE_MAC_PROFILE ? [] : ['-allowProvisioningUpdates']), 'build',
    ], { stdio: 'inherit' });
    const app = path.join(build, 'Release/RhineMusicDatabase.app');
    execFileSync('codesign', ['--verify', '--deep', '--strict', app], { stdio: 'inherit' });
    execFileSync(process.execPath, ['scripts/check-distribution.cjs', build, app], { stdio: 'inherit' });
}
