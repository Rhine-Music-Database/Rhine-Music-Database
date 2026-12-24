'use strict';

// 将完整的 Flutter Linux bundle 组装成可直接安装的 Debian 与 pacman 包。
//
// 打包不依赖 dpkg-deb、makepkg 或 fakeroot；只使用 Linux 基础工具
// GNU tar、ar 与 zstd，便于在 Arch 本地和 Ubuntu CI 共用同一实现。
const crypto = require('node:crypto');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const zlib = require('node:zlib');
const { spawnSync } = require('node:child_process');
const { buildVersion } = require('./release-version.cjs');

const PACKAGE_NAME = 'rhine-music-database';
const EXECUTABLE_NAME = 'rhine_music_database';
const DISPLAY_NAME = 'RHINE Music Database';
const SUMMARY = 'Music library and player with Flutter Lite and Qt Full modes';
const HOMEPAGE = 'https://github.com/Rhine-Music-Database/Rhine-Music-Database';
const MAINTAINER = 'Rhine Music Database <Rhine-Music-Database@users.noreply.github.com>';
const LICENSE_ID = 'LicenseRef-MITNC-1.0';
const PACKAGE_RELEASE = '1';
const ZSTD_LEVEL = '10';

const architectures = {
    x64: { bundle: 'x64', deb: 'amd64', pacman: 'x86_64' },
    arm64: { bundle: 'arm64', deb: 'arm64', pacman: 'aarch64' },
};

function sortNames(names) {
    return [...names].sort((left, right) => Buffer.compare(Buffer.from(left), Buffer.from(right)));
}

function executable(name) {
    const result = spawnSync('which', [name], { encoding: 'utf8' });
    return result.status === 0 ? (result.stdout || '').trim() : '';
}

function run(command, args, options = {}) {
    const capturesOutput = options.encoding !== undefined || options.input !== undefined;
    const result = spawnSync(command, args, {
        cwd: options.cwd,
        input: options.input,
        encoding: options.encoding,
        env: options.env || process.env,
        maxBuffer: options.maxBuffer || 64 * 1024 * 1024,
        stdio: capturesOutput ? ['pipe', 'pipe', 'pipe'] : options.stdio || 'inherit',
    });
    if (result.error) {
        throw new Error(`无法执行 ${command}：${result.error.message}`);
    }
    if (result.status !== 0) {
        const detail = (result.stderr || result.stdout || '').toString().trim();
        throw new Error(`${command} 退出码 ${result.status}${detail ? `：\n${detail}` : ''}`);
    }
    return result.stdout;
}

function resolveArchitecture(value = process.arch) {
    const normalized = String(value).toLowerCase();
    if (['x64', 'x86_64', 'amd64'].includes(normalized)) {
        return architectures.x64;
    }
    if (['arm64', 'aarch64'].includes(normalized)) {
        return architectures.arm64;
    }
    throw new Error(`不支持的 Linux 架构：${value}（当前只支持 x64 / arm64）`);
}

function inferBundleArchitecture(bundle) {
    const segments = path.resolve(bundle).split(path.sep);
    for (const segment of [...segments].reverse()) {
        if (segment === 'x64' || segment === 'arm64') {
            return segment;
        }
    }
    return process.arch;
}

function inferBundleMode(bundle) {
    return path.basename(path.dirname(path.resolve(bundle))) === 'debug' ? 'debug' : 'release';
}

function normalizeVersionInfo(value) {
    if (!value) {
        return buildVersion();
    }
    if (typeof value === 'string') {
        const match = /^v?((?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*))$/.exec(value);
        if (!match) {
            throw new Error(`Linux 包版本必须是 MAJOR.MINOR.PATCH：${value}`);
        }
        return { version: match[1], release: true, commitSha: 'unknown' };
    }
    return value;
}

/**
 * 发布版使用 RHINE_VERSION；开发版附带提交号，确保同版本号的本地包可区分。
 * Arch 的 pkgver 不允许连字符，Debian 的 upstream version 则允许 '+'。
 */
function linuxPackageVersion(value) {
    const info = normalizeVersionInfo(value);
    let upstream = info.version || '0.0.0';
    if (!info.release && info.commitSha && info.commitSha !== 'unknown') {
        upstream = `0.0.0+g${info.commitSha}`;
    }
    if (!/^[0-9A-Za-z][0-9A-Za-z._+]*$/.test(upstream)) {
        throw new Error(`无法转换为 pacman/Debian 版本号：${upstream}`);
    }
    return {
        upstream,
        pkgrel: PACKAGE_RELEASE,
        pacman: `${upstream}-${PACKAGE_RELEASE}`,
        deb: `${upstream}-${PACKAGE_RELEASE}`,
    };
}

