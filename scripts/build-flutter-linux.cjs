'use strict';

// Flutter Linux 桌面构建入口。资源暂存由 linux/CMakeLists.txt 在 Flutter
// 构建期间完成，这里统一选择 Flutter SDK、转发模式和校验最终 bundle。
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawnSync } = require('node:child_process');
const { applyFlickPatches, restoreFlickPatches } = require('./flick-patches.cjs');
const { buildQtDesktop, stageQtDesktop } = require('./linux-qt-runtime.cjs');

const root = path.resolve(__dirname, '..');
process.chdir(root);

const debug = process.argv.includes('--debug');
const noPub = process.argv.includes('--no-pub') || process.env.RHINE_FLUTTER_NO_PUB === '1';
const verbose =
    process.argv.includes('--verbose') ||
    process.env.RHINE_FLUTTER_VERBOSE === '1' ||
    !process.argv.includes('--silent');
const skipQt = process.argv.includes('--skip-qt');
const mode = debug ? 'debug' : 'release';

function executable(name) {
    const finder = process.platform === 'win32' ? 'where' : 'which';
    const result = spawnSync(finder, [name], { encoding: 'utf8' });
    return result.status === 0 ? (result.stdout || '').split(/\r?\n/).find(Boolean)?.trim() || '' : '';
}

function resolveFlutter() {
    if (process.env.FLUTTER_ROOT) {
        const rooted = path.join(process.env.FLUTTER_ROOT, 'bin/flutter');
        if (fs.existsSync(rooted)) {
            return rooted;
        }
    }
    const onPath = executable('flutter');
    if (onPath) {
        return onPath;
    }
    for (const candidate of [
        path.join(os.homedir(), 'flutter/bin/flutter'),
        '/opt/flutter/bin/flutter',
        '/usr/local/flutter/bin/flutter',
    ]) {
        if (fs.existsSync(candidate)) {
            return candidate;
        }
    }
    throw new Error('找不到 flutter；请把 Flutter SDK 的 bin 加入 PATH，或设置 FLUTTER_ROOT。');
}

function run(command, args) {
    const result = spawnSync(command, args, { stdio: 'inherit' });
    if (result.error) {
        throw result.error;
    }
    if (result.status !== 0) {
        throw new Error(`${command} exited with ${result.status}`);
    }
}

function findBundle() {
    const linuxBuild = path.resolve('build/linux');
    const preferred = path.join(linuxBuild, process.arch === 'arm64' ? 'arm64' : 'x64', mode, 'bundle');
    if (fs.existsSync(path.join(preferred, 'rhine_music_database'))) {
        return preferred;
    }
    if (!fs.existsSync(linuxBuild)) {
        return '';
    }
    for (const arch of fs.readdirSync(linuxBuild)) {
        const candidate = path.join(linuxBuild, arch, mode, 'bundle');
        if (fs.existsSync(path.join(candidate, 'rhine_music_database'))) {
            return candidate;
        }
    }
    return '';
}

function requireFile(file, label) {
    if (!fs.existsSync(file)) {
        throw new Error(`Linux bundle 不完整：缺少${label}\n  ${file}`);
    }
}

// cargokit 在 Flutter 构建期间编译 rust_builder，补丁只存在于构建期；
// 结束（成功或失败）都要还原，避免 Flick 子模块保持 dirty。
try {
    applyFlickPatches(root);

    run(resolveFlutter(), [
        'build',
        'linux',
        debug ? '--debug' : '--release',
        ...(noPub ? ['--no-pub'] : []),
        ...(verbose ? ['--verbose'] : []),
    ]);

    const bundle = findBundle();
    if (!bundle) {
        throw new Error(`Flutter 构建结束但没有找到 Linux ${mode} bundle。`);
    }
    requireFile(path.join(bundle, 'rhine_music_database'), '应用可执行文件');
    requireFile(path.join(bundle, 'lib/libflutter_linux_gtk.so'), 'Flutter Linux 引擎');
    requireFile(path.join(bundle, 'lib/librust_lib_flick_player.so'), 'Flick Rust 音频库');
    requireFile(
        path.join(bundle, 'data/music_bridge/MusicBridge/ios-runtime.cjs'),
        'MusicBridge ios-runtime.cjs',
    );
    requireFile(path.join(bundle, 'data/music_bridge/MusicBridge/worker.cjs'), 'MusicBridge worker.cjs');
    if (process.env.RHINE_NODE_BINARY) {
        requireFile(path.join(bundle, 'data/music_bridge/MusicBridge/node'), '随包的独立 Node 可执行文件');
    }
    if (!skipQt) {
        const qt = buildQtDesktop({
            root,
            mode,
            qtRoot: process.env.RHINE_QT_ROOT || process.env.QT_ROOT || '',
        });
        stageQtDesktop({ root, bundle, ...qt });
        requireFile(path.join(bundle, 'bin/RhineMusicDatabase'), 'Qt FullMode 可执行文件');
        requireFile(path.join(bundle, 'bin/rhine-fullmode'), 'Qt FullMode 启动入口');
        requireFile(path.join(bundle, 'bin/RhinePlaybackService'), 'Qt 播放服务可执行文件');
        requireFile(path.join(bundle, 'resources/slots.json'), 'Qt 场景资源');
        requireFile(path.join(bundle, 'resources/MusicBridge/worker.cjs'), 'Qt MusicBridge worker.cjs');
        requireFile(path.join(bundle, 'plugins/platforms/libqxcb.so'), 'Qt X11 平台插件');
        requireFile(path.join(bundle, 'bin/qt.conf'), 'Qt 运行路径配置');
    }

    console.log(`\nLinux bundle: ${bundle}`);
} finally {
    const reverted = restoreFlickPatches(root);
    if (reverted.length > 0) {
        console.log(`Flick patches reverted: ${reverted.join(', ')}`);
    }
}
