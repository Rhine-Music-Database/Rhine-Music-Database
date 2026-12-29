const assert = require('node:assert/strict');
const path = require('node:path');
const fs = require('node:fs');
const { spawn } = require('node:child_process');
const { createInterface } = require('node:readline');
const { bridgeRuntime } = require('./fixtures/bridge-runtime.cjs');
const { normalizeLyrics } = require('../../MusicBridge/lyrics-format.cjs');
const models = require('../../MusicBridge/plugins/sdk/models.cjs');

const TAIL = '\n[02:00.00]尾';
const TIMESTAMP_TAG = /<\d+:\d+(?:[.:]\d+)?>/;

function bridgeTarget() {
    const sourceWorker = process.env.RHINE_LOCAL_LYRICS_WORKER;
    if (sourceWorker) {
        const worker = path.resolve(sourceWorker);
        if (!fs.existsSync(worker)) {
            throw new Error('Missing source worker: ' + worker);
        }
        const runtime = process.env.RHINE_NODE_BINARY ? path.resolve(process.env.RHINE_NODE_BINARY) : process.execPath;
        if (!fs.existsSync(runtime)) {
            throw new Error('Missing source-test Node runtime: ' + runtime);
        }
        return { runtime, worker, bridge: path.dirname(worker) };
    }
    const { bridge, runtime } = bridgeRuntime();
    return { runtime, worker: path.join(bridge, 'worker.cjs'), bridge };
}

function runRequests(requests) {
    const target = bridgeTarget();
    return new Promise((resolve, reject) => {
        const child = spawn(target.runtime, [target.worker], {
            cwd: target.bridge,
            stdio: ['pipe', 'pipe', 'pipe'],
        });
        let errors = '';
        let timedOut = false;
        let settled = false;
        const responses = new Map();
        const finish = (error) => {
            if (settled) {
                return;
            }
            settled = true;
            clearTimeout(timeout);
            if (error) {
                reject(error);
            } else {
                resolve({ responses, target, errors });
            }
        };
        const timeout = setTimeout(() => {
            timedOut = true;
            child.kill();
        }, 30000);
        child.stderr.on('data', (chunk) => {
            errors += chunk;
        });
        child.on('error', finish);
        child.stdin.on('error', finish);
        child.on('close', (code, signal) => {
            if (timedOut) {
                finish(new Error(`Enhanced lyrics worker timed out (${code ?? signal}): ${errors}`));
            } else if (code !== 0) {
                finish(new Error(`Enhanced lyrics worker failed (${code ?? signal}): ${errors}`));
            } else if (responses.size !== requests.length) {
                finish(new Error(`Enhanced lyrics worker returned ${responses.size}/${requests.length} responses: ${errors}`));
            } else {
                finish();
            }
        });
        createInterface({ input: child.stdout }).on('line', (line) => {
            try {
                const response = JSON.parse(line);
                responses.set(response.id, response.body);
                if (responses.size === requests.length) {
                    child.stdin.end();
                }
            } catch (error) {
                child.kill();
                finish(new Error('Enhanced lyrics worker returned invalid JSON: ' + error.message));
            }
        });
        for (const request of requests) {
            child.stdin.write(
                JSON.stringify({
                    id: request.id,
                    route: '/local/lyrics',
                    params: { content: request.content },
                    cookies: {},
                }) + '\n',
            );
        }
    });
}

const failures = [];
let checks = 0;
function expect(label, check) {
    ++checks;
    try {
        check();
        console.log('PASS:', label);
    } catch (error) {
        failures.push({ label, error });
        console.log('FAIL:', label);
    }
}

function documentFor(responses, id) {
    const body = responses.get(id);
    assert.ok(body, `${id}: worker returned no response`);
    assert.equal(body.code, 200, `${id}: expected code 200, got ${body.code}: ${body.message}`);
    assert.ok(body.document && typeof body.document === 'object', `${id}: missing lyrics document`);
    assert.equal(body.document.source, 'local', `${id}: local route must label the document source`);
    models.checks.lyrics(body.document, `${id}.document`);
    return body.document;
}

function noTimingTags(value, label) {
    const match = TIMESTAMP_TAG.exec(String(value ?? ''));
    assert.equal(match, null, `${label}: raw enhanced timestamp leaked: ${match?.[0]}`);
}

