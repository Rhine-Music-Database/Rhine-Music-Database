const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawnSync } = require('node:child_process');
const test = require('node:test');

const root = path.resolve(__dirname, '..');
const checker = path.join(root, 'scripts', 'check-android-16kb.py');
const python = process.env.PYTHON || 'python3';

function runChecker(args) {
    return spawnSync(python, [checker, ...args], {
        cwd: root,
        encoding: 'utf8',
    });
}

/** 构造最小的 ELF64 共享库头，loads 为 [p_offset, p_vaddr, p_align]。 */
function createElf64(loads) {
    const phOffset = 64;
    const phEntrySize = 56;
    const buffer = Buffer.alloc(phOffset + phEntrySize * loads.length);
    buffer.write('\x7fELF', 0, 'latin1');
    buffer[4] = 2; // ELFCLASS64
    buffer[5] = 1; // ELFDATA2LSB
    buffer[6] = 1; // EV_CURRENT
    buffer.writeUInt16LE(3, 16); // ET_DYN
    buffer.writeUInt16LE(183, 18); // EM_AARCH64
    buffer.writeUInt32LE(1, 20); // EV_CURRENT
    buffer.writeBigUInt64LE(BigInt(phOffset), 32);
    buffer.writeUInt16LE(64, 52);
    buffer.writeUInt16LE(phEntrySize, 54);
    buffer.writeUInt16LE(loads.length, 56);
    for (const [index, [offset, vaddr, align]] of loads.entries()) {
        const base = phOffset + phEntrySize * index;
        buffer.writeUInt32LE(1, base); // PT_LOAD
        buffer.writeUInt32LE(5, base + 4); // PF_R | PF_X
        buffer.writeBigUInt64LE(BigInt(offset), base + 8);
        buffer.writeBigUInt64LE(BigInt(vaddr), base + 16);
        buffer.writeBigUInt64LE(16n, base + 32);
        buffer.writeBigUInt64LE(16n, base + 40);
        buffer.writeBigUInt64LE(BigInt(align), base + 48);
    }
    return buffer;
}

function createZip(zipPath, entries) {
    const script = [
        'import sys, zipfile',
        'with zipfile.ZipFile(sys.argv[1], "w") as archive:',
        '    for item in sys.argv[2:]:',
        '        source, name = item.split("=", 1)',
        '        archive.write(source, name)',
    ].join('\n');
    const result = spawnSync(
        python,
        ['-c', script, zipPath, ...entries.map(([source, name]) => `${source}=${name}`)],
        { encoding: 'utf8' },
    );
    assert.equal(result.status, 0, result.stderr || result.stdout);
}

test('accepts ELF LOAD segments aligned to 16 KB or larger multiples', () => {
    const rootTemp = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-16kb-ok-'));
    try {
        const file = path.join(rootTemp, 'libok.so');
        fs.writeFileSync(
            file,
            createElf64([
                [0, 0, 0x4000],
                [0x10000, 0x10000, 0x10000],
            ]),
        );
        const result = runChecker([file]);
        assert.equal(result.status, 0, result.stderr || result.stdout);
        assert.match(result.stdout, /16 KB ELF alignment OK: 1 libraries/);
    } finally {
        fs.rmSync(rootTemp, { recursive: true, force: true });
    }
});

test('rejects 4 KB ELF LOAD alignment and mismatched vaddr/offset congruence', () => {
    const rootTemp = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-16kb-bad-'));
    try {
        const fourK = path.join(rootTemp, 'libfourk.so');
        fs.writeFileSync(fourK, createElf64([[0, 0, 0x1000]]));
        const fourKResult = runChecker([fourK]);
        assert.equal(fourKResult.status, 1);
        assert.match(fourKResult.stderr, /0x1000/);
        assert.match(fourKResult.stderr, /0x4000/);

        const misaligned = path.join(rootTemp, 'libgap.so');
        fs.writeFileSync(misaligned, createElf64([[0x1000, 0x2000, 0x4000]]));
        const gapResult = runChecker([misaligned]);
        assert.equal(gapResult.status, 1);
        assert.match(gapResult.stderr, /vaddr/);
        assert.match(gapResult.stderr, /offset/);
    } finally {
        fs.rmSync(rootTemp, { recursive: true, force: true });
    }
});

