const assert = require('node:assert/strict');
const { spawnSync } = require('node:child_process');
const { test } = require('node:test');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { distributionArgs, readDistribution, deployWindowsMusic } = require('./distribution.cjs');
const { stageApplication } = require('./installer-windows.cjs');
const { unlinkArchiveProducts } = require('./xcode-products.cjs');

for (const profile of ['appstore', 'community']) {
    test(
        'reject stale MusicKit JS helper in ' + profile + ' package when disabled',
        { skip: process.platform !== 'darwin' },
        (t) => {
            const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-web-payload-'));
            t.after(() => fs.rmSync(root, { recursive: true, force: true }));
            fs.writeFileSync(
                path.join(root, 'rhine-distribution.json'),
                JSON.stringify({ profile, updater: false, sentry: false }),
            );
            if (profile === 'community') {
                fs.writeFileSync(path.join(root, 'rhine-musickit-js.txt'), 'OFF');
            }
            fs.mkdirSync(path.join(root, 'Contents/Helpers/RhineMusicWebHost.app'), { recursive: true });
            const result = spawnSync(process.execPath, ['scripts/check-distribution.cjs', root, root], {
                encoding: 'utf8',
            });
            assert.notEqual(result.status, 0);
            assert.match(result.stderr, /Unexpected.*RhineMusicWebHost/);
        },
    );
}

function check(system, expected, env = {}, error) {
    const args = [
        '-DCMAKE_SYSTEM_NAME=' + system,
        '-DEXPECTED=' + expected,
        ...distributionArgs(env),
        ...(env.RHINE_ECHO_SIREN_TEST === 'ON' ? ['-DRHINE_ECHO_SIREN_TEST=ON'] : []),
        '-P',
        'scripts/test-distribution.cmake',
    ];
    const result = spawnSync('cmake', args, { encoding: 'utf8' });
    if (error) {
        assert.notEqual(result.status, 0);
        assert.match(result.stderr, error);
    } else {
        assert.equal(result.status, 0, result.stderr);
    }
}

test('community platform limits and npm overrides', () => {
    check('Windows', 'DSP;UPDATER;SENTRY;SQL_CACHE;D3D12_BACKEND;FIDELITYFX;REHEARSAL;MUSICKIT_JS');
    check('Linux', 'UPDATER;SQL_CACHE;FIDELITYFX;REHEARSAL', { RHINE_ENABLE_SENTRY: 'ON', RHINE_ENABLE_DSP: 'ON' });
    for (const system of ['Darwin', 'iOS']) {
        check(system, 'DSP;UPDATER;SENTRY;SQL_CACHE' + (system === 'Darwin' ? ';REHEARSAL;MUSICKIT_JS' : ''), {
            RHINE_ENABLE_REHEARSAL: 'ON',
            RHINE_ENABLE_FIDELITYFX: 'ON',
            RHINE_ENABLE_D3D12_BACKEND: 'ON',
        });
    }
    check('Windows', 'UPDATER;SENTRY;MUSICKIT_JS', {
        RHINE_ENABLE_FIDELITYFX: 'OFF',
        RHINE_ENABLE_DSP: 'OFF',
        RHINE_ENABLE_SQL_CACHE: 'OFF',
        RHINE_ENABLE_REHEARSAL: 'OFF',
        RHINE_ENABLE_D3D12_BACKEND: 'OFF',
    });
    check('Linux', '', { RHINE_DISTRIBUTION: 'unknown' }, /Unsupported RHINE_DISTRIBUTION/);
    check('Linux', '', { RHINE_ENABLE_FIDELITYFX: 'OF' }, /RHINE_ENABLE_FIDELITYFX must be ON or OFF/);
});