function assertEnhancedLine(line, expected) {
    assert.equal(line.startMs, expected.startMs, 'line startMs');
    assert.equal(line.text, expected.text, 'visible line text');
    noTimingTags(line.text, 'line.text');
    assert.ok(Array.isArray(line.words), 'enhanced line must expose a words array');
    assert.deepEqual(
        line.words.map((word) => word.startMs),
        expected.starts,
        'word startMs',
    );
    assert.deepEqual(
        line.words.map((word) => word.endMs),
        expected.ends,
        'word endMs',
    );
    if (expected.texts) {
        assert.deepEqual(
            line.words.map((word) => word.text),
            expected.texts,
            'word text',
        );
    }
    for (const word of line.words) {
        assert.ok(typeof word.text === 'string' && word.text.length > 0, 'word text must be non-empty');
        noTimingTags(word.text, 'word.text');
    }
    assert.equal(line.words.map((word) => word.text).join(''), line.text, 'words must concatenate to the visible line');
}

function assertTail(lines, index) {
    assert.equal(lines[index].startMs, 120000, 'tail line startMs');
    assert.equal(lines[index].text, '尾', 'tail line text');
    assert.equal((lines[index].words ?? []).length, 0, 'ordinary tail line must not invent words');
}

const enhanced = {
    screenshot:
        '[01:10.10]<01:10.10>太<01:11.88>多<01:13.13>疑<01:13.55>问<01:14.00>' + TAIL,
    'decimal-precision': '[00:01.12]<00:01.120>春<00:02.345>夏<00:03.50>' + TAIL,
    'colon-fraction': '[00:01:50]<00:01:50>甲<00:02:25>乙<00:02:50>' + TAIL,
    'spaced-english': '[00:10.00]<00:10.00>Hello <00:10.50>wide <00:11.00>world<00:11.75>' + TAIL,
    'leading-plain-text': '[00:05.00]前奏<00:05.50>歌词<00:06.25>正文<00:07.00>' + TAIL,
    'empty-segments': '[00:01.00]<00:01.00>甲<00:02.00><00:02.50>乙<00:03.00>' + TAIL,
    'literal-angle': '[00:01.00]<00:01.00>空<>白<00:02.50>印<00:03.00>' + TAIL,
    'html-entities':
        '[00:01.00]&lt;00:01.00&gt;你&lt;00:02.50&gt;好&lt;00:03.00&gt;' + TAIL,
    translation:
        '[00:01.00]<00:01.00>你好<00:02.00>世界<00:03.00>【Hello world】' + TAIL,
    'multi-timestamp':
        '[00:01.00][00:05.00]<00:01.00>重<00:01.50>复<00:02.00>' + TAIL,
};

const compatibility = {
    'ordinary-timed': '[00:01.00]第一句\n[00:03.50]第二句',
    'ordinary-literal-angle': '[00:01.00]A<>B\n[00:02.00]C<>D',
    'plain-text': '本地纯文本歌词',
    'single-enhanced': '[00:01.00]<00:01.00>只有<00:02.00>一句',
    'same-timestamp-enhanced':
        '[00:01.00]<00:01.00>甲<00:02.00>一\n[00:01.00]<00:02.00>乙<00:03.00>',
};

const abnormal = {
    'out-of-order-words': '[00:03.00]<00:03.00>后<00:01.00>前<00:04.00>' + TAIL,
    'malformed-tags': '[00:01.00]<00:ab>原<:>样<00:02.00>' + TAIL,
    'out-of-range-numbers': '[00:01.00]<00:99.99>甲<00:100.00>乙<99:99.999>' + TAIL,
};
// 一行同时带 STAMP_COUNT 个行首时间戳和 STAMP_COUNT 个逐词标签；无上限时展开后约 225 万个词。
const STAMP_COUNT = 1500;
const MAX_EXPANDED_WORDS = 50000;
const fanOutContent =
    Array.from({ length: STAMP_COUNT }, (_, index) => {
        const minute = String(Math.floor(index / 60)).padStart(2, '0');
        const second = String(index % 60).padStart(2, '0');
        return `[${minute}:${second}.00]`;
    }).join('') +
    Array.from({ length: STAMP_COUNT }, (_, index) => `<00:${String(index % 60).padStart(2, '0')}.00>字`).join('') +
    '\n[99:00.00]尾';
