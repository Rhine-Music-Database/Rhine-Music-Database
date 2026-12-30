// 解析全软件功能覆盖矩阵，核对源码入口与测试注册表的双向映射，并生成审计报告。
const fs = require('node:fs');
const path = require('node:path');
const { readCatalog } = require('./catalog.cjs');

const VALID_STATUSES = ['✅', '🟡', '🔵', '🔴', '⚪'];
const VALID_PRIORITIES = new Set(['P0', 'P1', 'P2']);
const ID_PATTERN = /^[a-z][a-z0-9_]*\.[a-z][a-z0-9_]*\.[a-z][a-z0-9_]*$/;
const EXPECTED_COLUMNS = 14;

/**
 * 提取单元格中被反引号包裹的标识符或路径列表。
 */
function extractCodeTokens(cell) {
    const trimmed = cell.trim();
    if (!trimmed || trimmed === '无') {
        return [];
    }
    const tokens = [];
    const regex = /`([^`]+)`/g;
    let match = regex.exec(trimmed);
    while (match) {
        tokens.push(match[1].trim());
        match = regex.exec(trimmed);
    }
    return tokens;
}

/**
 * 解析状态单元格的首个状态图标与描述文本。
 */
function parseStatusCell(cell) {
    const trimmed = cell.trim();
    for (const icon of VALID_STATUSES) {
        if (trimmed.startsWith(icon)) {
            return {
                status: icon,
                text: trimmed.slice(icon.length).trim(),
            };
        }
    }
    return {
        status: '',
        text: trimmed,
    };
}

/**
 * 解析跨平台行为列（如 `macOS ✅ / Win 🔵 / Linux 🔵 / iOS ⚪`）。
 */
function parseCrossPlatform(cell) {
    const map = {};
    const aliases = {
        macOS: 'macOS',
        Win: 'Windows',
        Windows: 'Windows',
        Linux: 'Linux',
        iOS: 'iOS',
        iPadOS: 'iPadOS',
    };
    const parts = cell.split('/');
    for (const rawPart of parts) {
        const part = rawPart.trim();
        for (const [alias, canonical] of Object.entries(aliases)) {
            if (part.startsWith(alias + ' ')) {
                const rest = part.slice(alias.length).trim();
                const parsed = parseStatusCell(rest);
                if (parsed.status) {
                    map[canonical] = parsed.status;
                }
                break;
            }
        }
    }
    return map;
}

/**
 * 切分 Markdown 表格行，保留转义的竖线。
 */
function splitTableRow(line) {
    const stripped = line.trim().replace(/^\|/, '').replace(/\|$/, '');
    const cells = [];
    let current = '';
    for (let i = 0; i < stripped.length; i++) {
        if (stripped[i] === '\\' && stripped[i + 1] === '|') {
            current += '|';
            i++;
            continue;
        }
        if (stripped[i] === '|') {
            cells.push(current.trim());
            current = '';
            continue;
        }
        current += stripped[i];
    }
    cells.push(current.trim());
    return cells;
}

/**
 * 解析功能覆盖矩阵 Markdown 文档中的所有功能行。
 */
function parseMatrix(markdown) {
    const features = [];
    const lines = markdown.split(/\r?\n/);
    let inFeatureTable = false;

    for (let index = 0; index < lines.length; index++) {
        const line = lines[index].trim();
        if (!line.startsWith('|')) {
            inFeatureTable = false;
            continue;
        }

        const cells = splitTableRow(line);
        if (cells.length !== EXPECTED_COLUMNS) {
            inFeatureTable = false;
            continue;
        }

        if (cells[0] === '功能 ID' && cells[1] === '产品模块') {
            inFeatureTable = true;
            continue;
        }

        if (!inFeatureTable) {
            continue;
        }

        if (cells.every((cell) => /^:?-{3,}:?$/.test(cell))) {
            continue;
        }

        const idTokens = extractCodeTokens(cells[0]);
        const id = idTokens.length ? idTokens[0] : cells[0];
        const platforms = cells[4]
            .split(',')
            .map((item) => item.trim())
            .filter(Boolean);

        features.push({
            line: index + 1,
            id,
            module: cells[1],
            name: cells[2],
            sources: extractCodeTokens(cells[3]),
            platforms,
            normal: parseStatusCell(cells[5]),
            error: parseStatusCell(cells[6]),
            boundary: parseStatusCell(cells[7]),
            crossPlatformRaw: cells[8],
            crossPlatform: parseCrossPlatform(cells[8]),
            testIds: extractCodeTokens(cells[9]),
            evidence: cells[10],
            gaps: cells[11],
            priority: cells[12],
            phase: cells[13],
        });
    }

    return features;
}

/**
 * 递归扫描目录下的 QML 测试文件并提取 @rhine-test 业务 ID。
 */
function readDeclaredQmlTestIds(root, declared) {
    const qmlRoot = path.join(root, 'Qt/tests');
    if (!fs.existsSync(qmlRoot)) {
        return;
    }
    const stack = [qmlRoot];
    while (stack.length > 0) {
        const current = stack.pop();
        for (const entry of fs.readdirSync(current, { withFileTypes: true })) {
            const fullPath = path.join(current, entry.name);
            if (entry.isDirectory()) {
                stack.push(fullPath);
                continue;
            }
            if (!entry.name.startsWith('tst_') || !entry.name.endsWith('.qml')) {
                continue;
            }
            const firstLine = fs.readFileSync(fullPath, 'utf8').split(/\r?\n/, 1)[0] || '';
            const match = firstLine.match(/^\/\/ @rhine-test [a-z0-9_]+ ([a-z0-9_.]+)/);
            if (match) {
                declared.add(match[1]);
            }
        }
    }
}

/**
 * 从 CMakeLists.txt 和 QML 测试头收集所有平台声明的 CTest 业务 ID（含模板化用例与 Qt Test 发现前缀）。
 */
function readDeclaredCmakeTestIds(root) {
    const cmakePath = path.join(root, 'CMakeLists.txt');
    const declared = new Set();
    const prefixes = [];
    if (fs.existsSync(cmakePath)) {
        const content = fs.readFileSync(cmakePath, 'utf8');
        const addRegex = /rhine_add_test\(\s*\S+\s+([a-z][a-zA-Z0-9_.\-${}]+)\s+/g;
        let match = addRegex.exec(content);
        while (match) {
            const rawId = match[1];
            if (rawId.includes('${')) {
                prefixes.push(rawId.slice(0, rawId.indexOf('${')));
            } else {
                declared.add(rawId);
            }
            match = addRegex.exec(content);
        }

        const discoverRegex =
            /rhine_discover_qt_tests\(\s*\S+\s+\S+\s+([a-z][a-z0-9_]*)\s+([a-z][a-z0-9_]*)\s+/g;
        let discoverMatch = discoverRegex.exec(content);
        while (discoverMatch) {
            prefixes.push(`${discoverMatch[1]}.${discoverMatch[2]}.`);
            discoverMatch = discoverRegex.exec(content);
        }
    }

    readDeclaredQmlTestIds(root, declared);
    return { declared, prefixes };
}

/**
 * 安全读取 JSON 文件，不存在时返回 null。
 */
function readJsonIfExists(filePath) {
    if (!fs.existsSync(filePath)) {
        return null;
    }
    return JSON.parse(fs.readFileSync(filePath, 'utf8'));
}

/**
 * 安全读取 JSONL 文件，不存在时返回空数组。
 */
function readJsonLinesIfExists(filePath) {
    if (!fs.existsSync(filePath)) {
        return [];
    }
    return fs
        .readFileSync(filePath, 'utf8')
        .split(/\r?\n/)
        .map((line) => line.trim())
        .filter(Boolean)
        .map((line) => JSON.parse(line));
}

/**
 * 扫描 Qt/src 下新增的核心控制器、服务与设置源码，检测未纳入覆盖矩阵追踪的模块漂移。
 */
function findUncoveredCoreSources(features, root) {
    const srcDir = path.join(root, 'Qt/src');
    if (!fs.existsSync(srcDir)) {
        return [];
    }
    const tracked = new Set();
    for (const feature of features) {
        for (const source of feature.sources) {
            tracked.add(source.replaceAll('\\', '/'));
        }
    }
    const uncovered = [];
    for (const entry of fs.readdirSync(srcDir, { withFileTypes: true })) {
        if (!entry.isFile()) {
            continue;
        }
        if (!/(?:Controller|Service|Settings|Schema)\.cpp$/.test(entry.name)) {
            continue;
        }
        const rel = 'Qt/src/' + entry.name;
        if (!tracked.has(rel)) {
            uncovered.push(rel);
        }
    }
    return uncovered.sort();
}

/**
 * 合并当前构建目录的实时 CTest 注册表与最近一次执行结果（ctest.json），避免旧快照掩盖新增用例。
 */
function loadEffectiveCtestRows(root, resultsDir) {
    const executed = readJsonIfExists(path.join(resultsDir, 'ctest.json')) ?? [];
    const executedById = new Map(executed.map((row) => [row.id, row]));
    const buildDir = path.join(root, 'output/qt-build');
    if (!fs.existsSync(path.join(buildDir, 'CTestTestfile.cmake'))) {
        return executed;
    }
    try {
        const liveCatalog = readCatalog(buildDir);
        return liveCatalog.map((entry) => {
            const previous = executedById.get(entry.id);
            return previous ? { ...entry, ...previous } : { ...entry, status: 'unrun' };
        });
    } catch {
        // 沙箱或未完整构建环境无法执行 ctest 时，回退使用已有 ctest.json 快照。
        return executed;
    }
}

/**
 * 校验覆盖矩阵完整性、源码路径有效性以及与测试注册表的双向映射。
 */
function validateMatrix(features, options = {}) {
    const root = options.root || process.cwd();
    const resultsDir = options.resultsDir || path.join(root, 'output/test-results');
    const ctestRows = options.ctestRows ?? loadEffectiveCtestRows(root, resultsDir);
    const stages = options.stages ?? readJsonIfExists(path.join(resultsDir, 'stages.json')) ?? [];
    const suites = options.suites ?? readJsonLinesIfExists(path.join(resultsDir, 'suites.jsonl'));
    const cmakeDeclared = options.cmakeDeclared ?? readDeclaredCmakeTestIds(root);

    const errors = [];
    const warnings = [];
    const seenFeatureIds = new Set();
    const ctestById = new Map(ctestRows.map((row) => [row.id, row]));
    const mappedCtestIds = new Set();

    if (!features.length) {
        errors.push('覆盖矩阵未解析到任何功能条目');
    }

    for (const feature of features) {
        const prefix = `第 ${feature.line} 行 (${feature.id || '未知 ID'})`;
        if (!ID_PATTERN.test(feature.id)) {
            errors.push(`${prefix}: 功能 ID 不符合 <域>.<功能>.<行为> 规范`);
        } else if (seenFeatureIds.has(feature.id)) {
            errors.push(`${prefix}: 存在重复的功能 ID`);
        }
        seenFeatureIds.add(feature.id);

        if (!VALID_PRIORITIES.has(feature.priority)) {
            errors.push(`${prefix}: 非法优先级 ${feature.priority}`);
        }

        for (const [label, field] of [
            ['正常路径', feature.normal],
            ['异常路径', feature.error],
            ['边界条件', feature.boundary],
        ]) {
            if (!field.status) {
                errors.push(`${prefix}: ${label}缺少有效状态图标`);
            }
        }

        if (!feature.sources.length) {
            errors.push(`${prefix}: 缺少生产代码入口`);
        }

        for (const sourcePath of feature.sources) {
            const fullPath = path.join(root, sourcePath);
            if (!fs.existsSync(fullPath)) {
                errors.push(`${prefix}: 生产代码入口不存在 ${sourcePath}`);
            }
        }

        if (feature.normal.status === '✅' && !feature.testIds.length) {
            errors.push(`${prefix}: 正常路径标为 ✅ 但未关联任何自动化测试 ID`);
        }

        const matchedCtestStatuses = [];
        for (const testId of feature.testIds) {
            if (testId.includes('/')) {
                const fullPath = path.join(root, testId);
                if (!fs.existsSync(fullPath)) {
                    errors.push(`${prefix}: 关联测试文件不存在 ${testId}`);
                }
                continue;
            }

            if (ctestById.has(testId)) {
                mappedCtestIds.add(testId);
                matchedCtestStatuses.push(ctestById.get(testId).status);
                continue;
            }

            const inCmake =
                cmakeDeclared.declared.has(testId) ||
                cmakeDeclared.prefixes.some((item) => testId.startsWith(item));
            if (inCmake) {
                continue;
            }

            errors.push(`${prefix}: 未知的自动化测试 ID ${testId}`);
        }

        if (
            feature.normal.status === '✅' &&
            matchedCtestStatuses.length > 0 &&
            matchedCtestStatuses.every((status) => status === 'failed' || status === 'missing')
        ) {
            errors.push(`${prefix}: 正常路径标为 ✅ 但关联 CTest 均未通过`);
        }
    }

    const unmappedCtestIds = [];
    for (const row of ctestRows) {
        if (!mappedCtestIds.has(row.id)) {
            unmappedCtestIds.push(row.id);
        }
    }
    if (unmappedCtestIds.length > 0) {
        warnings.push(`存在 ${unmappedCtestIds.length} 项未映射到覆盖矩阵的 CTest 用例`);
    }

    const uncoveredCoreSources = options.checkSourceDrift === false ? [] : findUncoveredCoreSources(features, root);
    if (uncoveredCoreSources.length > 0) {
        warnings.push(`存在 ${uncoveredCoreSources.length} 个核心控制器/服务/设置源码未纳入覆盖矩阵`);
    }

    return {
        errors,
        warnings,
        unmappedCtestIds,
        uncoveredCoreSources,
        mappedCtestCount: mappedCtestIds.size,
        runtime: {
            ctestTotal: ctestRows.length,
            ctestPassed: ctestRows.filter((row) => row.status === 'passed').length,
            ctestFailed: ctestRows.filter((row) => row.status === 'failed').length,
            ctestSkipped: ctestRows.filter((row) => row.status === 'skipped').length,
            stagesTotal: stages.length,
            stagesPassed: stages.filter((row) => row.status === 'passed').length,
            stagesSkipped: stages.filter((row) => row.status === 'skipped').length,
            suitesCount: suites.length,
        },
    };
}

/**
 * 统计维度状态分布。
 */
function countStatuses(features, field) {
    const counts = { '✅': 0, '🟡': 0, '🔵': 0, '🔴': 0, '⚪': 0 };
    for (const feature of features) {
        const icon = feature[field].status;
        if (icon in counts) {
            counts[icon]++;
        }
    }
    return counts;
}

/**
 * 构建结构化覆盖审计报告。
 */
function buildReport(features, validation) {
    const modules = new Map();
    const platforms = new Map();
    const targetPlatforms = ['macOS', 'Windows', 'Linux', 'iOS', 'iPadOS'];

    for (const platform of targetPlatforms) {
        platforms.set(platform, { '✅': 0, '🟡': 0, '🔵': 0, '🔴': 0, '⚪': 0, applicable: 0 });
    }

    for (const feature of features) {
        const mod = modules.get(feature.module) ?? {
            module: feature.module,
            total: 0,
            normalCovered: 0,
            errorCovered: 0,
            boundaryCovered: 0,
            gaps: 0,
        };
        mod.total++;
        if (feature.normal.status === '✅') {
            mod.normalCovered++;
        }
        if (feature.error.status === '✅') {
            mod.errorCovered++;
        }
        if (feature.boundary.status === '✅') {
            mod.boundaryCovered++;
        }
        if (feature.gaps && feature.gaps !== '无') {
            mod.gaps++;
        }
        modules.set(feature.module, mod);

        for (const platform of targetPlatforms) {
            const bucket = platforms.get(platform);
            const applicable = feature.platforms.includes(platform);
            if (!applicable) {
                bucket['⚪']++;
                continue;
            }
            bucket.applicable++;
            const platformKey = platform === 'iPadOS' ? 'iOS' : platform;
            const icon = feature.crossPlatform[platform] || feature.crossPlatform[platformKey] || '🔵';
            if (icon in bucket) {
                bucket[icon]++;
            }
        }
    }

    const gapsByPriority = { P0: [], P1: [], P2: [] };
    for (const feature of features) {
        const hasGap =
            feature.normal.status === '🔴' ||
            feature.normal.status === '🟡' ||
            feature.error.status === '🔴' ||
            feature.error.status === '🟡' ||
            feature.boundary.status === '🔴' ||
            feature.boundary.status === '🟡';
        if (hasGap && gapsByPriority[feature.priority]) {
            gapsByPriority[feature.priority].push({
                id: feature.id,
                module: feature.module,
                name: feature.name,
                normal: feature.normal.status,
                error: feature.error.status,
                boundary: feature.boundary.status,
                gaps: feature.gaps,
                phase: feature.phase,
            });
        }
    }

    return {
        generatedAt: new Date().toISOString(),
        summary: {
            totalFeatures: features.length,
            normal: countStatuses(features, 'normal'),
            error: countStatuses(features, 'error'),
            boundary: countStatuses(features, 'boundary'),
            mappedCtestCount: validation.mappedCtestCount,
            unmappedCtestCount: validation.unmappedCtestIds.length,
        },
        runtime: validation.runtime,
        modules: Array.from(modules.values()),
        platforms: Object.fromEntries(platforms),
        gapsByPriority,
        unmappedCtestIds: validation.unmappedCtestIds,
        uncoveredCoreSources: validation.uncoveredCoreSources ?? [],
        errors: validation.errors,
        warnings: validation.warnings,
        features,
    };
}

/**
 * 转义 HTML 文本节点，防止报告渲染注入。
 */
function escapeHtml(text) {
    return String(text ?? '')
        .replaceAll('&', '&amp;')
        .replaceAll('<', '&lt;')
        .replaceAll('>', '&gt;')
        .replaceAll('"', '&quot;');
}

/**
 * 渲染独立可浏览的 HTML 覆盖报告。
 */
function renderHtml(report) {
    const s = report.summary;
    const rowsHtml = report.features
        .map((feature) => {
            const tests = feature.testIds.length
                ? feature.testIds.map((id) => `<code>${escapeHtml(id)}</code>`).join('<br>')
                : '<span class="muted">无</span>';
            return `<tr data-priority="${escapeHtml(feature.priority)}" data-module="${escapeHtml(feature.module)}" data-normal="${escapeHtml(feature.normal.status)}">