test('MusicKit JS defaults to Windows and macOS community builds and honors explicit opt-out', () => {
    const mac = 'DSP;UPDATER;SENTRY;SQL_CACHE;REHEARSAL';
    check('Darwin', mac + ';MUSICKIT_JS');
    check('Darwin', mac, { RHINE_ENABLE_MUSICKIT_JS: 'OFF' });
    check('Darwin', '', { RHINE_ENABLE_MUSICKIT_JS: 'OF' }, /RHINE_ENABLE_MUSICKIT_JS must be ON or OFF/);
    const enabled = { RHINE_ENABLE_MUSICKIT_JS: 'ON' };
    check('Windows', 'DSP;UPDATER;SENTRY;SQL_CACHE;D3D12_BACKEND;FIDELITYFX;REHEARSAL;MUSICKIT_JS', enabled);
    check('Windows', 'DSP;UPDATER;SENTRY;SQL_CACHE;D3D12_BACKEND;FIDELITYFX;REHEARSAL', {
        RHINE_ENABLE_MUSICKIT_JS: 'OFF',
    });
    check('Windows', '', { RHINE_ENABLE_MUSICKIT_JS: 'OF' }, /RHINE_ENABLE_MUSICKIT_JS must be ON or OFF/);
    check('Linux', 'UPDATER;SQL_CACHE;FIDELITYFX;REHEARSAL', enabled);
    check('iOS', 'DSP;UPDATER;SENTRY;SQL_CACHE', enabled);
    for (const system of ['Darwin', 'iOS']) {
        check(system, 'SQL_CACHE', { ...enabled, RHINE_DISTRIBUTION: 'appstore' });
    }
    assert(distributionArgs({}).includes('-URHINE_ENABLE_MUSICKIT_JS'));
});

test('Windows music payload follows the build flag and rejects partial packages', (t) => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-win-music-'));
    t.after(() => fs.rmSync(root, { recursive: true, force: true }));
    const flag = path.join(root, 'rhine-musickit-js.txt');
    const app = path.join(root, 'app');
    fs.mkdirSync(app);
    fs.mkdirSync(path.join(root, 'MusicKitJS'));
    const files = [
        'RhineMusicWebHost.exe',
        'MusicKitJS/player.html',
        'MusicKitJS/LICENSE.txt',
        'MusicKitJS/NOTICE.txt',
    ];
    for (const file of files) {
        fs.writeFileSync(path.join(root, file), file);
    }
    fs.writeFileSync(flag, 'OFF');
    deployWindowsMusic(root, app);
    assert.deepEqual(fs.readdirSync(app), []);
    fs.writeFileSync(flag, 'ON');
    deployWindowsMusic(root, app);
    const staged = path.join(root, 'installer');
    stageApplication(app, staged);
    for (const file of files) {
        assert.equal(fs.readFileSync(path.join(staged, file), 'utf8'), file);
    }
    fs.unlinkSync(path.join(root, 'MusicKitJS/player.html'));
    assert.throws(() => deployWindowsMusic(root, app), /player.html/);
});

test('appstore ignores cached community overrides and rejects unsupported platforms', () => {
    const env = { RHINE_DISTRIBUTION: 'appstore', RHINE_ENABLE_UPDATER: 'ON', RHINE_ENABLE_SENTRY: 'ON' };
    check('iOS', 'SQL_CACHE', { ...env, RHINE_ENABLE_DSP: 'ON' });
    check('iOS', 'DSP;SQL_CACHE', { ...env, RHINE_ECHO_SIREN_TEST: 'ON' });
    check('iOS', '', { ...env, RHINE_ENABLE_DSP: 'OFF', RHINE_ENABLE_SQL_CACHE: 'OFF' });
    check('Darwin', 'SQL_CACHE', { ...env, RHINE_ENABLE_DSP: 'ON' });
    for (const system of ['Windows', 'Linux']) {
        check(system, '', env, /appstore requires iOS/);
    }
});

test('default iOS build restores community after appstore in the same CMake cache', (t) => {
    const source = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-distribution-'));
    t.after(() => fs.rmSync(source, { recursive: true, force: true }));
    const build = path.join(source, 'build');
    const config = path.resolve(__dirname, '../cmake/Distribution.cmake').replaceAll('\\', '/');
    fs.writeFileSync(
        path.join(source, 'CMakeLists.txt'),
        `cmake_minimum_required(VERSION 3.24)
project(DistributionTest NONE)
set(CMAKE_SYSTEM_NAME iOS)
include("${config}")
`,
    );
    function configure(env) {
        const args = ['-S', source, '-B', build, ...distributionArgs(env)];
        const result = spawnSync('cmake', args, { encoding: 'utf8' });
        assert.equal(result.status, 0, result.stderr);
        return readDistribution(build);
    }
    const community = { profile: 'community', updater: true, sentry: true };
    assert.deepEqual(configure({}), community);
    assert.deepEqual(configure({ RHINE_DISTRIBUTION: 'appstore' }), {
        profile: 'appstore',
        updater: false,
        sentry: false,
    });
    assert.deepEqual(configure({}), community);
});

