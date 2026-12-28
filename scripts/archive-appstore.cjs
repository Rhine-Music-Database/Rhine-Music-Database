// Build a local App Store Connect export. Never upload from this script.
const fs = require('node:fs');
const path = require('node:path');
const { execFileSync } = require('node:child_process');
const { buildVersion } = require('./release-version.cjs');

process.chdir(path.resolve(__dirname, '..'));
if (fs.existsSync('.appstore.local')) process.loadEnvFile('.appstore.local');
const env = process.env;
if ([env.USE_MUSICKIT_MOCK, env.USE_MUSICKIT_LOCAL, env.RHINE_ECHO_SIREN_TEST].some(
    flag => flag && !['0', 'OFF'].includes(flag))) throw new Error('Live MusicKit only');
env.RHINE_PRIVACY_URL = env.RHINE_PRIVACY_URL || 'https://github.com/Rhine-Music-Database/Rhine-Music-Database/blob/main/docs/PRIVACY.md';
for (const name of ['DEVELOPMENT_TEAM', 'PRODUCT_BUNDLE_IDENTIFIER', 'MARKETING_VERSION',
    'CURRENT_PROJECT_VERSION', 'RHINE_PRIVACY_URL']) {
    if (!env[name]) throw new Error('Missing ' + name);
}
env.RHINE_DISTRIBUTION = 'appstore';
env.RHINE_VERSION = buildVersion(env.MARKETING_VERSION).version;
const build = 'output/appstore/ios-device-build';
const dir = path.resolve('output/appstore/archives', env.RHINE_VERSION + '-' + env.CURRENT_PROJECT_VERSION);
const archive = path.join(dir, 'Echo.xcarchive');
const options = path.join(dir, 'ExportOptions.plist');
const profile = env.PROVISIONING_PROFILE_SPECIFIER;
const config = {
    method: 'app-store-connect', destination: 'export', teamID: env.DEVELOPMENT_TEAM,
    manageAppVersionAndBuildNumber: false,
    signingStyle: profile ? 'manual' : 'automatic',
    ...(profile ? { signingCertificate: 'Apple Distribution',
        provisioningProfiles: { [env.PRODUCT_BUNDLE_IDENTIFIER]: profile } } : {}),
};
function run(cmd, args) {
    execFileSync(cmd, args, { stdio: 'inherit' });
}
run(process.execPath, ['scripts/build-ios.cjs']);
fs.mkdirSync(dir, { recursive: true });
execFileSync('plutil', ['-convert', 'xml1', '-o', options, '-'], { input: JSON.stringify(config) });
const provisioning = profile ? [] : ['-allowProvisioningUpdates'];
run('xcodebuild', ['-project', build + '/RhineMusicDatabase.xcodeproj', '-scheme', 'RhineMusicDatabase',
    '-configuration', 'Release', '-destination', 'generic/platform=iOS', '-archivePath', archive,
    ...provisioning, 'archive']);
const app = path.join(archive, 'Products/Applications/RhineMusicDatabase.app');
run('codesign', ['--verify', '--deep', '--strict', app]);
run('python3', ['scripts/appstore_preflight.py', '--app', app]);
run('xcodebuild', ['-exportArchive', '-archivePath', archive, '-exportOptionsPlist', options,
    '-exportPath', path.join(dir, 'export'), ...provisioning]);