<td><code>${escapeHtml(feature.id)}</code></td>
<td>${escapeHtml(feature.module)}</td>
<td><strong>${escapeHtml(feature.name)}</strong></td>
<td>${escapeHtml(feature.normal.status)} ${escapeHtml(feature.normal.text)}</td>
<td>${escapeHtml(feature.error.status)} ${escapeHtml(feature.error.text)}</td>
<td>${escapeHtml(feature.boundary.status)} ${escapeHtml(feature.boundary.text)}</td>
<td>${escapeHtml(feature.crossPlatformRaw)}</td>
<td>${tests}</td>
<td>${escapeHtml(feature.gaps)}</td>
<td><span class="prio prio-${escapeHtml(feature.priority)}">${escapeHtml(feature.priority)}</span></td>
<td>${escapeHtml(feature.phase)}</td>
</tr>`;
        })
        .join('\n');

    return `<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<title>RhineMusicPanel 全软件功能覆盖报告</title>
<style>
body { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", sans-serif; margin: 24px; color: #1f2328; background: #f6f8fa; }
h1 { margin: 0 0 8px; font-size: 22px; }
.meta { color: #57606a; font-size: 13px; margin-bottom: 18px; }
.cards { display: grid; grid-template-columns: repeat(auto-fit, minmax(180px, 1fr)); gap: 12px; margin-bottom: 18px; }
.card { background: #fff; border: 1px solid #d0d7de; border-radius: 8px; padding: 12px 14px; }
.card .label { font-size: 12px; color: #57606a; }
.card .value { font-size: 22px; font-weight: 700; margin-top: 4px; }
.controls { display: flex; gap: 12px; margin-bottom: 14px; flex-wrap: wrap; }
select { padding: 6px 10px; border: 1px solid #d0d7de; border-radius: 6px; background: #fff; }
table { width: 100%; border-collapse: collapse; background: #fff; border: 1px solid #d0d7de; font-size: 13px; }
th, td { border: 1px solid #d8dee4; padding: 8px 10px; vertical-align: top; text-align: left; }
th { background: #f0f3f6; position: sticky; top: 0; }
code { background: #eff1f3; padding: 1px 4px; border-radius: 4px; font-size: 12px; }
.muted { color: #8c959f; }
.prio { display: inline-block; padding: 2px 6px; border-radius: 4px; font-weight: 600; font-size: 12px; }
.prio-P0 { background: #ffebe9; color: #cf222e; }
.prio-P1 { background: #fff8c5; color: #9a6700; }
.prio-P2 { background: #ddf4ff; color: #0969da; }
</style>
</head>
<body>
<h1>RhineMusicPanel 全软件功能覆盖报告</h1>
<div class="meta">生成时间：${escapeHtml(report.generatedAt)} · CTest 已映射：${s.mappedCtestCount}/${report.runtime.ctestTotal} · 未映射：${s.unmappedCtestCount}</div>
<div class="cards">
  <div class="card"><div class="label">功能总数</div><div class="value">${s.totalFeatures}</div></div>
  <div class="card"><div class="label">正常路径 ✅ / 🟡 / 🔴</div><div class="value">${s.normal['✅']} / ${s.normal['🟡']} / ${s.normal['🔴']}</div></div>
  <div class="card"><div class="label">异常路径 ✅ / 🟡 / 🔴</div><div class="value">${s.error['✅']} / ${s.error['🟡']} / ${s.error['🔴']}</div></div>
  <div class="card"><div class="label">边界条件 ✅ / 🟡 / 🔴</div><div class="value">${s.boundary['✅']} / ${s.boundary['🟡']} / ${s.boundary['🔴']}</div></div>
  <div class="card"><div class="label">P0 / P1 / P2 缺口项</div><div class="value">${report.gapsByPriority.P0.length} / ${report.gapsByPriority.P1.length} / ${report.gapsByPriority.P2.length}</div></div>
</div>
<div class="controls">
  <select id="prioFilter"><option value="">全部优先级</option><option value="P0">仅 P0</option><option value="P1">仅 P1</option><option value="P2">仅 P2</option></select>
  <select id="statusFilter"><option value="">全部正常路径状态</option><option value="🔴">仅缺失 🔴</option><option value="🟡">仅部分 🟡</option><option value="🔵">仅未验证 🔵</option><option value="✅">仅已覆盖 ✅</option></select>
</div>
<table>
<thead><tr><th>功能 ID</th><th>模块</th><th>功能名称</th><th>正常路径</th><th>异常路径</th><th>边界条件</th><th>跨平台行为</th><th>自动化测试 ID</th><th>缺口</th><th>优先级</th><th>阶段</th></tr></thead>
<tbody>
${rowsHtml}
</tbody>
</table>
<script>
const prio = document.getElementById('prioFilter');
const status = document.getElementById('statusFilter');
function applyFilters() {
  for (const row of document.querySelectorAll('tbody tr')) {
    const matchPrio = !prio.value || row.dataset.priority === prio.value;
    const matchStatus = !status.value || row.dataset.normal === status.value;
    row.style.display = matchPrio && matchStatus ? '' : 'none';
  }
}
prio.addEventListener('change', applyFilters);
status.addEventListener('change', applyFilters);
</script>
</body>
</html>
`;
}

/**
 * 读取矩阵、校验双向映射并写出 JSON 与 HTML 报告。
 */
function generateCoverage(options = {}) {
    const root = options.root || process.cwd();
    const matrixPath = options.matrixPath || path.join(root, 'docs/功能覆盖矩阵.md');
    const outputDir = options.outputDir || path.join(root, 'output/test-results');
    const markdown = fs.readFileSync(matrixPath, 'utf8');
    const features = parseMatrix(markdown);
    const validation = validateMatrix(features, { ...options, root, resultsDir: outputDir });
    const report = buildReport(features, validation);

    if (options.writeFiles !== false) {
        fs.mkdirSync(outputDir, { recursive: true });
        fs.writeFileSync(path.join(outputDir, 'coverage.json'), JSON.stringify(report, null, 2) + '\n');
        fs.writeFileSync(path.join(outputDir, 'coverage.html'), renderHtml(report));
    }

    return report;
}

module.exports = {
    parseMatrix,
    validateMatrix,
    findUncoveredCoreSources,
    buildReport,
    renderHtml,
    generateCoverage,
};
