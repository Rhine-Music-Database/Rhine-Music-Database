// 校验全软件功能覆盖矩阵并生成覆盖审计报告；矩阵文件仅保留在本地工作区时按需执行。
const fs = require('node:fs');
const path = require('node:path');
const { generateCoverage } = require('./testing/coverage.cjs');

process.chdir(path.resolve(__dirname, '..'));

const matrixPath = path.resolve('docs/功能覆盖矩阵.md');
if (!fs.existsSync(matrixPath)) {
    console.log('跳过功能覆盖矩阵审计：本地工作区未提供 docs/功能覆盖矩阵.md');
    process.exit(0);
}

const strict = process.argv.includes('--strict');
const report = generateCoverage({ matrixPath });
const s = report.summary;

console.log('### 全软件功能覆盖审计');
console.log(
    `功能总数 ${s.totalFeatures} · 正常路径 ✅ ${s.normal['✅']} / 🟡 ${s.normal['🟡']} / 🔵 ${s.normal['🔵']} / 🔴 ${s.normal['🔴']}`,
);
console.log(
    `异常路径 ✅ ${s.error['✅']} / 🟡 ${s.error['🟡']} / 🔵 ${s.error['🔵']} / 🔴 ${s.error['🔴']}`,
);
console.log(
    `边界条件 ✅ ${s.boundary['✅']} / 🟡 ${s.boundary['🟡']} / 🔵 ${s.boundary['🔵']} / 🔴 ${s.boundary['🔴']}`,
);
console.log(
    `CTest 双向映射 ${s.mappedCtestCount}/${report.runtime.ctestTotal} · 未映射 ${s.unmappedCtestCount}`,
);
console.log(
    `缺口分布 P0 ${report.gapsByPriority.P0.length} · P1 ${report.gapsByPriority.P1.length} · P2 ${report.gapsByPriority.P2.length}`,
);

if (report.warnings.length > 0) {
    console.log('\n警告：');
    for (const warning of report.warnings) {
        console.log('- ' + warning);
    }
    for (const id of report.unmappedCtestIds) {
        console.log('  - 未映射 CTest: ' + id);
    }
    for (const source of report.uncoveredCoreSources) {
        console.log('  - 未追踪源码: ' + source);
    }
}

if (report.errors.length > 0) {
    console.error('\n校验失败：');
    for (const error of report.errors) {
        console.error('- ' + error);
    }
    process.exit(1);
}

if (strict && report.unmappedCtestIds.length > 0) {
    console.error('\n严格模式下不允许存在未映射的 CTest 用例');
    process.exit(1);
}

console.log('\n报告已生成：output/test-results/coverage.json 与 output/test-results/coverage.html');