function resolveTimestamp(value) {
    const raw = value === undefined ? process.env.SOURCE_DATE_EPOCH : value;
    if (raw !== undefined && raw !== '') {
        const text = String(raw).trim();
        if (!/^\d+$/.test(text)) {
            throw new Error('SOURCE_DATE_EPOCH 必须是非负整数秒');
        }
        return Number(text);
    }
    return Math.floor(Date.now() / 1000);
}

function copyFile(source, destination, mode = 0o644) {
    fs.mkdirSync(path.dirname(destination), { recursive: true });
    fs.copyFileSync(source, destination);
    fs.chmodSync(destination, mode);
}

/**
 * 复制 bundle 时把权限收敛为 0644/0755，避免把开发机上的 group-write、
 * setuid 等权限带进安装包；符号链接保持原目标。
 */
function copyTree(source, destination) {
    const stat = fs.lstatSync(source);
    if (stat.isSymbolicLink()) {
        fs.mkdirSync(path.dirname(destination), { recursive: true });
        fs.symlinkSync(fs.readlinkSync(source), destination);
        return;
    }
    if (stat.isDirectory()) {
        fs.mkdirSync(destination, { recursive: true });
        for (const name of sortNames(fs.readdirSync(source))) {
            copyTree(path.join(source, name), path.join(destination, name));
        }
        fs.chmodSync(destination, 0o755);
        return;
    }
    if (stat.isFile()) {
        fs.mkdirSync(path.dirname(destination), { recursive: true });
        fs.copyFileSync(source, destination);
        fs.chmodSync(destination, stat.mode & 0o111 ? 0o755 : 0o644);
        return;
    }
    throw new Error(`不支持的文件类型：${source}`);
}

function walkTree(root) {
    const entries = [];
    function visit(absolute, relative) {
        const stat = fs.lstatSync(absolute);
        entries.push({ absolute, relative, stat });
        if (!stat.isDirectory()) {
            return;
        }
        for (const name of sortNames(fs.readdirSync(absolute))) {
            visit(path.join(absolute, name), relative ? `${relative}/${name}` : name);
        }
    }
    for (const name of sortNames(fs.readdirSync(root))) {
        visit(path.join(root, name), name);
    }
    return entries;
}

function totalRegularBytes(entries) {
    return entries.reduce((total, entry) => total + (entry.stat.isFile() ? entry.stat.size : 0), 0);
}

function setTreeTimestamp(entries, timestamp) {
    for (const entry of [...entries].reverse()) {
        if (entry.stat.isSymbolicLink()) {
            fs.lutimesSync(entry.absolute, timestamp, timestamp);
        } else {
            fs.utimesSync(entry.absolute, timestamp, timestamp);
        }
    }
}

function digestFile(file, algorithm) {
    const hash = crypto.createHash(algorithm);
    hash.update(fs.readFileSync(file));
    return hash.digest('hex');
}

function requireBundleFile(bundle, relative, executableFile = false) {
    const full = path.join(bundle, relative);
    if (!fs.existsSync(full)) {
        throw new Error(`Linux bundle 不完整，缺少 ${relative}：${full}`);
    }
    if (executableFile) {
        const mode = fs.statSync(full).mode;
        if ((mode & 0o111) === 0) {
            throw new Error(`Linux bundle 中的 ${relative} 不是可执行文件`);
        }
    }
}

function validateBundle(bundle) {
    if (!fs.existsSync(bundle) || !fs.statSync(bundle).isDirectory()) {
        throw new Error(`Linux bundle 不存在：${bundle}`);
    }
    requireBundleFile(bundle, EXECUTABLE_NAME, true);
    requireBundleFile(bundle, 'lib/libflutter_linux_gtk.so');
    requireBundleFile(bundle, 'lib/librust_lib_flick_player.so');
    requireBundleFile(bundle, 'bin/RhineMusicDatabase', true);
    requireBundleFile(bundle, 'bin/rhine-fullmode', true);
    requireBundleFile(bundle, 'bin/RhinePlaybackService', true);
    requireBundleFile(bundle, 'bin/qt.conf');
    requireBundleFile(bundle, 'plugins/platforms/libqxcb.so');
    requireBundleFile(bundle, 'resources/slots.json');
    requireBundleFile(bundle, 'resources/MusicBridge/worker.cjs');
    requireBundleFile(bundle, 'data/music_bridge/MusicBridge/ios-runtime.cjs');
    requireBundleFile(bundle, 'data/music_bridge/MusicBridge/worker.cjs');
    requireBundleFile(bundle, `share/applications/${PACKAGE_NAME}.desktop`);
    requireBundleFile(bundle, `share/icons/hicolor/256x256/apps/${PACKAGE_NAME}.png`);
}

