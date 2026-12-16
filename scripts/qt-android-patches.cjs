// 自建 Qt for Android kit 的源码补丁：构建期按内容锚点应用，不依赖行号。
//
// Qt 6.12.0 曾在 Android Vulkan Surface 销毁与 vkQueuePresentKHR 之间发生竞态。
// 6.12.1 已重构 QAndroidPlatformWindow 的 Surface 生命周期：销毁前同步发送
// QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed，Vulkan surface 也改由基类的
// releaseSurface() / destroyWindowSurface() 管理，因此旧补丁不再需要。
//
// 保留这套通用机制：未来若确有源码修复，每个补丁仍是「精确文本 → 精确文本」的替换，
// 命中次数必须严格等于 expect（默认 1）；重复构建幂等，锚点消失则直接失败。
const fs = require('node:fs');
const path = require('node:path');

const patches = [];

/** 按锚点走一遍补丁。write=false 时只校验不写盘。 */
function walkQtAndroidPatches(root, write) {
    const touched = [];
    for (const patch of patches) {
        const file = path.join(root, 'third_party/qt', patch.file);
        let text = fs.readFileSync(file, 'utf8');
        let changed = false;
        for (const edit of patch.edits) {
            const expect = edit.expect ?? 1;
            const pending = text.split(edit.find).length - 1;
            const settled = text.split(edit.replace).length - 1;
            if (pending === 0 && settled >= expect) {
                continue;
            }
            if (pending !== expect) {
                throw new Error(
                    `qt-android patch "${patch.name}" anchor mismatch in ${patch.file}: ` +
                        `expected ${expect} occurrence(s), found ${pending}. ` +
                        '上游文件结构变了，请更新 scripts/qt-android-patches.cjs 的锚点。',
                );
            }
            text = text.split(edit.find).join(edit.replace);
            changed = true;
        }
        if (changed) {
            if (write) {
                fs.writeFileSync(file, text);
            }
            touched.push(patch.file);
        }
    }
    return touched;
}

/** 把补丁应用到 third_party/qt 工作树，返回实际改动的文件列表（已应用则为空）。 */
function applyQtAndroidPatches(root = path.resolve(__dirname, '..')) {
    return walkQtAndroidPatches(root, true);
}

/** 干跑：只校验锚点是否齐全，返回尚未应用的文件列表。 */
function pendingQtAndroidPatches(root = path.resolve(__dirname, '..')) {
    return walkQtAndroidPatches(root, false);
}

/** 把补丁触及的文件从 git 还原，submodule 工作树恢复干净。 */
function restoreQtAndroidPatches(root = path.resolve(__dirname, '..')) {
    const files = [...new Set(patches.map((patch) => patch.file.replace(/^qtbase\//, '')))];
    if (files.length === 0) {
        return [];
    }

    const { spawnSync } = require('node:child_process');
    const submodule = path.join(root, 'third_party', 'qt', 'qtbase');
    if (!fs.existsSync(path.join(submodule, '.git'))) {
        throw new Error('third_party/qt/qtbase 不是 git 工作树，无法自动还原补丁');
    }
    const result = spawnSync('git', ['-C', submodule, 'checkout', '--', ...files], {
        encoding: 'utf8',
    });
    if (result.status !== 0) {
        throw new Error(`git checkout 还原补丁文件失败：${(result.stderr || result.stdout || '').trim()}`);
    }
    const dirty = spawnSync('git', ['-C', submodule, 'status', '--porcelain', '--', ...files], {
        encoding: 'utf8',
    });
    if ((dirty.stdout || '').trim().length > 0) {
        throw new Error(`补丁文件还原后仍有改动：\n${dirty.stdout}`);
    }
    return files;
}

module.exports = { applyQtAndroidPatches, pendingQtAndroidPatches, restoreQtAndroidPatches };

if (require.main === module) {
    const applied = applyQtAndroidPatches();
    console.log(
        applied.length === 0
            ? 'qt-android patches: none required'
            : `qt-android patches applied: ${applied.join(', ')}`,
    );
    const reverted = restoreQtAndroidPatches();
    console.log(`qt-android patches reverted: ${reverted.length ? reverted.join(', ') : 'none'}`);
}
