const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const test = require('node:test');

const { jdkHome } = require('./android-toolchain.cjs');

function createJdk(root, name, major) {
    const home = path.join(root, name);
    const binary = path.join(home, 'bin', 'java');
    fs.mkdirSync(path.dirname(binary), { recursive: true });
    fs.writeFileSync(binary, `#!/bin/sh\nprintf 'openjdk version "${major}" 2026-01-01\\n' >&2\n`, 'utf8');
    fs.chmodSync(binary, 0o755);
    return home;
}

test(
    'system JDK candidates are filtered by the caller version range',
    { skip: process.platform === 'win32' },
    () => {
        const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-android-toolchain-'));
        const work = path.join(root, 'work');
        const previousJavaHome = process.env.JAVA_HOME;
        delete process.env.JAVA_HOME;
        try {
            const jdk27 = createJdk(root, 'jdk-27', 27);
            const jdk21 = createJdk(root, 'jdk-21', 21);
            const systemHomes = [jdk27, jdk21];

            assert.equal(jdkHome(work, { maxMajor: 21, systemHomes }), jdk21);
            assert.equal(jdkHome(work, { maxMajor: 25, systemHomes }), jdk21);
            assert.equal(jdkHome(work, { maxMajor: 21, systemHomes: [jdk27] }), path.join(work, 'jdk'));
        } finally {
            if (previousJavaHome === undefined) {
                delete process.env.JAVA_HOME;
            } else {
                process.env.JAVA_HOME = previousJavaHome;
            }
            fs.rmSync(root, { recursive: true, force: true });
        }
    },
);

test('managed JDK keeps priority over a newer system JDK', { skip: process.platform === 'win32' }, () => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-android-toolchain-'));
    const work = path.join(root, 'work');
    const previousJavaHome = process.env.JAVA_HOME;
    delete process.env.JAVA_HOME;
    try {
        const managed = createJdk(path.join(work, 'jdk'), 'jdk-18', 18);
        const system = createJdk(root, 'jdk-21', 21);
        assert.equal(jdkHome(work, { maxMajor: 21, systemHomes: [system] }), managed);
    } finally {
        if (previousJavaHome === undefined) {
            delete process.env.JAVA_HOME;
        } else {
            process.env.JAVA_HOME = previousJavaHome;
        }
        fs.rmSync(root, { recursive: true, force: true });
    }
});