function bundledNodePresent(bundle) {
    return fs.existsSync(path.join(bundle, 'data/music_bridge/MusicBridge/node'));
}

function runtimeDependencies({ withBundledNode = false } = {}) {
    const pacman = [
        'alsa-lib',
        'curl',
        'dbus',
        'fontconfig',
        'freetype2',
        'gst-libav',
        'gst-plugins-base',
        'gst-plugins-good',
        'gstreamer',
        'gtk3',
        'harfbuzz',
        'libdrm',
        'libglvnd',
        'libpulse',
        'libusb',
        'libva',
        'libxkbcommon',
        'libxkbcommon-x11',
        'mesa',
        'vulkan-icd-loader',
        'wayland',
        'xcb-util-cursor',
        'xdg-utils',
    ];
    const deb = [
        'gstreamer1.0-libav',
        'gstreamer1.0-plugins-base',
        'gstreamer1.0-plugins-good',
        'libasound2 | libasound2t64',
        'libc6',
        'libcurl4 | libcurl4t64',
        'libdbus-1-3',
        'libdrm2',
        'libegl1',
        'libfontconfig1',
        'libfreetype6',
        'libgcc-s1',
        'libgbm1',
        'libgl1',
        'libgstreamer1.0-0',
        'libgtk-3-0 | libgtk-3-0t64',
        'libharfbuzz0b',
        'libpulse0 | libpulse0t64',
        'libstdc++6',
        'libusb-1.0-0 | libusb-1.0-0t64',
        'libva2',
        'libvulkan1',
        'libwayland-client0',
        'libwayland-cursor0',
        'libwayland-egl1',
        'libx11-6',
        'libx11-xcb1',
        'libxcb-cursor0',
        'libxkbcommon-x11-0',
        'libxkbcommon0',
        'xdg-utils',
    ];
    if (!withBundledNode) {
        pacman.push('nodejs');
        deb.push('nodejs');
    }
    return { pacman: pacman.sort(), deb: deb.sort() };
}

function preparePackageRoot({ root, bundle, workDir }) {
    validateBundle(bundle);
    const packageRoot = path.join(workDir, 'root');
    const appDir = path.join(packageRoot, 'usr/lib', PACKAGE_NAME);
    copyTree(bundle, appDir);
    // 桌面入口和图标统一安装到 /usr/share；bundle 内副本不留在 /usr/lib 下。
    fs.rmSync(path.join(appDir, 'share'), { recursive: true, force: true });

    copyFile(
        path.join(bundle, `share/applications/${PACKAGE_NAME}.desktop`),
        path.join(packageRoot, `usr/share/applications/${PACKAGE_NAME}.desktop`),
        0o644,
    );
    copyFile(
        path.join(bundle, `share/icons/hicolor/256x256/apps/${PACKAGE_NAME}.png`),
        path.join(packageRoot, `usr/share/icons/hicolor/256x256/apps/${PACKAGE_NAME}.png`),
        0o644,
    );
    fs.mkdirSync(path.join(packageRoot, 'usr/bin'), { recursive: true });
    fs.symlinkSync(
        `../lib/${PACKAGE_NAME}/${EXECUTABLE_NAME}`,
        path.join(packageRoot, 'usr/bin', EXECUTABLE_NAME),
    );
    return packageRoot;
}

function debCopyright(root) {
    const license = fs.readFileSync(path.join(root, 'LICENSE'), 'utf8').replace(/\r\n/g, '\n').trimEnd();
    const body = license
        .split('\n')
        .map((line) => (line.length ? ` ${line}` : ' .'))
        .join('\n');
    return [
        'Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/',
        `Upstream-Name: ${DISPLAY_NAME}`,
        `Source: ${HOMEPAGE}`,
        'Comment: Third-party notices are in NOTICE, licenses/, and bundled resource directories.',
        '',
        'Files: *',
        'Copyright: 2026 Rhine-Music-Database-Flutter Contributors',
        `License: ${LICENSE_ID}`,
        body,
        '',
    ].join('\n');
}

