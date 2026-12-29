// 从当前平台实际生成的 CTest 注册表读取，保留同一程序的不同参数化场景。
const { execFileSync } = require('node:child_process');

function readCatalog(directory = 'output/qt-build') {
    const output = execFileSync('ctest', ['--test-dir', directory, '--show-only=json-v1'], {
        encoding: 'utf8',
        maxBuffer: 16 * 1024 * 1024,
    });
    const { tests } = JSON.parse(output);
    if (!tests.length) {
        throw new Error('CTest 未发现测试，请检查构建配置');
    }
    const seen = new Set();
    return tests.map(({ name, command, properties }) => {
        const props = Object.fromEntries(properties.map(({ name, value }) => [name, value]));
        const field = (key) =>
            props.LABELS?.find((label) => label.startsWith(key + ':'))?.slice(key.length + 1);
        const id = field('id');
        // 直接注册和自动发现的场景都在这里检查，编号只能作为追溯标签。
        const issueName = /(?:^|[_.])issue_?\d+(?:[_.]|$)/i;
        if (issueName.test(name) || issueName.test(id)) {
            throw new Error('测试名称和 ID 应描述业务功能 ' + name + ' ' + id);
        }
        if (
            !/^[a-zA-Z0-9_]+$/.test(name) ||
            !id ||
            !/^[a-z][a-z0-9_]*\.[a-z][a-z0-9_]*\.[a-z][a-z0-9_]*$/.test(id) ||
            id.split('.')[0] !== field('module') ||
            !field('title') ||
            !field('module') ||
            !field('layer') ||
            seen.has(id)
        ) {
            throw new Error('测试注册缺少元数据或 ID 冲突 ' + name);
        }
        seen.add(id);
        return {
            name,
            id,
            title: field('title'),
            module: field('module'),
            layer: field('layer'),
            requires: field('requires'),
            issue: field('issue'),
            disabled: Boolean(props.DISABLED),
            built: Boolean(command?.length),
        };
    });
}

function markdown(tests) {
    const lines = ['# Qt 自动化测试目录', '', '使用 `npm test -- --case <业务 ID>` 单独复现。'];
    let current;
    for (const test of tests.slice().sort((a, b) => a.id.localeCompare(b.id))) {
        if (current !== test.module) {
            current = test.module;
            lines.push(
                '',
                '## ' + current,
                '',
                '| 保护的行为 | 业务 ID | 层级 | 设备要求 | Issue | CTest |',
                '| --- | --- | --- | --- | --- | --- |',
            );
        }
        const issue = test.issue ? '#' + test.issue : '';
        const title = test.title.replaceAll('|', '\\|');
        lines.push(
            `| ${title} | \`${test.id}\` | ${test.layer} | ${test.requires ?? ''} | ${issue} | \`${test.name}\` |`,
        );
    }
    return lines.join('\n') + '\n';
}

if (require.main === module) {
    const tests = readCatalog();
    if (process.argv.includes('--markdown')) {
        process.stdout.write(markdown(tests));
    } else if (process.argv.includes('--json')) {
        console.log(JSON.stringify(tests, null, 2));
    } else {
        for (const test of tests) {
            const status = [test.disabled && '已禁用', !test.built && '缺少程序'].filter(Boolean);
            console.log(
                [
                    test.id,
                    test.title,
                    test.layer,
                    test.name,
                    test.requires,
                    test.issue && '#' + test.issue,
                    ...status,
                ]
                    .filter(Boolean)
                    .join('  '),
            );
        }
        console.log('CTest 注册总数', tests.length);
    }
}

module.exports = { readCatalog, markdown };