const overlongDigits = '9'.repeat(512);
const overlongLabel = `[00:01.00]前<${overlongDigits}:00>后\n[00:02.00]尾`;

async function main() {
    const requests = [];
    for (const [id, content] of Object.entries({ ...enhanced, ...compatibility })) {
        requests.push({ id, content });
    }
    for (const [name, content] of Object.entries(abnormal)) {
        requests.push({ id: `${name}#a`, content }, { id: `${name}#b`, content });
    }
    requests.push({ id: 'overlong-label', content: overlongLabel });
    requests.push({ id: 'fan-out', content: fanOutContent });
    const { responses, target, errors } = await runRequests(requests);
    console.log('Enhanced lyrics worker:', target.worker, 'runtime:', target.runtime);
    if (errors) {
        console.log('Worker stderr:', errors.trim());
    }

    expect('F1 screenshot-style enhanced LRC hides every raw timestamp', () => {
        const doc = documentFor(responses, 'screenshot');
        assert.equal(doc.lines.length, 2);
        assertEnhancedLine(doc.lines[0], {
            startMs: 70100,
            text: '太多疑问',
            texts: ['太', '多', '疑', '问'],
            starts: [70100, 71880, 73130, 73550],
            ends: [71880, 73130, 73550, 74000],
        });
    });
    expect('F2 document timing is word when enhanced words exist; ordinary line keeps line timing', () => {
        const doc = documentFor(responses, 'screenshot');
        assert.equal(doc.timing, 'word');
        assertTail(doc.lines, 1);
    });
    expect('F4 two- and three-digit fractional timestamps map to milliseconds', () => {
        const doc = documentFor(responses, 'decimal-precision');
        assert.equal(doc.timing, 'word');
        assertEnhancedLine(doc.lines[0], {
            startMs: 1120,
            text: '春夏',
            texts: ['春', '夏'],
            starts: [1120, 2345],
            ends: [2345, 3500],
        });
        assertTail(doc.lines, 1);
    });
    expect('F4 colon-fraction timestamps remain supported for lines and words', () => {
        const doc = documentFor(responses, 'colon-fraction');
        assert.equal(doc.timing, 'word');
        assertEnhancedLine(doc.lines[0], {
            startMs: 1500,
            text: '甲乙',
            texts: ['甲', '乙'],
            starts: [1500, 2250],
            ends: [2250, 2500],
        });
        assertTail(doc.lines, 1);
    });
    expect('F4 spaced English keeps readable spaces and word-consistent visible text', () => {
        const doc = documentFor(responses, 'spaced-english');
        assert.equal(doc.timing, 'word');
        assertEnhancedLine(doc.lines[0], {
            startMs: 10000,
            text: 'Hello wide world',
            starts: [10000, 10500, 11000],
            ends: [10500, 11000, 11750],
        });
        assert.equal(doc.lines[0].words[0].text.trim(), 'Hello');
        assert.equal(doc.lines[0].words[1].text.trim(), 'wide');
        assert.equal(doc.lines[0].words[2].text.trim(), 'world');
        assertTail(doc.lines, 1);
    });
    expect('F4 ordinary prefix before the first word tag starts at the line timestamp', () => {
        const doc = documentFor(responses, 'leading-plain-text');
        assert.equal(doc.timing, 'word');
        assertEnhancedLine(doc.lines[0], {
            startMs: 5000,
            text: '前奏歌词正文',
            texts: ['前奏', '歌词', '正文'],
            starts: [5000, 5500, 6250],
            ends: [5500, 6250, 7000],
        });
        assertTail(doc.lines, 1);
    });
    expect('F4 consecutive and empty word segments never become empty words', () => {
        const doc = documentFor(responses, 'empty-segments');
        assert.equal(doc.timing, 'word');
        assertEnhancedLine(doc.lines[0], {
            startMs: 1000,
            text: '甲乙',
            texts: ['甲', '乙'],
            starts: [1000, 2500],
            ends: [2000, 3000],
        });
        assertTail(doc.lines, 1);
    });
    expect('F4 literal <> inside enhanced text stays visible and is not a word', () => {
        const doc = documentFor(responses, 'literal-angle');
        assert.equal(doc.timing, 'word');
        assertEnhancedLine(doc.lines[0], {
            startMs: 1000,
            text: '空<>白印',
            texts: ['空<>白', '印'],
            starts: [1000, 2500],
            ends: [2500, 3000],
        });
        assertTail(doc.lines, 1);
    });
    expect('F4 HTML entities decode before enhanced word tags are parsed', () => {
        const doc = documentFor(responses, 'html-entities');
        assert.equal(doc.timing, 'word');
        assertEnhancedLine(doc.lines[0], {
            startMs: 1000,
            text: '你好',
            texts: ['你', '好'],
            starts: [1000, 2500],
            ends: [2500, 3000],
        });
        assertTail(doc.lines, 1);
    });
    expect('F4 inline translation coexists with enhanced tags without leaking into words', () => {
        const doc = documentFor(responses, 'translation');
        assert.equal(doc.timing, 'word');
        assertEnhancedLine(doc.lines[0], {
            startMs: 1000,
            text: '你好世界',
            texts: ['你好', '世界'],
            starts: [1000, 2000],
            ends: [2000, 3000],
        });
        assert.equal(doc.lines[0].translation, 'Hello world');
        noTimingTags(doc.lines[0].translation, 'translation');
        assertTail(doc.lines, 1);
    });
    expect('F4 repeated line timestamps duplicate clean lines and shift each word timeline', () => {
        const doc = documentFor(responses, 'multi-timestamp');
        assert.equal(doc.timing, 'word');
        assert.equal(doc.lines.length, 3);
        assertEnhancedLine(doc.lines[0], {
            startMs: 1000,
            text: '重复',
            texts: ['重', '复'],
            starts: [1000, 1500],
            ends: [1500, 2000],
        });
        assertEnhancedLine(doc.lines[1], {
            startMs: 5000,
            text: '重复',
            texts: ['重', '复'],
            starts: [5000, 5500],
            ends: [5500, 6000],
        });
        assertTail(doc.lines, 2);
    });

    expect('F3/R1 ordinary timed LRC remains line-timed with the same text and empty words', () => {
        const doc = documentFor(responses, 'ordinary-timed');
        assert.equal(doc.timing, 'line');
        assert.deepEqual(
            doc.lines.map((line) => line.startMs),
            [1000, 3500],
        );
        assert.deepEqual(
            doc.lines.map((line) => line.text),
            ['第一句', '第二句'],
        );
        assert.deepEqual(
            doc.lines.map((line) => (line.words ?? []).length),
            [0, 0],
        );
        assert.equal(doc.plainText, '');
    });
    expect('F3 ordinary timed text keeps literal <> without treating it as timing', () => {
        const doc = documentFor(responses, 'ordinary-literal-angle');
        assert.equal(doc.timing, 'line');
        assert.deepEqual(
            doc.lines.map((line) => line.text),
            ['A<>B', 'C<>D'],
        );
        assert.deepEqual(
            doc.lines.map((line) => (line.words ?? []).length),
            [0, 0],
        );
    });
    expect('F3 untimed plain text stays none-timed with unchanged plainText', () => {
        const doc = documentFor(responses, 'plain-text');
        assert.equal(doc.timing, 'none');
        assert.deepEqual(doc.lines, []);
        assert.equal(doc.plainText, '本地纯文本歌词');
    });
    expect('F3 single enhanced line falls back to plainText without raw timing tags', () => {
        const doc = documentFor(responses, 'single-enhanced');
        assert.equal(doc.timing, 'none');
        assert.deepEqual(doc.lines, []);
        assert.equal(doc.plainText, '只有一句');
        noTimingTags(doc.plainText, 'plainText');
    });
    expect('F3 same-timestamp enhanced rows fall back to clean plainText without raw timing tags', () => {
        const doc = documentFor(responses, 'same-timestamp-enhanced');
        assert.equal(doc.timing, 'none');
        assert.deepEqual(doc.lines, []);
        noTimingTags(doc.plainText, 'plainText');
        assert.match(doc.plainText, /甲一/);
        assert.match(doc.plainText, /乙/);
        assert.doesNotMatch(doc.plainText, /\[00:01\.00\]/);
    });
    expect('R1 built-in siren ordinary LRC through the shared normalizer stays line-timed', () => {
        const result = normalizeLyrics('siren', { lrc: { lyric: compatibility['ordinary-timed'] } });
        assert.equal(result.code, 200);
        assert.equal(result.document.source, 'siren');
        models.checks.lyrics(result.document, 'siren.document');
        assert.equal(result.document.timing, 'line');
        assert.deepEqual(
            result.document.lines.map((line) => [line.startMs, line.text, (line.words ?? []).length]),
            [
                [1000, '第一句', 0],
                [3500, '第二句', 0],
            ],
        );
    });
    expect('R1 SDK lyric schema accepts timing=word with non-empty words and endMs', () => {
        models.checks.lyrics(
            {
                version: 1,
                source: 'local',
                timing: 'word',
                offsetMs: 0,
                lines: [
                    {
                        startMs: 0,
                        text: '甲',
                        translation: '',
                        words: [{ startMs: 0, endMs: 120, text: '甲' }],
                    },
                ],
                plainText: '',
            },
            'word-timing-document',
        );
    });

    for (const [name, content] of Object.entries(abnormal)) {
        expect(`F4 ${name}: abnormal timing input stays deterministic and schema-valid`, () => {
            const first = responses.get(`${name}#a`);
            const second = responses.get(`${name}#b`);
            assert.ok(first && second, `${name}: missing worker response`);
            assert.equal(first.code, 200, `${name}: unexpected code ${first.code}: ${first.message}`);
            assert.ok(first.document, `${name}: missing document`);
            models.checks.lyrics(first.document, `${name}.document`);
            assert.deepEqual(first, second, `${name}: repeated request changed output`);
        });
    }
    expect('F4 out-of-order word tags preserve textual order with a clean line', () => {
        const doc = documentFor(responses, 'out-of-order-words#a');
        assert.equal(doc.lines[0].text, '后前');
        assert.ok(Array.isArray(doc.lines[0].words) && doc.lines[0].words.length > 0);
        assert.equal(doc.lines[0].words.map((word) => word.text).join(''), '后前');
    });
    expect('F4 overlong numeric label is literal text, not a timing tag or crash', () => {
        const doc = documentFor(responses, 'overlong-label');
        assert.equal(doc.timing, 'line');
        assert.equal(doc.lines.length, 2);
        assert.equal(doc.lines[0].startMs, 1000);
        assert.equal((doc.lines[0].words ?? []).length, 0);
        assert.ok(doc.lines[0].text.startsWith(`前<${overlongDigits}:00>`));
        assert.ok(doc.lines[0].text.endsWith(':00>后'));
        assert.equal(doc.lines[1].text, '尾');
    });

    expect('F5 multi-timestamp fan-out keeps total words bounded and every visible line clean', () => {
        const doc = documentFor(responses, 'fan-out');
        const rows = doc.lines.filter((line) => line.text !== '尾');
        assert.equal(rows.length, STAMP_COUNT, 'every timestamp still produces a line');
        const total = doc.lines.reduce((sum, line) => sum + (line.words ?? []).length, 0);
        assert.ok(total <= MAX_EXPANDED_WORDS, `expanded words ${total} exceed ${MAX_EXPANDED_WORDS}`);
        assert.ok(total > 0, 'lines inside the budget keep their word timing');
        assert.equal(doc.timing, 'word');
        for (const line of rows) {
            assert.equal(line.text, '字'.repeat(STAMP_COUNT), 'line text stays complete after the budget is spent');
            noTimingTags(line.text, 'fan-out line.text');
        }
        assert.ok(
            rows.some((line) => (line.words ?? []).length === 0),
            'lines past the budget fall back to line timing',
        );
        assert.ok(JSON.stringify(doc).length < 20 * 1024 * 1024, 'serialized document stays small');
    });

    console.log(`Enhanced local lyrics IPC: ${checks - failures.length}/${checks} checks passed, ${failures.length} failed`);
    if (failures.length) {
        for (const failure of failures) {
            console.error(`\n--- ${failure.label} ---\n${failure.error.stack || failure.error.message}`);
        }
        process.exitCode = 1;
    }
}

main().catch((error) => {
    console.error(error);
    process.exitCode = 1;
});
