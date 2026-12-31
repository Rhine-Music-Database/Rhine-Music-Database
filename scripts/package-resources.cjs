// 按显式白名单组装干净的应用，禁止整目录复制暂存区。
const fs = require('node:fs');
const path = require('node:path');
const store = process.argv.includes('--appstore');
const root = path.resolve(store ? 'output/appstore/resources' : 'output/resources');
const out = path.resolve(process.argv[2]);
const files = [
    'archive-baked-surface.bin',
    'archive-baked-surface-bc7.bin',
    'archive-baked-light.bin',
    'archive-baked-normal.bin',
    'archive-cassette.bin',
    'archive-cassette-indices.bin',
    'archive-cassette.json',
    'archive-assembly.bin',
    'archive-assembly-indices.bin',
    'archive-assembly.json',
    ...['archive-cassette', 'archive-assembly'].flatMap((name) =>
        ['.json', '.bin', '-indices.bin'].map((suffix) => `glass/${name}${suffix}`),
    ),
    'glass/glass-surface-bc7.bin',
    'NotoSansSymbols2-Regular.ttf',
    'slots.json',
    'scene-fixture.json',
];
if (store) {
    files.push('fonts/LICENSE.txt', ...['Light', 'Regular', 'Medium', 'Bold'].map(
        (weight) => `fonts/HarmonyOS_Sans_SC_${weight}.ttf`,
    ));
} else {
    files.push('boot-lettering-art.json', 'misans-glyphs.json',
        ...['light', 'regular', 'demibold', 'bold'].map((w) => `RhineMiSans-${w}.otf`));
}
fs.mkdirSync(out, {
    recursive: true,
});
for (const name of files) {
    fs.mkdirSync(path.dirname(path.join(out, name)), { recursive: true });
    fs.copyFileSync(path.join(root, name), path.join(out, name));
}
if (!store) {
    packageBridge();
}

function packageBridge() {
    const bridge = path.join(root, 'MusicBridge');
    const bundle = path.resolve('output/bridge-build');
    const target = path.join(out, 'MusicBridge');
    fs.mkdirSync(target, {
        recursive: true,
    });
    // 发布包只放单文件桥接；平台插件和词典资源单独复制。
    fs.copyFileSync(path.join(bundle, 'MusicBridge/worker.cjs'), path.join(target, 'worker.cjs'));
    for (const name of ['lyrics-source.json', 'LyricsKit-LICENSE', 'NODE-LICENSE']) {
        fs.copyFileSync(path.join(bridge, name), path.join(target, name));
    }
    fs.copyFileSync(
        path.join(bundle, 'MusicBridge/plugin-control-cli.cjs'),
        path.join(target, 'plugin-control-cli.cjs'),
    );
    const nodeName = process.platform === 'win32' ? 'node.exe' : 'node';
    fs.copyFileSync(path.join(bridge, nodeName), path.join(target, nodeName));
    fs.chmodSync(path.join(target, nodeName), 0o755);
    for (const name of ['plugins', 'local-plugins', 'kuromoji-dict', 'kuromoji-licenses', 'cantonese-data']) {
        const source = path.join(bundle, 'MusicBridge', name);
        if (fs.existsSync(source)) {
            fs.cpSync(source, path.join(target, name), { recursive: true });
        }
    }
}
const notice = path.join(out, 'NOTICE');
if (store) {
    // 独立塞壬测试包仍链接本地调音模块，保留对应的两节许可。
    const text = fs.readFileSync('NOTICE', 'utf8')
        .replace('# 来源与许可', '# Track 0 来源与许可\n\n以下为项目各渠道的说明。商店版不包含 MusicBridge、Node、FFmpeg 或 Crashpad。')
        .replace('网易云接口、加密、账号与请求实现', '该组件的接口、加密、账号与请求实现');
    const sections = text.split(/(?=^#{2,3} )/m);
    const included = process.argv.includes('--siren-test')
        ? sections
        : sections.filter((section) => !/^### (Flick|AutoEq)\r?$/m.test(section));
    fs.writeFileSync(notice, included.join(''));
} else {
    fs.copyFileSync('NOTICE', notice);
}
fs.copyFileSync('NOTICE', path.join(out, 'NOTICE'));
// 词典编入播放核心，桌面、iOS 和商店版均需要随包提供许可与来源。
for (const name of ['LICENSE', 'NOTICE.txt']) {
    fs.cpSync(path.join('licenses/OpenCC', name), path.join(out, 'third-party/OpenCC', name));
}
// 许可证原样复制，不转换字体或替换资源。
fs.copyFileSync('licenses/NotoSansSymbols2-OFL.txt', path.join(out, 'NotoSansSymbols2-OFL.txt'));
if (!store) {
    fs.copyFileSync('licenses/MiSans-license.pdf', path.join(out, 'MiSans-license.pdf'));
}
fs.writeFileSync(path.join(out, 'runtime-packages.json'), JSON.stringify({ core: true }, null, 2) + '\n');
console.log(`Clean resources: ${files.length} files`);
