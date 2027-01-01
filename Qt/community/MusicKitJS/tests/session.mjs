// 使用临时应用副本。页面无网络、无账号，不打开窗口，使用独立的浏览器存储。
import assert from 'node:assert/strict';
import { spawn, execFileSync } from 'node:child_process';
import { createHash, randomUUID } from 'node:crypto';
import { once } from 'node:events';
import {
    existsSync,
    copyFileSync,
    mkdirSync,
    mkdtempSync,
    readFileSync,
    rmSync,
    symlinkSync,
    writeFileSync,
} from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { createInterface } from 'node:readline';

// 使用应用打包的页面，模拟签发与 SDK。第二次启动只允许恢复，不能再次授权或签发。
function mockApple() {
    const marker = 'test-authorization';
    const restored = localStorage.getItem(marker) === 'allowed';
    const clock = 'test-clock';
    const renewed = 'test-renewed';
    const wake = Number(localStorage.getItem(clock));
    if (wake) Date.now = () => wake;
    window.fetch = async () => {
        if (restored && (!wake || localStorage.getItem(renewed))) {
            throw new Error('duplicate');
        }
        if (wake) localStorage.setItem(renewed, 'yes');
        const iat = Math.floor(Date.now() / 1000);
        const exp = iat + 72 * 3600;
        const encode = (value) =>
            btoa(JSON.stringify(value)).replaceAll('+', '-').replaceAll('/', '_').replaceAll('=', '');
        const header = encode({ alg: 'ES256', kid: 'fixture' });
        const body = encode({ iss: 'fixture', iat, exp, origin: [location.origin] });
        return Response.json({ developerToken: header + '.' + body + '.unsigned', expiresAt: exp });
    };
    window.MusicKit = {
        PlaybackStates: {},
        async configure() {
            if (wake && !localStorage.getItem(renewed)) throw new Error('expired token reused');
            return {
                isAuthorized: restored,
                addEventListener() {},
                async authorize() {
                    if (restored) throw new Error('unexpected authorization');
                    this.isAuthorized = true;
                    localStorage.setItem(marker, 'allowed');
                    return 'test-only';
                },
                async unauthorize() {
                    // 模拟换签后的 SDK 长时间无响应，必须由原生宿主删除该档案的网站数据。
                    if (wake) await new Promise(() => {});
                    localStorage.removeItem(marker);
                },
                async setQueue({ songs, startPlaying }) {
                    if (startPlaying !== false || songs[0] !== '123') throw new Error('unexpected queue');
                    if (!wake) {
                        // 在第一次装载暂停项时模拟休眠跨过三天。新页面也必须看到相同的时钟。
                        const time = Date.now() + 73 * 3600000;
                        localStorage.setItem(clock, String(time));
                        Date.now = () => time;
                    }
                    this.nowPlayingItem = { id: songs[0] };
                    return { items: [this.nowPlayingItem] };
                },
                async play() {
                    // 在真正的隐藏 WebView2 中播放一秒静音 PCM，不能用模拟布尔值代替播放权限检查。
                    const data = new Uint8Array(8044).fill(128);
                    data.set([
                        82, 73, 70, 70, 100, 31, 0, 0, 87, 65, 86, 69, 102, 109, 116, 32, 16, 0, 0, 0, 1, 0,
                        1, 0, 64, 31, 0, 0, 64, 31, 0, 0, 1, 0, 8, 0, 100, 97, 116, 97, 64, 31, 0, 0,
                    ]);
                    const url = URL.createObjectURL(new Blob([data], { type: 'audio/wav' }));
                    this.audio = new Audio(url);
                    try {
                        await this.audio.play();
                        this.isPlaying = !this.audio.paused;
                    } finally {
                        URL.revokeObjectURL(url);
                    }
                },
                async pause() {
                    this.audio.pause();
                    this.isPlaying = !this.audio.paused;
                },
                async seekToTime(value) {
                    this.currentPlaybackTime = value;
                },
                api: {
                    async music(path) {
                        if (!restored || path !== '/v1/me/storefront') {
                            throw new Error('unexpected');
                        }
                        return { data: { data: [{ id: 'us', type: 'storefronts' }] } };
                    },
                },
            };
        },
    };
}

const windows = process.platform === 'win32';
const original = windows ? dirname(process.argv[2]) : process.argv[2];
const packaged = windows && process.argv[3] === '--package';
const root = mkdtempSync(join(tmpdir(), 'rhine-profile-'));
const app = join(root, windows ? 'host' : 'RhineMusicWebHost.app');
const binary = windows ? 'RhineMusicWebHost.exe' : 'Contents/MacOS/RhineMusicWebHost';
const resources = windows ? 'MusicKitJS' : 'Contents/Resources';
const info = 'Contents/Info.plist';