function stageLegalFiles(packageRoot, format, root) {
    const base =
        format === 'deb'
            ? path.join(packageRoot, 'usr/share/doc', PACKAGE_NAME)
            : path.join(packageRoot, 'usr/share/licenses', PACKAGE_NAME);
    fs.mkdirSync(base, { recursive: true });
    copyFile(path.join(root, 'LICENSE'), path.join(base, 'LICENSE'), 0o644);
    copyFile(path.join(root, 'NOTICE'), path.join(base, 'NOTICE'), 0o644);
    const licenses = path.join(root, 'licenses');
    if (fs.existsSync(licenses)) {
        copyTree(licenses, path.join(base, 'licenses'));
    }
    if (format === 'deb') {
        fs.writeFileSync(path.join(base, 'copyright'), debCopyright(root), { mode: 0o644 });
        fs.chmodSync(path.join(base, 'copyright'), 0o644);
    }
}

function renderPkginfo({ versions, arch, timestamp, installedBytes, dependencies }) {
    return [
        '# Generated by Rhine Music Database Linux packager',
        `pkgname = ${PACKAGE_NAME}`,
        `pkgbase = ${PACKAGE_NAME}`,
        `pkgver = ${versions.pacman}`,
        `pkgdesc = ${SUMMARY}`,
        `url = ${HOMEPAGE}`,
        `builddate = ${timestamp}`,
        `packager = ${MAINTAINER}`,
        `size = ${installedBytes}`,
        `arch = ${arch.pacman}`,
        `license = ${LICENSE_ID}`,
        ...dependencies.pacman.map((name) => `depend = ${name}`),
        '',
    ].join('\n');
}

function mtreeEscape(value) {
    let escaped = '';
    for (const byte of Buffer.from(value, 'utf8')) {
        const safe =
            (byte >= 0x30 && byte <= 0x39) ||
            (byte >= 0x41 && byte <= 0x5a) ||
            (byte >= 0x61 && byte <= 0x7a) ||
            '/._@+,:-'.includes(String.fromCharCode(byte));
        escaped += safe ? String.fromCharCode(byte) : `\\${byte.toString(8).padStart(3, '0')}`;
    }
    return escaped;
}

function renderMtree(entries, timestamp) {
    const lines = ['#mtree'];
    for (const entry of entries) {
        const { stat, relative } = entry;
        let type = 'file';
        if (stat.isSymbolicLink()) {
            type = 'link';
        } else if (stat.isDirectory()) {
            type = 'dir';
        }
        const fields = [
            `time=${timestamp}.0`,
            `mode=${(stat.mode & 0o7777).toString(8)}`,
            `type=${type}`,
            'uid=0',
            'gid=0',
        ];
        if (type === 'file') {
            fields.push(`size=${stat.size}`, `sha256digest=${digestFile(entry.absolute, 'sha256')}`);
        } else if (type === 'link') {
            fields.push(`link=${mtreeEscape(fs.readlinkSync(entry.absolute))}`);
        }
        lines.push(`./${mtreeEscape(relative)} ${fields.join(' ')}`);
    }
    return `${lines.join('\n')}\n`;
}

function tarBaseArgs(root, timestamp) {
    return [
        '-C',
        root,
        '--format=gnu',
        '--sort=name',
        '--owner=0',
        '--group=0',
        '--numeric-owner',
        `--mtime=@${timestamp}`,
    ];
}

function writePacmanPackage({ root, packageRoot, output, versions, arch, timestamp, dependencies }) {
    stageLegalFiles(packageRoot, 'pacman', root);
    const payloadEntries = walkTree(packageRoot);
    const installedBytes = totalRegularBytes(payloadEntries);
    const pkginfoPath = path.join(packageRoot, '.PKGINFO');
    fs.writeFileSync(
        pkginfoPath,
        renderPkginfo({ versions, arch, timestamp, installedBytes, dependencies }),
        { mode: 0o644 },
    );
    fs.chmodSync(pkginfoPath, 0o644);

    const entries = walkTree(packageRoot);
    setTreeTimestamp(entries, timestamp);
    const mtreePath = path.join(packageRoot, '.MTREE');
    const mtree = renderMtree(entries, timestamp);
    fs.writeFileSync(mtreePath, zlib.gzipSync(Buffer.from(mtree, 'utf8'), { level: 9 }), {
        mode: 0o644,
    });
    fs.chmodSync(mtreePath, 0o644);
    fs.utimesSync(mtreePath, timestamp, timestamp);

    run('tar', [
        ...tarBaseArgs(packageRoot, timestamp),
        '-I',
        `zstd -q -T0 -${ZSTD_LEVEL}`,
        '-cf',
        output,
        '.PKGINFO',
        '.MTREE',
        'usr',
    ]);
}

