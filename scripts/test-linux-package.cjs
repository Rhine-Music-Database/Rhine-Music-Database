'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const zlib = require('node:zlib');
const { spawnSync } = require('node:child_process');
const { test } = require('node:test');
const { linuxPackageVersion, packageLinuxBundle } = require('./package-linux.cjs');

const root = path.resolve(__dirname, '..');
const linuxOnly = { skip: process.platform !== 'linux' ? 'Linux packaging is Linux-only' : false };

function write(file, content = '', mode = 0o644) {
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, content);
    fs.chmodSync(file, mode);
}

function makeBundle(t, { withNode = false } = {}) {
    const base = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-linux-package-test-'));
    t.after(() => fs.rmSync(base, { recursive: true, force: true }));
    const bundle = path.join(base, 'x64', 'release', 'bundle');
    write(path.join(bundle, 'rhine_music_database'), '#!/bin/sh\nexit 0\n', 0o755);
    write(path.join(bundle, 'lib/libflutter_linux_gtk.so'), 'flutter');
    write(path.join(bundle, 'lib/librust_lib_flick_player.so'), 'flick');
    write(path.join(bundle, 'bin/RhineMusicDatabase'), 'qt', 0o755);
    write(path.join(bundle, 'bin/RhinePlaybackService'), 'service', 0o755);
    write(path.join(bundle, 'bin/rhine-fullmode'), '#!/bin/sh\nexit 0\n', 0o755);
    write(path.join(bundle, 'bin/qt.conf'), '[Paths]\nPrefix=..\n');
    write(path.join(bundle, 'plugins/platforms/libqxcb.so'), 'plugin');
    write(path.join(bundle, 'resources/slots.json'), '{}\n');
    write(path.join(bundle, 'resources/MusicBridge/worker.cjs'), '// fullmode worker\n');
    write(path.join(bundle, 'data/flutter_assets/AssetManifest.bin'), 'manifest');
    write(path.join(bundle, 'data/flutter_assets/中文 文件#1.txt'), 'unicode');
    write(path.join(bundle, 'data/music_bridge/MusicBridge/ios-runtime.cjs'), '// runtime\n');
    write(path.join(bundle, 'data/music_bridge/MusicBridge/worker.cjs'), '// worker\n');
    write(
        path.join(bundle, 'share/applications/rhine-music-database.desktop'),
        '[Desktop Entry]\nName=RHINE Music Database\nExec=rhine_music_database\n',
    );
    write(path.join(bundle, 'share/icons/hicolor/256x256/apps/rhine-music-database.png'), 'png');
    if (withNode) {
        write(path.join(bundle, 'data/music_bridge/MusicBridge/node'), '#!/bin/sh\nexit 0\n', 0o755);
    }
    return bundle;
}

function run(command, args, options = {}) {
    const result = spawnSync(command, args, { encoding: 'utf8', ...options });
    assert.equal(result.status, 0, `${command} ${args.join(' ')}\n${result.stderr || result.stdout}`);
    return result.stdout || '';
}

function readArMembers(file) {
    const buffer = fs.readFileSync(file);
    assert.equal(buffer.subarray(0, 8).toString('ascii'), '!<arch>\n');
    const members = [];
    let offset = 8;
    while (offset < buffer.length) {
        const header = buffer.subarray(offset, offset + 60).toString('ascii');
        const name = header.slice(0, 16).trim().replace(/\/$/, '');
        const size = Number(header.slice(48, 58).trim());
        const start = offset + 60;
        members.push({ name, data: buffer.subarray(start, start + size) });
        offset = start + size + (size % 2);
    }
    return members;
}

function extractTar(archive, destination, extraArgs = []) {
    fs.mkdirSync(destination, { recursive: true });
    run('tar', [...extraArgs, '-xf', archive, '-C', destination]);
}

