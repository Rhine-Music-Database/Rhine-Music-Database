const { execFileSync } = require('node:child_process');

// Archive 会让普通构建的产物路径指向临时安装目录。只移除本项目归档生成的链接，
// 否则下一次 build 可能无法创建 .app，或通过仍有效的链接改写归档产物。
function unlinkArchiveProducts(build) {
    execFileSync('find', [
        build, '-type', 'l', '-lname', '*/ArchiveIntermediates/RhineMusicDatabase/*', '-delete',
    ], { stdio: 'inherit' });
}

module.exports = { unlinkArchiveProducts };