async function request(profile, op, exitMode = 'normal', eofOnly = false) {
    const env = windows
        ? { ...process.env, QT_QPA_PLATFORM: 'windows', TEMP: root, TMP: root }
        : { HOME: root, CFFIXED_USER_HOME: root, TMPDIR: root };
    if (windows) {
        // 所有请求使用同一个冲突目录，确保正式宿主按 UUID 隔离账号。
        env.WEBVIEW2_USER_DATA_FOLDER = join(root, 'conflict');
        if (packaged) {
            for (const key of Object.keys(env)) {
                if (/^(path$|qt_|qml|qt6_)/i.test(key)) delete env[key];
            }
            const system = process.env.SystemRoot;
            env.PATH = join(system, 'System32') + ';' + system;
            env.QT_QPA_PLATFORM = 'windows';
        }
    }
    const child = spawn(join(packaged ? original : app, binary), windows ? ['--isolated-test'] : [], {
        env,
        stdio: ['pipe', 'pipe', 'ignore'],
    });
    const closed = once(child, 'close');
    let pipeError;
    child.stdin.on('error', (error) => {
        pipeError = error;
    });
    const started = Date.now();
    let timeout = '';
    let closing;
    let exited;
    let failure;
    child.once('exit', () => {
        exited = Date.now();
    });
    const kill = (reason) => {
        timeout = reason;
        child.kill('SIGKILL');
    };
    const timer = setTimeout(() => kill('request'), 10000);
    let exitTimer;
    let logoutTimer;
    const lines = createInterface({ input: child.stdout })[Symbol.asyncIterator]();
    try {
        child.stdin.write(JSON.stringify({ v: 1, op: 'init', profile }) + '\n');
        if (op === 'playback') {
            // 使用打包的原生宿主，覆盖消息白名单、实际重载以及新页面就绪前的排队。
            for (const generation of [1, 2]) {
                const args = ['123', 4200, true, 0.65];
                child.stdin.write(JSON.stringify({ v: 1, id: generation, op, args, generation }) + '\n');
                const frames = [];
                for (let i = 0; i < 2; ++i) frames.push(JSON.parse((await lines.next()).value));
                const state = frames.find((entry) => entry.event === 'state');
                assert.equal(state?.generation, generation);
                assert.equal(state.state.playing, false);
                assert.equal(state.state.position, 4200);
                assert.equal(state.state.volume, 0.65);
                assert.equal(frames.find((entry) => entry.id === generation)?.value, true);
                if (generation === 1) {
                    const renew = JSON.parse((await lines.next()).value);
                    assert.deepEqual(renew, { v: 1, event: 'renewPaused', generation });
                }
            }
            if (windows) {
                for (const [id, action] of [
                    [3, 'resume'],
                    [4, 'pause'],
                ]) {
                    const control = { v: 1, id, op: 'control', args: [action, 0], generation: 2 };
                    child.stdin.write(JSON.stringify(control) + '\n');
                    const frame = JSON.parse((await lines.next()).value);
                    assert.equal(frame.event, 'state', JSON.stringify(frame));
                    assert.equal(frame.state.playing, action === 'resume');
                    assert.deepEqual(JSON.parse((await lines.next()).value), { v: 1, id, value: true });
                }
            }
            return;
        }
        if (op === 'logout' && !packaged) {
            child.stdin.write(JSON.stringify({ v: 1, id: 2, op: 'account', args: [], generation: 0 }) + '\n');
            assert.equal(JSON.parse((await lines.next()).value).value?.authorized, true);
            logoutTimer = setTimeout(() => kill('logout'), 5000);
        }
        child.stdin.write(JSON.stringify({ v: 1, id: 1, op, args: [], generation: 0 }) + '\n');
        const frame = await lines.next();
        clearTimeout(logoutTimer);
        // 收到授权结果立即模拟换源或退出，不能用等待掩盖未完成的存储写入。
        if (exitMode === 'kill') {
            assert.ok(child.kill('SIGKILL'));
        } else if (exitMode === 'timeout') {
            // 仅挂起本次启动的隔离宿主，模拟 WebKit 退出超过父进程等待时间。兜底恢复以免残留。
            assert.ok(child.kill('SIGSTOP'));
            setTimeout(() => child.kill('SIGCONT'), 900).unref();
        }
        assert.equal(frame.done, false);
        const result = JSON.parse(frame.value);
        assert.equal(result.id, 1);
        return result;
    } catch (error) {
        failure = error;
        throw error;
    } finally {
        closing = Date.now();
        clearTimeout(timer);
        clearTimeout(logoutTimer);
        if (!child.stdin.writableEnded && !(windows && child.killed)) {
            // 对齐 WebMusic::terminate 的显式结束命令与 300ms 硬上限，管道 EOF 仍作兜底。
            if (windows && !eofOnly) {
                // 保持管道打开，防止仅靠 EOF 退出也能通过本测试。
                child.stdin.write(JSON.stringify({ v: 1, op: 'shutdown' }) + '\n');
            } else {
                child.stdin.end();
            }
            exitTimer = setTimeout(() => kill('shutdown'), 300);
        }
        const [code, signal] = await closed;
        clearTimeout(exitTimer);
        const timing = JSON.stringify({
            op,
            code,
            signal,
            timeout,
            pipe: pipeError?.code,
            requestMs: closing - started,
            exitMs: exited - closing,
            closeMs: Date.now() - closing,
        });
        if (failure) {
            console.error(timing);
        } else if (exitMode !== 'normal') {
            assert.equal(signal, 'SIGKILL', timing);
        } else {
            assert.equal(code, 0, timing);
            assert.ifError(pipeError);
        }
    }
}