function renderDebControl({ versions, arch, timestamp, installedBytes, dependencies }) {
    return [
        `Package: ${PACKAGE_NAME}`,
        `Version: ${versions.deb}`,
        `Architecture: ${arch.deb}`,
        `Maintainer: ${MAINTAINER}`,
        `Installed-Size: ${Math.ceil(installedBytes / 1024)}`,
        `Depends: ${dependencies.deb.join(', ')}`,
        'Section: sound',
        'Priority: optional',
        `Homepage: ${HOMEPAGE}`,
        `Description: ${DISPLAY_NAME}`,
        ` ${SUMMARY}.`,
        '',
    ].join('\n');
}

function writeDebPackage({ root, packageRoot, output, workDir, versions, arch, timestamp, dependencies }) {
    stageLegalFiles(packageRoot, 'deb', root);
    const entries = walkTree(packageRoot);
    const installedBytes = totalRegularBytes(entries);
    const md5sums = entries
        .filter((entry) => entry.stat.isFile())
        .map((entry) => `${digestFile(entry.absolute, 'md5')}  ${entry.relative}`)
        .join('\n');

    const controlRoot = path.join(workDir, 'control');
    fs.mkdirSync(controlRoot, { recursive: true });
    fs.writeFileSync(
        path.join(controlRoot, 'control'),
        renderDebControl({ versions, arch, timestamp, installedBytes, dependencies }),
        { mode: 0o644 },
    );
    fs.writeFileSync(path.join(controlRoot, 'md5sums'), `${md5sums}\n`, { mode: 0o644 });
    fs.chmodSync(path.join(controlRoot, 'control'), 0o644);
    fs.chmodSync(path.join(controlRoot, 'md5sums'), 0o644);
    setTreeTimestamp(walkTree(controlRoot), timestamp);

    const debStage = path.join(workDir, 'deb');
    fs.mkdirSync(debStage, { recursive: true });
    const controlTar = path.join(debStage, 'control.tar.gz');
    const dataTar = path.join(debStage, 'data.tar.gz');
    run('tar', [...tarBaseArgs(controlRoot, timestamp), '-czf', controlTar, '.']);
    setTreeTimestamp(entries, timestamp);
    run('tar', [...tarBaseArgs(packageRoot, timestamp), '-czf', dataTar, '.']);
    fs.writeFileSync(path.join(debStage, 'debian-binary'), '2.0\n', { mode: 0o644 });
    fs.chmodSync(path.join(debStage, 'debian-binary'), 0o644);
    run('ar', ['rcD', output, 'debian-binary', 'control.tar.gz', 'data.tar.gz'], { cwd: debStage });
}

function isOwnPackageFile(name) {
    return (
        (name.startsWith(`${PACKAGE_NAME}_`) && name.endsWith('.deb')) ||
        (name.startsWith(`${PACKAGE_NAME}-`) && name.endsWith('.pkg.tar.zst'))
    );
}

function ensurePackagingTools() {
    const hints = {
        ar: 'binutils',
        tar: 'tar',
        zstd: 'zstd（Debian/Ubuntu 安装 zstd）',
    };
    for (const name of ['tar', 'ar', 'zstd']) {
        if (!executable(name)) {
            throw new Error(`缺少 Linux 打包工具 ${name}；请安装 ${hints[name]} 后重试。`);
        }
    }
}

