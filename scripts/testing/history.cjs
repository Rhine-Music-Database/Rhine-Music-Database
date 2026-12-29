const fs = require('node:fs');
const path = require('node:path');

function median(samples) {
    const values = samples.slice().sort((a, b) => a - b);
    const middle = Math.floor(values.length / 2);
    return (values[middle] + values[values.length - 1 - middle]) / 2;
}

// 历史仅用于诊断，不允许旧结果决定本次是否执行或是否通过。
function updateHistory(rows, directory = 'output/test-history') {
    const file = path.join(directory, process.platform + '-' + process.arch + '.json');
    let previous = {};
    if (fs.existsSync(file)) {
        try {
            previous = JSON.parse(fs.readFileSync(file, 'utf8'));
        } catch (error) {
            console.warn('无法读取历史，重新记录', error.message);
        }
    }
    const history = {};
    const lines = ['### 近期测试表现', ''];
    for (const row of rows) {
        const prior = previous?.[row.id];
        const recent = Array.isArray(prior) ? prior.slice(-19).filter((item) => item?.status) : [];
        const { status, seconds, nanoseconds } = row;
        const entry = { status, seconds, nanoseconds, revision: process.env.GITHUB_SHA };
        history[row.id] = [...recent, entry];
        const completed = history[row.id].filter((item) => ['passed', 'failed'].includes(item.status));
        const failures = completed.filter((item) => item.status === 'failed');
        if (failures.length && failures.length < completed.length) {
            lines.push(`- ${row.title} · 近 ${completed.length} 次执行失败 ${failures.length} 次`);
        }
        if (status !== 'passed' || !nanoseconds) {
            continue;
        }
        const samples = recent
            .filter(
                (item) =>
                    item.status === 'passed' && Number.isFinite(item.nanoseconds) && item.nanoseconds > 0,
            )
            .map((item) => item.nanoseconds);
        const reference = samples.length ? `，历史中位数 ${median(samples)} ns` : '';
        lines.push(`- ${row.title} · ${nanoseconds} ns${reference}`);
    }
    const slow = rows
        .filter((row) => row.seconds > 0)
        .sort((a, b) => b.seconds - a.seconds)
        .slice(0, 5);
    lines.push('', '耗时最长的测试', '');
    for (const row of slow) {
        lines.push(`- ${row.title} · ${row.seconds.toFixed(2)}s`);
    }
    fs.mkdirSync(directory, { recursive: true });
    fs.writeFileSync(file, JSON.stringify(history));
    return lines.join('\n') + '\n';
}

module.exports = { updateHistory };
