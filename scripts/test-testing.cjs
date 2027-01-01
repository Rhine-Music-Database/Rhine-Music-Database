const assert = require('node:assert/strict');
const { execFileSync } = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const test = require('node:test');
const { readCatalog } = require('./testing/catalog.cjs');

function configure(t, registrations) {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine tests '));
    t.after(() => fs.rmSync(root, { recursive: true, force: true }));
    const modulePath = path.resolve(__dirname, '../cmake/RhineTesting.cmake').replaceAll('\\', '/');
    fs.writeFileSync(
        path.join(root, 'CMakeLists.txt'),
        `
cmake_minimum_required(VERSION 3.24)
project(Discovery NONE)
enable_testing()
include("${modulePath}")
${registrations}
`,
    );
    execFileSync('cmake', ['-S', root, '-B', root, '-G', 'Ninja'], { stdio: 'pipe' });
    return root;
}

test('新增测试自动执行，设备缺失只跳过声明了设备要求的测试', (t) => {
    const node = process.execPath.replaceAll('\\', '/');
    const root = configure(
        t,
        `
rhine_add_test(new_case demo.unit.runs unit "普通测试" COMMAND "${node}" -e "process.exit(0)")
rhine_add_test(device_case demo.device.probes integration "设备探测" REQUIRES gpu COMMAND "${node}" -e "process.exit(77)")
`,
    );
    const tests = readCatalog(root);
    assert.deepEqual(tests.map((entry) => entry.name).sort(), ['device_case', 'new_case']);
    assert.ok(tests.every((entry) => entry.built && !entry.disabled));
    const log = execFileSync('ctest', ['--test-dir', root, '--no-tests=error'], { encoding: 'utf8' });
    assert.match(log, /new_case[^\n]*Passed/);
    assert.match(log, /device_case[^\n]*Skipped/);
});

test('测试目录拒绝用问题编号命名的场景，允许独立的追溯标签', (t) => {
    const register = (name, id) =>
        configure(t, 'rhine_add_test(' + name + ' ' + id + ' unit "示例" ISSUE 42 COMMAND cmake -E true)');
    const [entry] = readCatalog(register('qt_queue_order', 'playback.queue.keep_order'));
    assert.equal(entry.issue, '42');
    assert.throws(() => readCatalog(register('qt_issue_42_case', entry.id)), /业务功能/);
    assert.throws(() => readCatalog(register(entry.name, 'playback.issue_42.keep_order')), /业务功能/);
});

test('空测试集不能通过发现阶段', (t) => {
    assert.throws(() => readCatalog(configure(t, '')), /未发现测试/);
});

const { select, reconcile, summarize } = require('./testing/ctest.cjs');
test('精确复现拒绝未知名称，结果核对拒绝漏跑、重复与未授权跳过', () => {
    const entry = { name: 'qt_sample', id: 'demo.test.runs', title: '示例', module: 'demo' };
    assert.deepEqual(select([entry], entry.id), [entry]);
    assert.throws(() => select([entry], '.*'), /唯一测试/);
    const missing = reconcile([entry], []);
    assert.equal(missing[0].status, 'missing');
    assert.match(summarize(missing, 1), /npm test -- --case demo.test.runs/);
    const skip = { name: entry.name, status: 'skipped', notes: [] };
    assert.throws(() => reconcile([entry], [skip, skip]), /重复/);
    assert.throws(() => reconcile([], [skip]), /计划外/);
    assert.equal(reconcile([entry], [skip])[0].status, 'failed');
    assert.equal(reconcile([{ ...entry, requires: 'gpu' }], [skip])[0].status, 'skipped');
});

test('重复业务 ID 在配置期失败', (t) => {
    assert.throws(
        () =>
            configure(
                t,
                `
rhine_add_test(first demo.test.runs unit "测试" COMMAND cmake -E true)
rhine_add_test(second demo.test.runs unit "重复" COMMAND cmake -E true)
`,
            ),
        /Duplicate test id/,
    );
});

const { discover, runStages } = require('./testing/stages.cjs');
test('自动发现新增 Node 文件，专用设备脚本单独列出', (t) => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-discovery-'));
    t.after(() => fs.rmSync(root, { recursive: true, force: true }));
    fs.mkdirSync(path.join(root, 'scripts'));
    fs.mkdirSync(path.join(root, 'Qt/tests'), { recursive: true });
    fs.writeFileSync(path.join(root, 'scripts/test-future.cjs'), '');
    fs.writeFileSync(path.join(root, 'scripts/provider-regression.cjs'), '');
    fs.writeFileSync(path.join(root, 'scripts/test-device.cjs'), '// @requires gpu\r\n');
    fs.writeFileSync(path.join(root, 'Qt/tests/sample.test.cjs'), '');
    assert.deepEqual(discover(root), {
        tests: ['scripts/provider-regression.cjs', 'scripts/test-future.cjs', 'Qt/tests/sample.test.cjs'],
        hardware: [{ script: 'scripts/test-device.cjs', requires: 'gpu' }],
    });
});