test('Xcode build after archive detaches only this scheme’s product links', {
    skip: process.platform === 'win32',
}, (t) => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-xcode-'));
    t.after(() => fs.rmSync(root, { recursive: true, force: true }));
    const build = path.join(root, 'mac-xcode');
    const release = path.join(build, 'Release');
    const app = path.join(release, 'RhineMusicDatabase.app');
    const contents = path.join(app, 'Contents');
    const library = path.join(build, 'build', 'Core.build', 'Release', 'libRhineCore.a');
    const archive = path.join(root, 'ArchiveIntermediates', 'RhineMusicDatabase');
    const original = path.join(archive, 'UninstalledProducts', 'libRhineCore.a');
    fs.mkdirSync(release, { recursive: true });
    fs.mkdirSync(path.dirname(library), { recursive: true });
    fs.mkdirSync(path.dirname(original), { recursive: true });
    fs.writeFileSync(original, 'archived');
    fs.symlinkSync(path.relative(release, path.join(archive, 'Applications', 'RhineMusicDatabase.app')), app);
    fs.symlinkSync(original, library);
    const unrelated = path.join(release, 'Other.app');
    fs.symlinkSync('../../ArchiveIntermediates/Other/Applications/Other.app', unrelated);
    assert.throws(() => fs.mkdirSync(contents, { recursive: true }), { code: /^(ENOENT|EEXIST)$/ });

    unlinkArchiveProducts(build);
    fs.mkdirSync(contents, { recursive: true });
    fs.writeFileSync(library, 'rebuilt');
    unlinkArchiveProducts(build);
    assert.ok(fs.statSync(contents).isDirectory());
    assert.ok(fs.lstatSync(unrelated).isSymbolicLink());
    assert.equal(fs.readFileSync(original, 'utf8'), 'archived');
    assert.equal(fs.readFileSync(library, 'utf8'), 'rebuilt');
});

test('MusicKit test modes cannot be mixed or shipped', () => {
    for (const [script, flags, message] of [
        ['build-ios.cjs', { USE_MUSICKIT_MOCK: '1', USE_MUSICKIT_LOCAL: '1' }, /Choose one local/],
        ['build-ios.cjs', { USE_MUSICKIT_LOCAL: '1', RHINE_VERSION: '1.0.0' }, /Choose one local/],
        ['build-ios.cjs', { USE_MUSICKIT_MOCK: '1', RHINE_VERSION: '1.0.0' }, /Choose one local/],
        ['build-macos-appstore.cjs', { USE_MUSICKIT_MOCK: '1' }, /Live MusicKit only/],
        ['build-macos-appstore.cjs', { USE_MUSICKIT_LOCAL: '1' }, /Live MusicKit only/],
        ['build-macos-appstore.cjs', { RHINE_ECHO_SIREN_TEST: '1' }, /Live MusicKit only/],
        ['archive-appstore.cjs', { USE_MUSICKIT_MOCK: '1' }, /Live MusicKit only/],
        ['archive-appstore.cjs', { USE_MUSICKIT_LOCAL: '1' }, /Live MusicKit only/],
    ]) {
        const result = spawnSync(process.execPath, [path.join(__dirname, script)], {
            encoding: 'utf8',
            env: { ...process.env, RHINE_DISTRIBUTION: 'appstore', ...flags },
        });
        assert.notEqual(result.status, 0);
        assert.match(result.stderr, message);
    }
});

test('App Store default privacy policy URL is valid HTTPS', () => {
    const expected = 'https://github.com/Rhine-Music-Database/Rhine-Music-Database/blob/main/docs/PRIVACY.md';
    const musicCmake = fs.readFileSync(path.resolve(__dirname, '../Qt/MusicKit.cmake'), 'utf8');
    const urlMatch = musicCmake.match(/set\(RHINE_PRIVACY_URL "([^"]+)" CACHE STRING/);
    assert.ok(urlMatch, 'Qt/MusicKit.cmake must define default RHINE_PRIVACY_URL');
    assert.equal(urlMatch[1], expected);
    assert.match(urlMatch[1], /^https:\/\/[A-Za-z0-9.-]+\/[A-Za-z0-9_/%.~-]*$/);
    const example = fs.readFileSync(path.resolve(__dirname, '../.appstore.local.example'), 'utf8');
    assert.ok(example.includes(`RHINE_PRIVACY_URL=${expected}`));
});