async function verify() {
    const profiles = join(root, 'RhineMusicDatabase', 'MusicKitJS');
    const stale = join(profiles, 'anonymous', randomUUID());
    const linked = join(profiles, 'anonymous', randomUUID());
    const sentinel = join(profiles, randomUUID());
    if (windows) {
        mkdirSync(stale, { recursive: true });
        writeFileSync(stale + '.guest', '');
        mkdirSync(sentinel);
        writeFileSync(join(sentinel, 'keep'), 'persistent');
        symlinkSync(sentinel, linked, 'junction');
        writeFileSync(linked + '.guest', '');
    }
    if (packaged) {
        // 直接运行待发布的宿主与原始页面。空档案退出无需配置 SDK，也不会发起授权或网络请求。
        assert.deepEqual(await request('', 'logout'), { v: 1, id: 1, value: true });
        assert(!existsSync(stale));
        assert.equal(readFileSync(join(linked, 'keep'), 'utf8'), 'persistent');
        assert(!existsSync(join(root, 'conflict')));
        return;
    }
    mkdirSync(dirname(join(app, binary)), { recursive: true });
    mkdirSync(join(app, resources));
    copyFileSync(join(original, binary), join(app, binary));
    if (!windows) {
        copyFileSync(join(original, info), join(app, info));
        const identifier = 'rhine.test.webmusic.' + randomUUID().toLowerCase();
        execFileSync('/usr/bin/plutil', [
            '-replace',
            'CFBundleIdentifier',
            '-string',
            identifier,
            join(app, info),
        ]);
    }
    const page = readFileSync(join(original, resources, 'player.html'), 'utf8');
    const production = page.match(/<script>([\s\S]+)<\/script>/)[1];
    const script = '(' + mockApple.toString() + ')();\n' + production;
    const hash = createHash('sha256').update(script).digest('base64');
    writeFileSync(
        join(app, resources, 'player.html'),
        page
            .replace(/connect-src [^;]+;/, "connect-src 'none';")
            .replace(/script-src [^;]+;/, "script-src 'sha256-" + hash + "';")
            .replace(production, () => script),
    );
    if (!windows) {
        execFileSync('/usr/bin/codesign', ['-f', '-s', '-', app], { stdio: 'pipe' });
    }
    const forcedExit = windows ? 'kill' : 'timeout';
    const rounds = windows ? 2 : 10;
    for (let round = 1; round <= rounds; ++round) {
        const profile = randomUUID();
        // 首轮保留父进程的 300ms 退出上限。另测成功回报后立即强杀，不给 WebKit 退出清理机会。
        const exit = round === 1 ? forcedExit : round % 2 === 1 ? 'kill' : 'normal';
        const login = await request(profile, 'loginBegin', exit);
        assert.equal(login.value?.authorized, true, '授权失败，轮次 ' + round + '，' + login.error);
        const restored = await request(profile, 'account');
        assert.equal(
            restored.value?.authorized,
            true,
            '重启后未恢复授权，轮次 ' + round + '，' + restored.error,
        );
        if (windows) {
            assert(existsSync(join(profiles, profile)));
            assert(!existsSync(join(root, 'conflict')));
            assert(!existsSync(stale));
        }
        if (round === 2) {
            await request(profile, 'playback');
            assert.equal((await request(profile, 'account')).value?.authorized, true);
            assert.equal((await request(profile, 'logout')).value, true);
            assert.equal((await request(profile, 'account')).error, 'SESSION');
        }
        if (round === 1) {
            assert.equal((await request(profile, 'account', forcedExit)).value?.authorized, true);
            assert.equal((await request(profile, 'account')).value?.authorized, true);
            assert.equal((await request(randomUUID(), 'account', 'normal', true)).error, 'SESSION');
            assert.equal((await request(profile, 'logout')).value, true);
            assert.equal((await request(profile, 'account')).error, 'SESSION');
        }
    }
    console.log(
        windows ? 'WebView2' : 'WebKit',
        rounds,
        '轮即时重启、强制退出、暂停换签、账号隔离和主动断开通过',
    );
}

try {
    await verify();
} finally {
    rmSync(root, { recursive: true, force: true, maxRetries: 10, retryDelay: 150 });
}