test('单阶段失败后继续收集独立结果，最终门禁失败', (t) => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-stages-'));
    t.after(() => fs.rmSync(root, { recursive: true, force: true }));
    const file = path.join(root, 'report.json');
    const stages = [
        {
            title: '失败',
            run() {
                throw new Error('fixture');
            },
        },
        { title: '后续', run() {} },
    ];
    assert.throws(() => runStages(stages, file, false), /未通过/);
    assert.deepEqual(
        JSON.parse(fs.readFileSync(file)).map((item) => item.status),
        ['failed', 'passed'],
    );
});

const { updateHistory } = require('./testing/history.cjs');

test('设备门禁区分可选与必须，基准丢失测量值时失败', () => {
    const endpoint = { name: 'endpoint', requires: 'audio-output' };
    const result = { name: 'endpoint', status: 'skipped', notes: [] };
    assert.equal(reconcile([endpoint], [result])[0].status, 'skipped');
    assert.equal(reconcile([endpoint], [result], ['audio-output'])[0].status, 'failed');
    assert.equal(
        reconcile([{ name: 'test', layer: 'benchmark' }], [{ name: 'test', status: 'passed' }])[0].status,
        'failed',
    );
});

test('性能基准与失败次数按业务 ID 滚动保留最近二十次', (t) => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-history-'));
    t.after(() => fs.rmSync(root, { recursive: true, force: true }));
    const row = { id: 'demo.fft.sample', title: '频谱', seconds: 0.1, status: 'passed', nanoseconds: 120 };
    updateHistory([{ ...row, status: 'failed' }], root);
    for (let i = 0; i < 18; i++) {
        updateHistory([row], root);
    }
    const summary = updateHistory([{ ...row, nanoseconds: 150 }], root);
    assert.match(summary, /近 20 次执行失败 1 次/);
    assert.match(summary, /150 ns，历史中位数 120 ns/);
    assert.doesNotMatch(updateHistory([row], root), /执行失败/);
});

const {
    parseMatrix,
    validateMatrix,
    findUncoveredCoreSources,
    buildReport,
    renderHtml,
} = require('./testing/coverage.cjs');

test('覆盖矩阵校验源码入口、测试映射、新增模块漂移与状态一致性', (t) => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-coverage-'));
    t.after(() => fs.rmSync(root, { recursive: true, force: true }));
    fs.mkdirSync(path.join(root, 'Qt/src'), { recursive: true });
    fs.writeFileSync(path.join(root, 'Qt/src/Demo.cpp'), '');
    fs.writeFileSync(path.join(root, 'Qt/src/NewFeatureController.cpp'), '');
    const sample = [
        '| 功能 ID | 产品模块 | 功能名称 | 生产代码入口 | 支持平台 | 正常路径 | 异常路径 | 边界条件 | 跨平台行为 | 自动化测试 ID | 验证证据 | 缺口 | 优先级 | 补齐阶段 |',
        '| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |',
        '| `demo.core.works` | 示例 | 正常功能 | `Qt/src/Demo.cpp` | macOS, Windows | ✅ 正常 | 🟡 缺重试 | 🔴 缺边界 | macOS ✅ / Win 🔵 | `demo.unit.runs` | 通过 | 缺边界 | P0 | F2 |',
        '| `demo.core.broken` | 示例 | 坏路径 | `Qt/src/Missing.cpp` | macOS | ✅ 假通过 | 🔴 无 | 🔴 无 | macOS ✅ | `demo.unit.failed` | 失败 | 无 | P1 | F2 |',
    ].join('\n');
    const features = parseMatrix(sample);
    assert.equal(features.length, 2);
    assert.deepEqual(findUncoveredCoreSources(features, root), ['Qt/src/NewFeatureController.cpp']);
    const validation = validateMatrix(features, {
        root,
        ctestRows: [
            { id: 'demo.unit.runs', status: 'passed' },
            { id: 'demo.unit.failed', status: 'failed' },
            { id: 'demo.unit.unmapped', status: 'passed' },
        ],
        stages: [],
        suites: [],
        cmakeDeclared: { declared: new Set(), prefixes: [] },
    });
    assert.ok(validation.errors.some((msg) => msg.includes('生产代码入口不存在 Qt/src/Missing.cpp')));
    assert.ok(validation.errors.some((msg) => msg.includes('关联 CTest 均未通过')));
    assert.deepEqual(validation.unmappedCtestIds, ['demo.unit.unmapped']);
    assert.deepEqual(validation.uncoveredCoreSources, ['Qt/src/NewFeatureController.cpp']);
    const report = buildReport(features, validation);
    assert.equal(report.summary.totalFeatures, 2);
    assert.equal(report.gapsByPriority.P0.length, 1);
    assert.match(renderHtml(report), /RhineMusicPanel 全软件功能覆盖报告/);
});
