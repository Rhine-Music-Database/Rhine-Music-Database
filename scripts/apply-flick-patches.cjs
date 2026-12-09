// 把 patches/flick/ 下的补丁幂等地应用到 third_party/Flick 子模块工作树。
//
// Flick 是上游子模块（.gitmodules 钉住 gitlink），Rhine 对它的定制一律走补丁：
// 改动以 `git -C third_party/Flick diff > patches/flick/NNNN-*.patch` 固化在
// 主仓库里，子模块源码保持上游原样；构建入口（scripts/build-flutter-android.cjs）
// 在 cargokit 编译 Rust 之前调用本脚本，CI 与本地同一份补丁、同一份源码基线。
//
// 幂等语义：
//   * 补丁可干净应用          → 应用；
//   * 已经应用过（反向可应用）→ 跳过；
//   * 都不行                  → 报错退出，绝不半套应用或静默跳过。
//   * 子模块未初始化          → 跳过（初始化由文档/CI 的 submodule update 负责，
//     后续 Flutter 构建会因缺 rust_builder 自行失败并给出明确原因）。
//
// 基线：所有补丁基于 gitlink cb2b505e75e45194a501892e058cc025b2cc8b28 生成。
// 升级 Flick 时先 `git apply --reverse` 卸掉补丁再升，然后重新固化。
const fs = require('node:fs');
const path = require('node:path');
const { spawnSync } = require('node:child_process');

const root = path.resolve(__dirname, '..');
const submodule = path.join(root, 'third_party', 'Flick');
const patchDir = path.join(root, 'patches', 'flick');

function git(args, options = {}) {
    return spawnSync('git', ['-C', submodule, ...args], {
        encoding: 'utf8',
        maxBuffer: 8 << 20,
        ...options,
    });
}

if (!fs.existsSync(path.join(submodule, '.git'))) {
    console.log('跳过 Flick 补丁：third_party/Flick 未初始化。');
    process.exit(0);
}

const patches = fs
    .readdirSync(patchDir)
    .filter((file) => file.endsWith('.patch'))
    .sort();
if (patches.length === 0) {
    console.log('没有 Flick 补丁，跳过。');
    process.exit(0);
}

let applied = 0;
let skipped = 0;
for (const patch of patches) {
    const file = path.join(patchDir, patch);
    const check = git(['apply', '--check', file]);
    if (check.status === 0) {
        const result = git(['apply', file]);
        if (result.status !== 0) {
            throw new Error(`应用补丁 ${patch} 失败：\n${result.stderr}`);
        }
        console.log(`已应用 Flick 补丁：${patch}`);
        applied += 1;
        continue;
    }
    const reverseCheck = git(['apply', '--reverse', '--check', file]);
    if (reverseCheck.status === 0) {
        console.log(`Flick 补丁已生效，跳过：${patch}`);
        skipped += 1;
        continue;
    }
    const head = git(['rev-parse', '--short', 'HEAD']).stdout?.trim() || '(未知)';
    throw new Error(
        `补丁 ${patch} 既不能应用也不能反向应用——third_party/Flick 工作树状态` +
            `（HEAD ${head}）与补丁基线不符。\n` +
            '  * 若子模块被手动改过：先还原（git -C third_party/Flick checkout -- rust/src）；\n' +
            '  * 若升级了 Flick：按脚本头注释重新固化补丁。',
    );
}
console.log(`Flick 补丁处理完成：新应用 ${applied}，已生效 ${skipped}。`);
