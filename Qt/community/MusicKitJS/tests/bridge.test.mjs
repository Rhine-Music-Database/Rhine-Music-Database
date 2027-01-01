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

function fixture(
    authorized = false,
    { store, ttl = 3600, offset = 0, configureFailure, configuring, webview2 } = {},
) {
    const now = 1800000000 + offset;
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
        async pause() {
            this.isPlaying = false;
            calls.push('pause');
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
        encode({ iss: 'fixture', origin: [origin], iat: now, exp: now + ttl }),
        'unsigned',
    ].join('.');
    const window = {
        chrome: { webview: webview2 },
        localStorage: store,
        MusicKit: {
            PlaybackStates: { ended: 4 },
            async configure(config) {
                assert.ok(config.developerToken.endsWith('.unsigned'));
                assert.ok(config.developerToken === token || store?.values().includes(config.developerToken));
                calls.push('configure');
                if (configuring) await configuring;
                if (configureFailure) {
                    throw { code: configureFailure };
                }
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
            assert.deepEqual(
                Object.keys(options.headers ?? {}).filter((name) => name !== 'Accept'),
                [],
            );
            assert.equal(options.body, undefined);
            return Response.json({ developerToken: token, expiresAt: now + ttl });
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

test('Windows 宿主走 WebView2 消息通道，复用授权、播放与撤销逻辑', async () => {
    const frames = [];
    let receive;
    const webview2 = {
        addEventListener(event, listener) {
            assert.equal(event, 'message');
            receive = listener;
        },
        postMessage(message) {
            frames.push(JSON.parse(JSON.stringify(message)));
        },
    };
    const service = fixture(false, { webview2 });
    assert.deepEqual(frames.shift(), { v: 1, event: 'ready' });
    const command = (id, op, args = []) => receive({ data: { v: 1, id, op, args, generation: 3 } });
    await receive({ data: { id: 9, op: 'loginBegin', args: [] } });
    assert.equal(frames.length, 0);
    await command(1, 'loginBegin');
    await command(2, 'account');
    for (const id of [1, 2]) {
        assert.deepEqual(frames.shift(), {
            v: 1,
            event: 'reply',
            id,
            result: { value: { authorized: true } },
        });
    }
    await command(3, 'playback', ['123', 0, false, 0.5]);
    assert.ok(frames.some((frame) => frame.event === 'state' && frame.generation === 3));
    assert.equal(frames.at(-1).result.value, true);
    await command(4, 'logout');
    assert.equal(frames.at(-1).result.value, true);
    assert.ok(service.calls.includes('unauthorize'));
    assert.equal(service.messages.length, 0);
    assert.doesNotMatch(JSON.stringify(frames), /private-user-token|unsigned/);
});

function profileStore() {
    const data = new Map();
    return {
        getItem: (key) => data.get(key) ?? null,
        setItem: (key, value) => data.set(key, value),
        removeItem: (key) => data.delete(key),
        values: () => [...data.values()],
    };
}

test('同一档案重启和切源后复用有效开发者令牌，三天到期前换新且不请求再次登录', async () => {
    const store = profileStore();
    const ttl = 3 * 24 * 3600;
    const first = fixture(false, { store, ttl });
    assert.equal((await first.run('loginBegin')).value?.authorized, true);
    assert.equal((await first.run('account')).value?.authorized, true);
    assert.equal([...first.timers][0].delay, (ttl - 300) * 1000);
    assert.doesNotMatch(JSON.stringify(store.values()), /private-user-token/);
    for (const offset of [10, 3601, ttl - 301, ttl - 300, ttl + 1]) {
        const restored = fixture(true, { store, offset, ttl });
        assert.equal((await restored.run('account')).value?.authorized, true);
        assert.equal(restored.calls.includes('developer'), offset === ttl - 300);
        assert.equal(restored.calls.includes('authorize'), false);
        assert.equal(restored.calls.includes('unauthorize'), false);
    }
    const another = fixture(true, { store: profileStore(), ttl });
    await another.run('account');
    assert.equal(another.calls.includes('developer'), true);
});

test('旧版一小时签发仍可用，签发成功后重启不重复取令牌', async () => {
    const store = profileStore();
    const first = fixture(true, { store });
    assert.equal((await first.run('account')).value.authorized, true);
    const restarted = fixture(true, { store, offset: 10 });
    assert.equal((await restarted.run('account')).value.authorized, true);
    assert.deepEqual(restarted.calls, ['configure', '/v1/me/storefront']);
});

test('档案恢复等待 SDK 状态就绪，未就绪时保留档案，全程不调用授权窗口', async () => {
    for (const available of [false, true]) {
        const { bridge, sdk, calls, timers, messages } = fixture();
        const pending = bridge.execute({ op: 'account', restore: true });
        await setImmediate();
        sdk.isAuthorized = available;
        const waiting = [...timers].find(({ delay }) => delay === 1200);
        assert.ok(waiting);
        timers.delete(waiting);
        waiting.fn();
        const result = await pending;
        if (available) {
            assert.equal(result.value.authorized, true);
        } else {
            assert.equal(result.error, 'SESSION');
            // 只有重载才可能恢复的 SDK 也要获得机会，重载不得撤销授权或删除有效开发者令牌。
            const renewal = [...timers].find(({ delay }) => delay === 1000);
            assert.ok(renewal);
            await renewal.fn();
            assert.equal(messages.at(-1).event, 'renew');
            sdk.isAuthorized = true;
            assert.equal((await bridge.execute({ op: 'account', restore: true })).value.authorized, true);
        }
        assert.deepEqual(calls, ['developer', 'configure', '/v1/me/storefront']);
        assert.equal(
            messages.some(({ event }) => event === 'revoked'),
            false,
        );
    }
});

test('SDK 初始化暂时断网不丢弃仍有效的开发者令牌', async () => {
    const store = profileStore();
    await fixture(true, { store }).run('account');
    const interrupted = fixture(true, { store, offset: 1, configureFailure: 'REQUEST_ERROR' });
    assert.equal((await interrupted.run('account')).error, 'NETWORK');
    const next = fixture(true, { store, offset: 2 });
    assert.equal((await next.run('account')).value.authorized, true);
    assert.deepEqual(next.calls, ['configure', '/v1/me/storefront']);
});

test('损坏的缓存只重新签发一次，过长的开发者令牌不进入 SDK', async () => {
    const store = profileStore();
    store.setItem('rhine.musickit.developer.v1', 'invalid');
    const next = fixture(true, { store });
    assert.equal((await next.run('account')).value.authorized, true);
    assert.deepEqual(next.calls, ['developer', 'configure', '/v1/me/storefront']);
    const invalid = fixture(true, { ttl: 3 * 24 * 3600 + 1 });
    assert.equal((await invalid.run('account')).error, 'NETWORK');
    assert.deepEqual(invalid.calls, ['developer']);
});

test('商店信息不完整属于响应错误，不能触发撤销授权或清空资料库', async () => {
    const { run, sdk, messages, calls } = fixture(true);
    const read = sdk.api.music;
    sdk.api.music = async () => ({ data: { data: [] } });
    assert.equal((await run('account')).error, 'INVALID_RESPONSE');
    assert.equal(
        messages.some(({ event }) => event === 'revoked'),
        false,
    );
    sdk.api.music = read;
    assert.equal((await run('account')).value.authorized, true);
    assert.equal(calls.includes('authorize'), false);
});

test('账号检查时 SDK 包装的 401 只淘汰当前开发者令牌，下一次配置无需授权', async () => {
    const store = profileStore();
    const { run, sdk, messages } = fixture(true, { store });
    await run('account');
    sdk.api.music = async () => {
        throw { code: 'REQUEST_ERROR', cause: { response: { status: 401 } } };
    };
    assert.equal((await run('account')).error, 'DEVELOPER');
    assert.equal(
        messages.some(({ event }) => event === 'revoked'),
        false,
    );
    const next = fixture(true, { store, offset: 4 });
    assert.equal((await next.run('account')).value.authorized, true);
    assert.deepEqual(next.calls, ['developer', 'configure', '/v1/me/storefront']);
});

test('无法使用网站存储时保持内存会话，显式断开会清理本地开发者令牌', async () => {
    const blocked = new Proxy(
        {},
        {
            get() {
                throw new Error('blocked');
            },
        },
    );
    assert.equal((await fixture(true, { store: blocked }).run('account')).value.authorized, true);
    const store = profileStore();
    const { run, calls } = fixture(true, { store });
    await run('account');
    assert.equal(store.values().length, 1);
    assert.equal((await run('logout')).value, true);
    assert.deepEqual(store.values(), []);
    assert.equal(calls.filter((op) => op === 'unauthorize').length, 1);
});

test('续期重载后立即断开，等待正在初始化的 SDK 并清除迟到的签发结果', async () => {
    const store = profileStore();
    const { bridge, calls, sdk, timers } = fixture(true, { store });
    const stop = bridge.execute({ op: 'control', args: ['stop', 0], generation: 3, restore: true });
    const logout = bridge.execute({ op: 'logout', args: [], generation: 3, restore: true });
    await stop;
    assert.equal((await logout).value, true);
    assert.deepEqual(calls, ['developer', 'configure', 'unauthorize']);
    assert.equal(sdk.isAuthorized, false);
    assert.deepEqual(store.values(), []);
    assert.equal(timers.size, 0);
});

test('SDK 配置悬挂时立即清除凭证，在宿主强制退出前交还网站清理', async () => {
    const store = profileStore();
    const configuring = Promise.withResolvers();
    const { run, timers } = fixture(true, { store, configuring: configuring.promise });
    const stop = run('control', ['stop', 0], 7);
    await setImmediate();
    assert.equal(store.values().length, 1);
    const logout = run('logout');
    assert.deepEqual(store.values(), []);
    const deadline = [...timers].find(({ delay }) => delay > 0 && delay < 5000);
    assert.ok(deadline);
    deadline.fn();
    assert.equal((await logout).value, true);
    configuring.resolve();
    await stop;
    assert.deepEqual(store.values(), []);
    assert.equal(timers.size, 0);
});

test('SDK 包装的异步 401 同样淘汰开发者凭证，不能清除用户授权', async () => {
    for (const error of [
        { error: { code: 'REQUEST_ERROR', response: { status: 401 } } },
        { code: 'REQUEST_ERROR', cause: { statusCode: '401' } },
    ]) {
        const store = profileStore();
        const { run, listeners, messages, sdk } = fixture(true, { store });
        await run('account');
        await run('playback', ['123', 0, false, 0.5], 2);
        listeners.mediaPlaybackError(error);
        await setImmediate();
        assert.equal(messages.at(-1).state.error, 'DEVELOPER');
        assert.equal(sdk.isAuthorized, true);
        assert.deepEqual(store.values(), []);
    }
});

test('播放返回成功后异步拒绝开发者凭证，立即清缓存并在同档案重新签发', async () => {
    const store = profileStore();
    const ttl = 72 * 3600;
    const first = fixture(true, { store, ttl });
    await first.run('account');
    assert.equal((await first.run('playback', ['123', 0, false, 0.5], 2)).value, true);
    first.listeners.mediaPlaybackError({ code: 'UNAUTHORIZED_ERROR' });
    await setImmediate();
    assert.equal(first.messages.at(-1).state.error, 'DEVELOPER');
    assert.deepEqual(store.values(), []);
    const timer = [...first.timers].find(({ delay }) => delay === 1000);
    assert.ok(timer);
    await timer.fn();
    assert.equal(first.messages.at(-1).event, 'renew');
    const restored = fixture(true, { store, offset: 30, ttl });
    assert.equal((await restored.run('account')).value.authorized, true);
    assert.deepEqual(restored.calls, ['developer', 'configure', '/v1/me/storefront']);
});

test('暂停期间提前五分钟换签只恢复原代，继续播放后撤销计时器', async () => {
    const ttl = 72 * 3600;
    const { run, timers, messages, calls } = fixture(true, { ttl });
    await run('account');
    await run('playback', ['123', 0, true, 0.65], 4);
    const timer = [...timers].find(({ delay }) => delay === (ttl - 300) * 1000);
    assert.ok(timer);
    assert.equal((await run('control', ['resume', 0], 4)).value, true);
    assert.equal(timers.has(timer), false);
    await timer.fn();
    assert.equal(
        messages.some(({ event }) => event === 'renew'),
        false,
    );
    assert.equal((await run('control', ['pause', 0], 4)).value, true);
    await [...timers].find(({ delay }) => delay === (ttl - 300) * 1000).fn();
    assert.equal(messages.at(-1).event, 'renew');
    assert.equal(messages.at(-1).generation, 4);
    assert.equal(calls.includes('authorize'), false);
});

test('暂停跨过三天后授权暂失，同页自动发起续期并保留暂停项', async () => {
    const ttl = 72 * 3600;
    const { run, advance, sdk, calls, timers, messages, listeners } = fixture(true, { ttl });
    await run('account');
    await run('playback', ['123', 0, true, 0.65], 4);
    advance((ttl + 5) * 1000);
    sdk.isAuthorized = false;
    listeners.authorizationStatusDidChange();
    const debounce = [...timers].find(({ delay }) => delay === 1200);
    timers.delete(debounce);
    await debounce.fn();
    const renew = [...timers].find(({ delay }) => delay === 1000);
    assert.ok(renew, '暂停队列不得使过期的档案一直留在原页面');
    await renew.fn();
    assert.equal(messages.at(-1).event, 'renew');
    assert.equal(messages.at(-1).generation, 4);
    assert.equal(
        messages.some(({ event }) => event === 'revoked'),
        false,
    );
    assert.equal(calls.includes('authorize'), false);
    assert.equal(calls.includes('play'), false);
});

test('账号核验保留包装错误中的限流信号，权限拒绝仍优先', async () => {
    const { sdk, run } = fixture(true);
    for (const [error, expected] of [
        [{ code: 'REQUEST_ERROR', response: { status: 429 } }, 'RATE'],
        [{ cause: { code: 'REQUEST_ERROR', statusCode: '429' } }, 'RATE'],
        [{ error: { code: 'REQUEST_ERROR', status: 429 }, status: 403 }, 'DENIED'],
    ]) {
        sdk.api.music = async () => {
            throw error;
        };
        assert.equal((await run('account')).error, expected);
    }
});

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
    assert.equal((await run('playback', ['123', 0, false, 0.6], 1)).value, true);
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

test('电脑休眠跨过到期时间后重新取开发者令牌，保留授权且不唤起登录', async () => {
    const store = profileStore();
    const ttl = 3 * 24 * 3600;
    const first = fixture(true, { store, ttl });
    await first.run('account');
    first.advance((ttl + 5) * 1000);
    first.sdk.isAuthorized = false;
    first.listeners.authorizationStatusDidChange();
    await [...first.timers].find(({ delay }) => delay === 1200).fn();
    assert.equal(
        first.messages.some(({ event }) => event === 'revoked'),
        false,
    );
    const restarted = fixture(true, { store, offset: ttl + 5, ttl });
    assert.equal((await restarted.bridge.execute({ op: 'account', restore: true })).value.authorized, true);
    assert.deepEqual(restarted.calls, ['developer', 'configure', '/v1/me/storefront']);
});

test('Apple 明确报告用户授权过期时停止访问个人接口，不自动弹窗', async () => {
    const { sdk, bridge, messages, calls } = fixture(true);
    sdk.api.music = async () => {
        throw { code: 'TOKEN_EXPIRED' };
    };
    const result = await bridge.execute({ op: 'account', restore: true });
    assert.equal(result.error, 'AUTH');
    assert.equal(messages.filter(({ event }) => event === 'revoked').length, 1);
    assert.equal(calls.includes('authorize'), false);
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
    assert.equal(
        messages.some(({ event }) => event === 'revoked'),
        false,
    );
    await [...timers].find((timer) => timer.delay === 1200).fn();
    assert.equal(
        messages.some(({ event }) => event === 'revoked'),
        false,
    );
    assert.equal(calls.includes('unauthorize'), false);
});

test('短暂缺失授权后恢复不撤权，真正失效才断开', async () => {
    const { run, sdk, calls, messages, listeners, timers } = fixture(true);
    await run('account');
    sdk.isAuthorized = false;
    listeners.authorizationStatusDidChange();
    sdk.isAuthorized = true;
    listeners.authorizationStatusDidChange();
    assert.equal(
        messages.some(({ event }) => event === 'revoked'),
        false,
    );
    assert.equal(timers.size, 1);
    sdk.isAuthorized = false;
    listeners.authorizationStatusDidChange();
    await [...timers].find((timer) => timer.delay === 1200).fn();
    assert.equal(messages.at(-1).event, 'revoked');
    assert.equal(calls.includes('unauthorize'), false);
    assert.doesNotMatch(JSON.stringify(messages), /sensitive|unsigned/);
});

test('导入保留 SDK 同时给出的 HTTP 错误，凭证到期仅换新，不撤销用户授权', async (t) => {
    for (const [failure, status, code] of [
        [{ code: 'REQUEST_ERROR', response: { status: 401 } }, 401, 'DEVELOPER'],
        [{ code: 'REQUEST_ERROR', response: { status: 403 } }, 403, 'DENIED'],
        [{ error: { code: 'REQUEST_ERROR', statusCode: 403 } }, 403, 'DENIED'],
        [{ error: { code: 'REQUEST_ERROR', cause: { status: '401' } } }, 401, 'DEVELOPER'],
        [{ errorCode: 'SUBSCRIPTION_ERROR', status: 403 }, 403, 'SUBSCRIPTION'],
        [{ code: 'REQUEST_ERROR', cause: { response: { status: 403 } } }, 403, 'DENIED'],
        [{ status: 429, cause: { status: 403 } }, 403, 'DENIED'],
        [{ statusCode: 422 }, 422],
        [{ error: { status: 429 } }, 429],
        [{ status: 418 }, undefined],
    ]) {
        await t.test(JSON.stringify(failure), async () => {
            const { run, sdk, messages, timers } = fixture(true);
            await run('account');
            let writes = 0;
            sdk.api.music = async () => {
                writes++;
                throw failure;
            };
            const result = await run('importTracks', ['favorite', { id: '101' }]);
            assert.equal(result.status, status);
            if (code) {
                assert.equal(result.error, code);
            }
            assert.equal(writes, 1);
            assert.equal(
                messages.some((event) => event.event === 'revoked'),
                false,
            );
            assert.equal([...timers][0].delay, status === 401 ? 1000 : 55 * 60 * 1000);
        });
    }
});

test('导入的用户撤权优先于同一异常中的 HTTP 状态', async () => {
    const { run, sdk, messages } = fixture(true);
    await run('account');
    sdk.api.music = async () => {
        throw { error: { errorCode: 'AUTHORIZATION_ERROR', status: 401 } };
    };
    const result = await run('importTracks', ['favorite', { id: '101' }]);
    assert.equal(result.error, 'AUTH');
    assert.equal(messages.filter((event) => event.event === 'revoked').length, 1);
});

test('导入去重先读喜爱状态、歌单和详情，凭证或权限错误不能在读阶段消失', async (t) => {
    for (const [op, args, status, code] of [
        ['likedState', [['101']], 401, 'DEVELOPER'],
        ['userPlaylists', [0], 403, 'DENIED'],
        ['detail', [{ kind: 'playlist', id: 'library-p.1', libraryId: 'p.1' }], 403, 'SUBSCRIPTION'],
    ]) {
        await t.test(op, async () => {
            const { run, sdk, messages } = fixture(true);
            await run('account');
            sdk.api.music = async () => {
                const errorCode = code === 'SUBSCRIPTION' ? 'SUBSCRIPTION_ERROR' : 'REQUEST_ERROR';
                throw { errorCode, cause: { response: { status } } };
            };
            const result = await run(op, args);
            assert.equal(result.status, status);
            assert.equal(result.error, code);
            assert.equal(messages.filter((event) => event.event === 'revoked').length, 0);
        });
    }
});

test('WebView2 播放手势被 SDK 包装时仍可确认并恢复播放', async () => {
    const frames = [];
    const webview2 = { addEventListener() {}, postMessage: (message) => frames.push(message) };
    const { sdk, run, button } = fixture(true, { webview2 });
    const play = sdk.play.bind(sdk);
    sdk.play = async () => {
        sdk.play = play;
        throw { code: 'MEDIA_PLAYBACK', cause: { name: 'NotAllowedError' } };
    };
    const result = run('playback', ['123', 0, false, 0.5], 1);
    await setImmediate();
    assert.ok(frames.some((f) => f.event === 'show'));
    await button.onclick();
    assert.equal((await result).value, true);
    assert.ok(frames.some((f) => f.state?.playing));
});

test('WebView2 起播和清理同时失败，保留首个受保护媒体错误且不泄漏异常', async () => {
    for (const code of ['MEDIA_LICENSE', 'WIDEVINE_CDM_EXPIRED', 'PLAYREADY_CBC_ENCRYPTION_ERROR']) {
        const frames = [];
        const webview2 = { addEventListener() {}, postMessage: (message) => frames.push(message) };
        const { sdk, run } = fixture(true, { webview2 });
        sdk.play = async () => {
            throw { code, message: 'private-token' };
        };
        sdk.stop = async () => {
            throw new Error('NO_QUEUE');
        };
        const result = await run('playback', ['123', 0, false, 0.5], 1);
        await setImmediate();
        assert.equal(result.error, 'DRM');
        assert.equal(frames.find((f) => f.event === 'fatal')?.error, 'DRM');
        assert.doesNotMatch(JSON.stringify(frames), /private-token/);
    }
});