function packageLinuxBundle(options = {}) {
    const root = path.resolve(options.root || path.join(__dirname, '..'));
    const bundle = path.resolve(
        options.bundle ||
            path.join(
                root,
                'build/linux',
                process.arch === 'arm64' ? 'arm64' : 'x64',
                options.mode || 'release',
                'bundle',
            ),
    );
    const mode = options.mode || inferBundleMode(bundle);
    const arch = resolveArchitecture(options.arch || inferBundleArchitecture(bundle));
    const versions = linuxPackageVersion(options.version);
    const timestamp = resolveTimestamp(options.timestamp);
    const outputDir = path.resolve(options.outputDir || path.join(path.dirname(bundle), 'packages'));
    const debName = `${PACKAGE_NAME}_${versions.deb}_${arch.deb}.deb`;
    const pacmanName = `${PACKAGE_NAME}-${versions.pacman}-${arch.pacman}.pkg.tar.zst`;

    ensurePackagingTools();
    validateBundle(bundle);

    const workDir = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-linux-package-'));
    const pacmanTmp = path.join(outputDir, `.${pacmanName}.partial`);
    const debTmp = path.join(outputDir, `.${debName}.partial`);
    try {
        const packageRoot = preparePackageRoot({ root, bundle, workDir });
        const dependencies = runtimeDependencies({ withBundledNode: bundledNodePresent(bundle) });
        fs.mkdirSync(outputDir, { recursive: true });
        fs.rmSync(pacmanTmp, { force: true });
        fs.rmSync(debTmp, { force: true });

        writePacmanPackage({
            root,
            packageRoot,
            output: pacmanTmp,
            versions,
            arch,
            timestamp,
            dependencies,
        });
        fs.rmSync(path.join(packageRoot, '.PKGINFO'), { force: true });
        fs.rmSync(path.join(packageRoot, '.MTREE'), { force: true });
        fs.rmSync(path.join(packageRoot, 'usr/share/licenses'), { recursive: true, force: true });
        writeDebPackage({
            root,
            packageRoot,
            output: debTmp,
            workDir,
            versions,
            arch,
            timestamp,
            dependencies,
        });

        for (const name of fs.readdirSync(outputDir)) {
            if (isOwnPackageFile(name)) {
                fs.rmSync(path.join(outputDir, name), { force: true });
            }
        }
        const pacmanPath = path.join(outputDir, pacmanName);
        const debPath = path.join(outputDir, debName);
        fs.renameSync(pacmanTmp, pacmanPath);
        fs.renameSync(debTmp, debPath);
        return {
            mode,
            arch,
            version: versions,
            timestamp,
            outputDir,
            files: [
                { format: 'pacman', path: pacmanPath, size: fs.statSync(pacmanPath).size },
                { format: 'deb', path: debPath, size: fs.statSync(debPath).size },
            ],
        };
    } finally {
        fs.rmSync(workDir, { recursive: true, force: true });
        fs.rmSync(pacmanTmp, { force: true });
        fs.rmSync(debTmp, { force: true });
    }
}

function parseCli(argv = process.argv.slice(2)) {
    const root = path.resolve(__dirname, '..');
    let bundle = '';
    let outputDir = '';
    let mode = '';
    for (let index = 0; index < argv.length; index += 1) {
        const arg = argv[index];
        if (arg === '--debug' || arg === '--release') {
            mode = arg.slice(2);
        } else if (arg === '--bundle' || arg === '--output') {
            const value = argv[index + 1];
            if (!value) {
                throw new Error(`${arg} 需要一个路径`);
            }
            index += 1;
            if (arg === '--bundle') {
                bundle = value;
            } else {
                outputDir = value;
            }
        } else if (arg.startsWith('-')) {
            throw new Error(`未知参数：${arg}`);
        } else if (!bundle) {
            bundle = arg;
        } else {
            throw new Error(`多余的参数：${arg}`);
        }
    }
    if (!bundle) {
        const arch = process.arch === 'arm64' ? 'arm64' : 'x64';
        bundle = path.join(root, 'build/linux', arch, mode || 'release', 'bundle');
    }
    return { root, bundle, outputDir: outputDir || undefined, mode: mode || undefined };
}

if (require.main === module) {
    try {
        const result = packageLinuxBundle(parseCli());
        console.log(
            `Linux packages (${result.mode}): ${result.version.upstream}-${result.version.pkgrel} (${result.arch.deb})`,
        );
        for (const artifact of result.files) {
            console.log(`  ${artifact.format}: ${artifact.path} (${artifact.size} bytes)`);
        }
    } catch (error) {
        console.error(error.message || error);
        process.exitCode = 1;
    }
}

module.exports = {
    PACKAGE_NAME,
    linuxPackageVersion,
    packageLinuxBundle,
    runtimeDependencies,
};
