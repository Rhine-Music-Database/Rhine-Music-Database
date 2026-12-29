const fs = require('node:fs');
const path = require('node:path');
const { spawnSync } = require('node:child_process');

function discover(root = '.') {
    const tests = [];
    const hardware = [];
    for (const file of fs.readdirSync(path.join(root, 'scripts')).sort()) {
        if (!/^(?:test-.+|.+-regression)\.cjs$/.test(file)) {
            continue;
        }
        const script = 'scripts/' + file;
        const header = fs
            .readFileSync(path.join(root, script), 'utf8')
            .split(/\r?\n/, 2)
            .find((line) => line.startsWith('// @requires '));
        if (header) {
            hardware.push({ script, requires: header.slice('// @requires '.length) });
        } else {
            tests.push(script);
        }
    }
    for (const file of fs.readdirSync(path.join(root, 'Qt/tests')).sort()) {
        if (file.endsWith('.test.cjs')) {
            tests.push('Qt/tests/' + file);
        }
    }
    if (!tests.length) {
        throw new Error('未发现 Node 测试');
    }
    return { tests, hardware };
}

function execute(command, args) {
    const result = spawnSync(command, args, { stdio: 'inherit' });
    if (result.error || result.status !== 0) {
        throw result.error ?? new Error(`${command} exited with ${result.signal ?? result.status}`);
    }
}

// 各阶段独立完成，最后统一决定门禁。只持久化受控描述，不记录环境变量和命令参数。
function runStages(stages, report = 'output/test-results/stages.json', publish = true) {
    const rows = [];
    for (const { title, run, skip } of stages) {
        const start = performance.now();
        let status = skip ? 'skipped' : 'passed';
        if (publish) {
            console.log('▶', title, skip ?? '');
        }
        if (!skip) {
            try {
                run();
            } catch (error) {
                if (publish) {
                    console.error(title, error);
                }
                status = 'failed';
            }
        }
        rows.push({ title, status, seconds: (performance.now() - start) / 1000, reason: skip });
    }
    fs.mkdirSync(path.dirname(report), { recursive: true });
    fs.writeFileSync(report, JSON.stringify(rows, null, 2));
    const lines = rows.map(
        ({ title, status, seconds, reason }) =>
            `- **${status}** ${title} · ${seconds.toFixed(2)}s ${reason ?? ''}`,
    );
    const summary = '### 测试阶段\n\n' + lines.join('\n') + '\n';
    if (publish) {
        console.log(summary);
    }
    if (publish && process.env.GITHUB_STEP_SUMMARY) {
        fs.appendFileSync(process.env.GITHUB_STEP_SUMMARY, summary);
    }
    if (rows.some((row) => row.status === 'failed')) {
        throw new Error('存在未通过的测试阶段');
    }
}

module.exports = { discover, execute, runStages };