test('linux package versions distinguish releases and development builds', () => {
    assert.deepEqual(linuxPackageVersion({ version: '1.2.3', release: true }), {
        upstream: '1.2.3',
        pkgrel: '1',
        pacman: '1.2.3-1',
        deb: '1.2.3-1',
    });
    assert.deepEqual(linuxPackageVersion({ version: '0.0.0', release: false, commitSha: 'abc123def456' }), {
        upstream: '0.0.0+gabc123def456',
        pkgrel: '1',
        pacman: '0.0.0+gabc123def456-1',
        deb: '0.0.0+gabc123def456-1',
    });
});

test('builds installable deb and pacman packages from one bundle', linuxOnly, (t) => {
    const bundle = makeBundle(t);
    const result = packageLinuxBundle({
        root,
        bundle,
        version: { version: '1.2.3', release: true, commitSha: 'abc123' },
        timestamp: 1700000000,
    });
    assert.equal(result.outputDir, path.join(path.dirname(bundle), 'packages'));
    const [pacman, deb] = result.files;
    assert.equal(path.basename(pacman.path), 'rhine-music-database-1.2.3-1-x86_64.pkg.tar.zst');
    assert.equal(path.basename(deb.path), 'rhine-music-database_1.2.3-1_amd64.deb');
    assert.ok(fs.statSync(pacman.path).size > 0);
    assert.ok(fs.statSync(deb.path).size > 0);

    // Debian archive: standard ar container + control/data gzip tarballs.
    const members = readArMembers(deb.path);
    assert.deepEqual(
        members.map((member) => member.name),
        ['debian-binary', 'control.tar.gz', 'data.tar.gz'],
    );
    assert.equal(members[0].data.toString('utf8'), '2.0\n');
    const extracted = path.join(path.dirname(bundle), 'extracted');
    const debControl = path.join(extracted, 'deb-control');
    const debData = path.join(extracted, 'deb-data');
    for (const member of members.slice(1)) {
        const archive = path.join(extracted, member.name);
        write(archive, member.data);
        extractTar(archive, member.name === 'control.tar.gz' ? debControl : debData);
    }
    const control = fs.readFileSync(path.join(debControl, 'control'), 'utf8');
    assert.match(control, /^Package: rhine-music-database$/m);
    assert.match(control, /^Version: 1\.2\.3-1$/m);
    assert.match(control, /^Architecture: amd64$/m);
    assert.match(control, /^Depends: .*\blibgtk-3-0 \| libgtk-3-0t64\b/m);
    assert.match(control, /^Depends: .*\bnodejs\b/m);
    const md5sums = fs.readFileSync(path.join(debControl, 'md5sums'), 'utf8');
    assert.match(md5sums, /\busr\/lib\/rhine-music-database\/rhine_music_database$/m);
    assert.doesNotMatch(md5sums, /^\.\//m);

    const debExe = path.join(debData, 'usr/lib/rhine-music-database/rhine_music_database');
    assert.equal(fs.statSync(debExe).mode & 0o777, 0o755);
    const debLink = path.join(debData, 'usr/bin/rhine_music_database');
    assert.equal(fs.lstatSync(debLink).isSymbolicLink(), true);
    assert.equal(fs.readlinkSync(debLink), '../lib/rhine-music-database/rhine_music_database');
    assert.ok(fs.existsSync(path.join(debData, 'usr/share/applications/rhine-music-database.desktop')));
    assert.ok(
        fs.existsSync(path.join(debData, 'usr/share/icons/hicolor/256x256/apps/rhine-music-database.png')),
    );
    assert.ok(fs.existsSync(path.join(debData, 'usr/share/doc/rhine-music-database/copyright')));
    assert.ok(
        fs.existsSync(path.join(debData, 'usr/share/doc/rhine-music-database/licenses/Qt/LGPL-3.0-only.txt')),
    );
    assert.equal(fs.existsSync(path.join(debData, 'usr/lib/rhine-music-database/share')), false);

    // pacman archive: .PKGINFO + optional .MTREE + payload, zstd-compressed.
    const pacmanRoot = path.join(extracted, 'pacman');
    extractTar(pacman.path, pacmanRoot, ['--zstd']);
    const pkginfo = fs.readFileSync(path.join(pacmanRoot, '.PKGINFO'), 'utf8');
    assert.match(pkginfo, /^pkgname = rhine-music-database$/m);
    assert.match(pkginfo, /^pkgver = 1\.2\.3-1$/m);
    assert.match(pkginfo, /^arch = x86_64$/m);
    assert.match(pkginfo, /^depend = gtk3$/m);
    assert.match(pkginfo, /^depend = nodejs$/m);
    assert.doesNotMatch(pkginfo, /^depend = libgtk/m);

    const mtree = zlib.gunzipSync(fs.readFileSync(path.join(pacmanRoot, '.MTREE'))).toString('utf8');
    assert.match(mtree, /^#mtree$/m);
    assert.match(mtree, /^\.\/\.PKGINFO .* uid=0 gid=0 /m);
    assert.match(
        mtree,
        /^\.\/usr\/bin\/rhine_music_database .*type=link .*link=\.\.\/lib\/rhine-music-database\/rhine_music_database$/m,
    );
    assert.match(
        mtree,
        /^\.\/usr\/lib\/rhine-music-database\/data\/flutter_assets\/\\344\\270\\255\\346\\226\\207\\040\\346\\226\\207\\344\\273\\266\\0431\.txt /m,
    );
    assert.match(mtree, /\\040.*\\043/m);
    assert.doesNotMatch(mtree, /^\.\/\.MTREE /m);

    const pacmanExe = path.join(pacmanRoot, 'usr/lib/rhine-music-database/rhine_music_database');
    assert.equal(fs.statSync(pacmanExe).mode & 0o777, 0o755);
    const pacmanLink = path.join(pacmanRoot, 'usr/bin/rhine_music_database');
    assert.equal(fs.lstatSync(pacmanLink).isSymbolicLink(), true);
    assert.ok(fs.existsSync(path.join(pacmanRoot, 'usr/share/licenses/rhine-music-database/LICENSE')));
    assert.ok(fs.existsSync(path.join(pacmanRoot, 'usr/share/licenses/rhine-music-database/NOTICE')));
    assert.equal(fs.existsSync(path.join(pacmanRoot, 'usr/share/doc')), false);
});

test('omits nodejs dependency when a standalone Node is bundled', linuxOnly, (t) => {
    const bundle = makeBundle(t, { withNode: true });
    const result = packageLinuxBundle({
        root,
        bundle,
        version: { version: '2.0.0', release: true, commitSha: 'abc123' },
        timestamp: 1700000000,
    });
    const pacman = result.files.find((file) => file.format === 'pacman');
    const deb = result.files.find((file) => file.format === 'deb');
    const pacmanRoot = path.join(path.dirname(bundle), 'pacman-node');
    extractTar(pacman.path, pacmanRoot, ['--zstd']);
    assert.doesNotMatch(fs.readFileSync(path.join(pacmanRoot, '.PKGINFO'), 'utf8'), /^depend = nodejs$/m);
    const members = readArMembers(deb.path);
    const debControl = path.join(path.dirname(bundle), 'control-node.tar.gz');
    write(debControl, members.find((member) => member.name === 'control.tar.gz').data);
    const controlRoot = path.join(path.dirname(bundle), 'control-node');
    extractTar(debControl, controlRoot, ['-z']);
    assert.doesNotMatch(fs.readFileSync(path.join(controlRoot, 'control'), 'utf8'), /\bnodejs\b/);
});

test('rejects incomplete bundles before creating package files', linuxOnly, (t) => {
    const bundle = makeBundle(t);
    fs.rmSync(path.join(bundle, 'bin/rhine-fullmode'));
    assert.throws(
        () =>
            packageLinuxBundle({
                root,
                bundle,
                version: { version: '1.0.0', release: true, commitSha: 'abc123' },
                timestamp: 1700000000,
            }),
        /bin\/rhine-fullmode/,
    );
    assert.equal(fs.existsSync(path.join(path.dirname(bundle), 'packages')), false);
});
