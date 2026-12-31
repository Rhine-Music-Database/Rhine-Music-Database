import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { execFileSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { test } from 'node:test';
import { setImmediate } from 'node:timers/promises';
import { runInNewContext } from 'node:vm';
import { fileURLToPath } from 'node:url';

// 运行与 WKWebView 相同的最终打包脚本。没有真实网络、账号、私钥或播放器。
const page = (() => {
    const directory = mkdtempSync(join(tmpdir(), 'rhine-web-page-'));
    try {
        const path = join(directory, 'player.html');
        execFileSync(process.execPath, ['build-page.mjs', path], {
            cwd: fileURLToPath(new URL('../', import.meta.url)),
        });
        return readFileSync(path, 'utf8');
    } finally {
        rmSync(directory, { recursive: true, force: true });
    }
})();
const script = page.match(/<script>([\s\S]+)<\/script>/)[1];
const origin = 'http://127.0.0.1:18769';
const encode = (value) => Buffer.from(JSON.stringify(value)).toString('base64url');

function fixture(authorized = false) {
    const now = 1800000000;
    let elapsed = 0;
    const timers = new Set();
    const messages = [];
    const calls = [];
    const listeners = {};
    const button = {};
    const cancel = {};
    const elements = { '#confirm': button, '#cancel': cancel };
    const document = { querySelector: (selector) => elements[selector] ?? {} };
    const sdk = {
        isAuthorized: authorized,
        addEventListener(name, fn) {
            listeners[name] = fn;
        },
        async authorize() {
            calls.push('authorize');
            this.isAuthorized = true;
            return 'private-user-token';
        },
        async unauthorize() {
            calls.push('unauthorize');
            this.isAuthorized = false;
        },
        api: {
            async music(path, params, config) {
                calls.push(path);
                config.fetchOptions.signal.throwIfAborted();
                assert.equal(path, '/v1/me/storefront');
                return { data: { data: [{ id: 'us', type: 'storefronts' }] } };
            },
        },
        async setQueue(options) {
            calls.push('setQueue');
            this.nowPlayingItem = { id: options.songs[0] };
            return { items: [this.nowPlayingItem] };
        },
        async play() {
            this.isPlaying = true;
            calls.push('play');
        },
        async stop() {
            calls.push('stop');
        },
        async clearQueue() {
            calls.push('clear');
        },
    };
    const token = [
        encode({ alg: 'ES256', kid: 'fixture' }),
        encode({ iss: 'fixture', origin: [origin], iat: now, exp: now + 3600 }),
        'unsigned',
    ].join('.');
    const window = {
        MusicKit: {
            PlaybackStates: { ended: 4 },
            async configure(config) {
                assert.equal(config.developerToken === token, true);
                calls.push('configure');
                return sdk;
            },
        },
        webkit: {
            messageHandlers: {
                rhineMusic: {
                    async postMessage(frame) {
                        messages.push(frame);
                        return true;
                    },
                },
            },
        },
    };
    runInNewContext(script, {
        window,
        document,
        location: { origin },
        Date: { now: () => now * 1000 + elapsed },
        URL,
        atob,
        AbortSignal,
        setTimeout(fn, delay) {
            const timer = { fn, delay };
            timers.add(timer);
            return timer;
        },
        clearTimeout(timer) {
            timers.delete(timer);
        },
        async fetch(path, options) {
            calls.push('developer');
            assert.equal(path, 'https://musickit.mikequ.top/api/musickit/token');
            assert.equal(options.method, 'POST');
            assert.equal(options.credentials, 'omit');
            assert.equal(options.cache, 'no-store');
            assert.equal(options.redirect, 'error');
            assert.equal(options.headers, undefined);
            assert.equal(options.body, undefined);
            return Response.json({ developerToken: token, expiresAt: now + 3600 });
        },
    });
    const bridge = window.rhineMusic;
    const run = (op, args = [], generation = 0) => bridge.execute({ op, args, generation });
    return {
        sdk,
        run,
        button,
        cancel,
        document,
        bridge,
        calls,
        timers,
        messages,
        listeners,
        advance(ms) {
            elapsed += ms;
        },
    };
}

test('最终页面的 CSP 校验包内脚本，不内置密钥和验证工具页面', () => {
    const hash = createHash('sha256').update(script).digest('base64');
    assert.ok(page.includes("'sha256-" + hash + "'"));
    assert.doesNotMatch(
        page,
        /BEGIN PRIVATE KEY|\.p8\b|process\.env|__HASH__|__CODE__|<textarea|type="password"/,
    );
    assert.ok(page.includes('https://js-cdn.music.apple.com/musickit/v3/musickit.js'));
});

test('登录直接授权，主页面不显示确认窗口，个人接口只确认一次', async () => {
    const { run, calls, button, messages } = fixture();
    const result = await run('loginBegin');
    assert.equal(button.onclick, undefined);
    assert.equal(result.value.authorized, true);
    const account = await run('account');
    assert.equal(account.value.authorized, true);
    assert.deepEqual(calls, ['developer', 'configure', 'authorize', '/v1/me/storefront']);
    assert.deepEqual(
        messages.map((event) => event.event),
        ['ready'],
    );
    assert.doesNotMatch(
        JSON.stringify([messages, result, account]),
        /private-user-token|developerToken|unsigned/,
    );
});

test('关闭官方窗口结束等待，停止播放和重复请求不打断首次授权', async () => {
    const { run, sdk, bridge, timers, calls, messages } = fixture();
    sdk.authorize = () => new Promise(() => calls.push('authorize'));
    assert.equal((await run('account')).error, 'AUTH');
    assert.deepEqual(calls, ['developer', 'configure']);
    const login = run('loginBegin');
    await setImmediate();
    assert.equal((await run('loginBegin')).error, 'CANCELLED');
    await run('control', ['stop', 0], 1);
    bridge.popupClosed();
    const close = [...timers].find((timer) => timer.delay === 1500);
    close.fn();
    assert.equal((await login).error, 'CANCELLED');
    assert.deepEqual(calls, ['developer', 'configure', 'authorize']);
    assert.equal(
        messages.some(({ event }) => event === 'show'),
        false,
    );
});

test('窗口关闭先于授权结果时接受成功，恢复时不再弹出授权窗口', async () => {
    const { run, sdk, bridge, timers, calls } = fixture();
    let complete;
    sdk.authorize = () =>
        new Promise((resolve) => {
            calls.push('authorize');
            complete = resolve;
        });
    const login = run('loginBegin');
    await setImmediate();
    bridge.popupClosed();
    sdk.isAuthorized = true;
    complete('private-user-token');
    assert.equal((await login).value.authorized, true);
    [...timers].find((timer) => timer.delay === 1500).fn();
    assert.equal((await run('loginBegin')).value.authorized, true);
    assert.deepEqual(calls, ['developer', 'configure', 'authorize']);
});

test('用模拟时钟检查到期前五分钟重载，活跃队列阻止重载，恢复授权无需再次点击', async () => {
    const { run, timers, messages, calls } = fixture(true);
    assert.equal((await run('account')).value.authorized, true);
    assert.equal(timers.size, 1);
    assert.equal([...timers][0].delay, 55 * 60 * 1000);
    assert.equal((await run('playback', ['123', 0, true, 0.6], 1)).value, true);
    assert.equal(timers.size, 0);
    await run('control', ['stop', 0], 2);
    assert.equal(timers.size, 1);
    await [...timers][0].fn();
    assert.deepEqual(
        messages.map((event) => event.event),
        ['ready', 'state', 'renew'],
    );
    assert.equal(calls.includes('authorize'), false);
});

test('连续播放跨过换新时刻时，到自然结束才通知宿主先重新配置再接收下一首', async () => {
    const { run, timers, messages, sdk, listeners, advance } = fixture(true);
    await run('account');
    await run('playback', ['123', 0, false, 0.5], 1);
    advance(56 * 60 * 1000);
    assert.equal(timers.size, 0);
    listeners.playbackStateDidChange();
    assert.equal(messages.at(-1).renew, undefined);
    sdk.isPlaying = false;
    sdk.playbackState = 4;
    listeners.playbackStateDidChange();
    assert.equal(messages.at(-1).state.ended, true);
    assert.equal(messages.at(-1).renew, true);
});

test('开发者令牌被拒绝仅安排换新，用户撤销才发出断开事件', async () => {
    const { run, sdk, calls, messages, listeners, timers } = fixture(true);
    assert.equal((await run('account')).value.authorized, true);
    sdk.api.music = async () => {
        throw Object.assign(new Error('sensitive'), { status: 401 });
    };
    assert.equal((await run('account')).error, 'DEVELOPER');
    assert.equal([...timers][0].delay, 1000);
    assert.equal(
        messages.some((event) => event.event === 'revoked'),
        false,
    );
    sdk.isAuthorized = false;
    listeners.authorizationStatusDidChange();
    assert.equal(messages.at(-1).event, 'revoked');
    assert.equal(calls.includes('unauthorize'), false);
    assert.doesNotMatch(JSON.stringify(messages), /sensitive|unsigned/);
});
