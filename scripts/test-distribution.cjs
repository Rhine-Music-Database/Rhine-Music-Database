const assert = require('node:assert/strict');
const { spawnSync } = require('node:child_process');
const { test } = require('node:test');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { distributionArgs, readDistribution } = require('./distribution.cjs');

function check(system, expected, env = {}, error) {
    const args = [
        '-DCMAKE_SYSTEM_NAME=' + system,
        '-DEXPECTED=' + expected,
        ...distributionArgs(env),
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
    check('Windows', 'DSP;UPDATER;SENTRY;SQL_CACHE;D3D12_BACKEND;FIDELITYFX;REHEARSAL');
    check('Linux', 'UPDATER;SQL_CACHE;FIDELITYFX;REHEARSAL', { RHINE_ENABLE_SENTRY: 'ON', RHINE_ENABLE_DSP: 'ON' });
    for (const system of ['Darwin', 'iOS']) {
        check(system, 'DSP;UPDATER;SENTRY;SQL_CACHE' + (system === 'Darwin' ? ';REHEARSAL' : ''), {
            RHINE_ENABLE_REHEARSAL: 'ON',
            RHINE_ENABLE_FIDELITYFX: 'ON',
            RHINE_ENABLE_D3D12_BACKEND: 'ON',
        });
    }
    check('Windows', 'UPDATER;SENTRY', {
        RHINE_ENABLE_FIDELITYFX: 'OFF',
        RHINE_ENABLE_DSP: 'OFF',
        RHINE_ENABLE_SQL_CACHE: 'OFF',
        RHINE_ENABLE_REHEARSAL: 'OFF',
        RHINE_ENABLE_D3D12_BACKEND: 'OFF',
    });
    check('Linux', '', { RHINE_DISTRIBUTION: 'unknown' }, /Unsupported RHINE_DISTRIBUTION/);
    check('Linux', '', { RHINE_ENABLE_FIDELITYFX: 'OF' }, /RHINE_ENABLE_FIDELITYFX must be ON or OFF/);
});

test('appstore ignores cached community overrides and rejects unsupported platforms', () => {
    const env = { RHINE_DISTRIBUTION: 'appstore', RHINE_ENABLE_UPDATER: 'ON', RHINE_ENABLE_SENTRY: 'ON' };
    check('iOS', 'DSP;SQL_CACHE', env);
    check('iOS', '', { ...env, RHINE_ENABLE_DSP: 'OFF', RHINE_ENABLE_SQL_CACHE: 'OFF' });
    check('Darwin', 'DSP;SQL_CACHE', env);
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

test('MusicKit test modes cannot be mixed or shipped', () => {
    const cases = [
        ['build-ios.cjs', { USE_MUSICKIT_MOCK: '1', USE_MUSICKIT_LOCAL: '1' }, /Choose one local/],
        ['build-ios.cjs', { USE_MUSICKIT_LOCAL: '1', RHINE_VERSION: '1.0.0' }, /Choose one local/],
        ['build-ios.cjs', { USE_MUSICKIT_MOCK: '1', RHINE_VERSION: '1.0.0' }, /Choose one local/],
        ['build-macos-appstore.cjs', { USE_MUSICKIT_MOCK: '1' }, /Live MusicKit only/],
        ['build-macos-appstore.cjs', { USE_MUSICKIT_LOCAL: '1' }, /Live MusicKit only/],
        ['build-macos-appstore.cjs', { RHINE_ECHO_SIREN_TEST: '1' }, /Live MusicKit only/],
        ['archive-appstore.cjs', { USE_MUSICKIT_MOCK: '1' }, /Live MusicKit only/],
        ['archive-appstore.cjs', { USE_MUSICKIT_LOCAL: '1' }, /Live MusicKit only/],
    ].filter(([script]) => fs.existsSync(path.join(__dirname, script)));
    assert.ok(cases.length > 0);
    for (const [script, flags, message] of cases) {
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
});

test('Android Apple Music switch is reset by distributionArgs and forwarded by the Android build script', () => {
    const cleared = distributionArgs({});
    assert.ok(cleared.includes('-URHINE_ENABLE_ANDROID_APPLE_MUSIC'), 'distributionArgs must clear the switch');
    const enabled = distributionArgs({ RHINE_ENABLE_ANDROID_APPLE_MUSIC: 'ON' });
    assert.ok(enabled.includes('-DRHINE_ENABLE_ANDROID_APPLE_MUSIC=ON'));

    const script = fs.readFileSync(path.resolve(__dirname, 'build-flutter-android.cjs'), 'utf8');
    assert.match(script, /RHINE_ENABLE_ANDROID_APPLE_MUSIC/);
    assert.match(script, /rhineAndroidAppleMusic=/);

    // Gradle 侧必须从 gitignored 目录读取 .aar，并在开关 ON 且缺文件时失败。
    const gradle = fs.readFileSync(path.resolve(__dirname, '../android/app/build.gradle.kts'), 'utf8');
    assert.match(gradle, /rhineAndroidAppleMusic/);
    assert.match(gradle, /vendor\/apple-musickit-android/);
    assert.match(gradle, /appleMusicAars/);
    const manifest = fs.readFileSync(
        path.resolve(__dirname, '../android/app/src/main/AndroidManifest.xml'),
        'utf8',
    );
    assert.match(manifest, /com\.apple\.android\.music/);
    assert.match(manifest, /com\.apple\.android\.sdk\.authentication\.SDKUriHandlerActivity/);
    const gitignore = fs.readFileSync(path.resolve(__dirname, '../.gitignore'), 'utf8');
    assert.match(gitignore, /vendor\/apple-musickit-android\//);

    // 非 Android 平台必须拒绝开启该开关（特性只在 Android 路径编译）。
    const result = spawnSync('cmake', [
        '-DCMAKE_SYSTEM_NAME=Linux',
        '-DRHINE_ENABLE_ANDROID_APPLE_MUSIC=ON',
        '-P',
        'scripts/test-distribution.cmake',
    ], { encoding: 'utf8' });
    assert.notEqual(result.status, 0);
    assert.match(result.stderr, /only supported on Android/);
});