test('checks APK/zip lib entries without extracting them to disk', () => {
    const rootTemp = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-16kb-zip-'));
    try {
        const good = path.join(rootTemp, 'good.so');
        const bad = path.join(rootTemp, 'bad.so');
        fs.writeFileSync(good, createElf64([[0, 0, 0x4000]]));
        fs.writeFileSync(bad, createElf64([[0, 0, 0x1000]]));

        const goodApk = path.join(rootTemp, 'good.apk');
        createZip(goodApk, [[good, 'lib/arm64-v8a/libgood.so']]);
        const goodResult = runChecker([goodApk]);
        assert.equal(goodResult.status, 0, goodResult.stderr || goodResult.stdout);
        assert.match(goodResult.stdout, /16 KB ELF alignment OK: 1 libraries/);

        const badApk = path.join(rootTemp, 'bad.apk');
        createZip(badApk, [[bad, 'lib/arm64-v8a/libbad.so']]);
        const badResult = runChecker([badApk]);
        assert.equal(badResult.status, 1);
        assert.match(badResult.stderr, /lib\/arm64-v8a\/libbad\.so/);
    } finally {
        fs.rmSync(rootTemp, { recursive: true, force: true });
    }
});

test('npm, qmake/CMake, Gradle, libnode and CI all pin the 16 KB build path', () => {
    const pkg = JSON.parse(fs.readFileSync(path.join(root, 'package.json'), 'utf8'));
    assert.equal(pkg.scripts['build:libnode:android'], 'bash scripts/build-libnode-android.sh');
    assert.equal(pkg.scripts['check:android-16kb'], 'python3 scripts/check-android-16kb.py');
    assert.equal(pkg.scripts['test:android-16kb'], 'node --test scripts/test-android-16kb.cjs');

    const expectations = [
        [
            'scripts/build-qt-android.cjs',
            ['ANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON', '-Wl,-z,max-page-size=16384', 'check-android-16kb.py'],
        ],
        [
            'scripts/build-flutter-android.cjs',
            ['ANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON', 'check-android-16kb.py'],
        ],
        ['scripts/build-android.cjs', ['prepareLibnode', 'build:libnode:android', 'check-android-16kb.py']],
        ['CMakeLists.txt', ['-Wl,-z,max-page-size=16384']],
        ['android/app/src/main/cpp/CMakeLists.txt', ['-Wl,-z,max-page-size=16384']],
        ['android/app/build.gradle.kts', ['ANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON', 'isElf16KbAligned']],
        [
            '.github/workflows/flutter.yaml',
            ['ndk;24.0.8215888', 'build:libnode:android', 'check:android-16kb'],
        ],
        [
            'vendor/nodejs-mobile/android-source.json',
            ['d9552e0e01ed5bdbe12a31d1ce6c0877a4f39580', 'max-page-size=16384'],
        ],
        ['patches/flick/0020-android-16kb-page-size.patch', ['max-page-size=16384']],
    ];
    for (const [file, needles] of expectations) {
        const source = fs.readFileSync(path.join(root, file), 'utf8');
        for (const needle of needles) {
            assert.ok(source.includes(needle), `${file} 必须包含 ${needle}`);
        }
    }

    const metadata = JSON.parse(
        fs.readFileSync(path.join(root, 'vendor/nodejs-mobile/android-source.json'), 'utf8'),
    );
    const nodeBuild = fs.readFileSync(path.join(root, 'scripts/build-libnode-android.sh'), 'utf8');
    assert.ok(nodeBuild.includes(metadata.source.commit));
    assert.ok(nodeBuild.includes(metadata.source.archiveSha256));
    assert.ok(nodeBuild.includes(metadata.build.ndkRevision));
    assert.ok(nodeBuild.includes(metadata.build.ldflags));
});
