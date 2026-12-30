const fs = require('node:fs');
const path = require('node:path');
const { execFileSync, spawnSync } = require('node:child_process');
const { updateHistory } = require('./history.cjs');
const { readCatalog, markdown } = require('./catalog.cjs');

function select(tests, id) {
    if (!id) {
        return tests;
    }
    const found = tests.filter((entry) => entry.id === id || entry.name === id);
    if (found.length !== 1) {
        throw new Error('找不到唯一测试 ' + id);
    }
    return found;
}

function reconcile(plan, results, required = []) {
    const byName = new Map(results.map((result) => [result.name, result]));
    const names = new Set(plan.map((entry) => entry.name));
    if (byName.size !== results.length || results.some((result) => !names.has(result.name))) {
        throw new Error('CTest 结果含重复或计划外条目');
    }
    return plan.map((entry) => {
        const result = byName.get(entry.name);
        if (!result) {
            return { ...entry, status: 'missing', notes: ['未收到执行结果'] };
        }
        if (entry.layer === 'benchmark' && result.status === 'passed' && !(result.nanoseconds > 0)) {
            return { ...entry, ...result, status: 'failed', notes: ['基准未输出测量值'] };
        }
        if (result.status === 'skipped' && required.includes(entry.requires)) {
            return { ...entry, ...result, status: 'failed', notes: ['必要设备不可用 ' + entry.requires] };
        }
        if (entry.disabled || (result.status === 'skipped' && !entry.requires)) {
            return {
                ...entry,
                ...result,
                status: 'failed',
                notes: [entry.disabled ? '用例被禁用' : '未声明跳过条件'],
            };
        }
        return { ...entry, ...result };
    });
}

function summarize(rows, total) {
    const count = (status) => rows.filter((row) => row.status === status).length;
    const lines = [
        '### Qt 自动化测试',
        '',
        `注册 ${total} · 计划 ${rows.length} · 通过 ${count('passed')} · 失败 ${count('failed')} · 跳过 ${count('skipped')} · 未执行 ${count('missing')}`,
        '',
        '| 模块 | 通过 | 失败 | 跳过 | 未执行 | 累计秒数 |',
        '| --- | ---: | ---: | ---: | ---: | ---: |',
    ];
    const groups = new Map();
    for (const row of rows) {
        const group = groups.get(row.module) ?? { passed: 0, failed: 0, skipped: 0, missing: 0, seconds: 0 };
        group[row.status]++;
        group.seconds += row.seconds ?? 0;
        groups.set(row.module, group);
    }
    for (const [name, g] of groups) {
        lines.push(
            `| ${name} | ${g.passed} | ${g.failed} | ${g.skipped} | ${g.missing} | ${g.seconds.toFixed(2)} |`,
        );
    }
    lines.push('');
    for (const row of rows) {
        if (row.status === 'passed' && !row.notes.length) {
            continue;
        }
        const reason = row.notes.join(' / ') || row.requires || '';
        lines.push(`- **${row.status}** ${row.title} ${reason} · \`npm test -- --case ${row.id}\``);
    }
    return lines.join('\n') + '\n';
}

function runCTest(python, id, directory = 'output/qt-build', report = 'output/test-results', required = []) {
    const catalog = readCatalog(directory);
    const plan = select(catalog, id);
    fs.mkdirSync(report, { recursive: true });
    fs.writeFileSync(path.join(report, 'catalog.md'), markdown(catalog));
    const xml = path.resolve(report, 'ctest.xml');
    fs.rmSync(xml, { force: true });
    fs.rmSync(path.join(report, 'ctest.json'), { force: true });
    for (const capability of required) {
        if (!plan.some((row) => row.requires === capability)) {
            throw new Error('本次配置没有匹配的设备测试 ' + capability);
        }
    }
    const jobs = process.env.RHINE_TEST_JOBS ?? '2';
    if (!/^[1-9][0-9]?$/.test(jobs)) {
        throw new Error('RHINE_TEST_JOBS 应为 1 至 99 的整数');
    }
    const args = [
        '--parallel',
        jobs,
        '--test-dir',
        directory,
        '--output-on-failure',
        '--no-label-summary',
        '--no-tests=error',
        '--timeout',
        '180',
        '--output-junit',
        xml,
    ];
    if (id) {
        args.push('-R', '^' + plan[0].name.replaceAll('.', '\\.') + '$');
    }
    const run = spawnSync('ctest', args, { stdio: 'inherit' });
    const results = fs.existsSync(xml)
        ? JSON.parse(
              execFileSync(python, [path.join(__dirname, 'read-junit.py'), xml], {
                  encoding: 'utf8',
                  maxBuffer: 16777216,
              }),
          )
        : [];
    const rows = reconcile(plan, results, required);
    fs.writeFileSync(path.join(report, 'ctest.json'), JSON.stringify(rows, null, 2));
    const summary = summarize(rows, catalog.length) + (id ? '' : updateHistory(rows));
    console.log(summary);
    if (process.env.GITHUB_STEP_SUMMARY) {
        fs.appendFileSync(process.env.GITHUB_STEP_SUMMARY, summary);
    }
    if (run.error || run.status !== 0 || rows.some((row) => ['missing', 'failed'].includes(row.status))) {
        throw run.error ?? new Error('CTest 未通过，请查看测试报告');
    }
}

module.exports = { runCTest, select, reconcile, summarize };
