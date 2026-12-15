// ncm-cli 兼容层（行动模式内置，非插件）。
//
// 目标：
//  * 让 Flutter 通过现有 `/native/ncm/<operation>` 路由使用 ncm-cli；
//  * 登录/配置/状态机全部由 ncm-cli 自己完成，这里只做形状转换与进程编排；
//  * `console` 直接连接**当前** player-daemon.sock，绝不新开 ncm 进程。
//
// 安全约束：appId/privateKey 只通过 spawn argv 传递，不写日志；二维码短链
// 只进返回值，不进日志；任何真实凭证不进入测试夹具。
const crypto = require('node:crypto');
const net = require('node:net');
const { spawn } = require('node:child_process');
const os = require('node:os');
const path = require('node:path');
const fs = require('node:fs');

const NCM_CLI_VERSION = '0.1.7';
const DAEMON_COMMAND_MAP = {
    state: { command: 'getState' },
    pause: { command: 'pause' },
    resume: { command: 'resume' },
    stop: { command: 'stop' },
    next: { command: 'next' },
    prev: { command: 'prev' },
};

/** 从 `ncm-cli login` 的输出提取二维码短链与成功态（与 Dart 侧解析一致）。 */
function parseLoginOutput(output) {
    const qrMatch = /https:\/\/163cn\.tv\/[A-Za-z0-9]+/.exec(output || '');
    const successMatch = /"status"\s*:\s*"success"/.exec(output || '');
    const nicknameMatch = /"nickname"\s*:\s*"([^"]+)"/.exec(output || '');
    return {
        qrText: qrMatch ? qrMatch[0] : '',
        confirmed: Boolean(successMatch),
        nickname: nicknameMatch ? nicknameMatch[1] : '',
    };
}

function createChildProcessRunner({ cliBin = 'ncm-cli', configHome } = {}) {
    const home = resolveHome(configHome);
    // Android 上 ncm-cli 由构建脚本放进 MusicBridge/ncm-cli；这里优先用它，
    // 桌面验证可以直接用 PATH 里的 ncm-cli。
    const runtimeEntry = path.join(__dirname, 'ncm-cli', 'dist', 'index.js');
    const useRuntimeEntry = cliBin === 'ncm-cli' && fs.existsSync(runtimeEntry);
    const cli = useRuntimeEntry ? process.execPath : cliBin;
    const cliArgs = useRuntimeEntry ? [runtimeEntry] : [];
    return {
        home,
        /** `args` 不含 CLI 名；凭证值只进 argv，不进日志。 */
        run(args, { timeoutMs = 30000 } = {}) {
            return new Promise((resolve, reject) => {
                const child = spawn(cli, [...cliArgs, ...args], {
                    env: { ...process.env, HOME: home, NCM_DAEMON: '' },
                    stdio: ['ignore', 'pipe', 'pipe'],
                });
                let stdout = '';
                let stderr = '';
                const timer = setTimeout(() => {
                    child.kill('SIGKILL');
                    reject(new Error('ncm-cli 命令超时'));
                }, timeoutMs);
                child.stdout.on('data', (chunk) => {
                    stdout += String(chunk);
                });
                child.stderr.on('data', (chunk) => {
                    stderr += String(chunk);
                });
                child.on('error', (error) => {
                    clearTimeout(timer);
                    reject(error);
                });
                child.on('close', (code) => {
                    clearTimeout(timer);
                    resolve({ code: code ?? -1, stdout, stderr });
                });
            });
        },
        /** 长驻命令（login）；进程句柄由调用方管理。 */
        start(args) {
            return spawn(cli, [...cliArgs, ...args], {
                env: { ...process.env, HOME: home, NCM_DAEMON: '' },
                stdio: ['ignore', 'pipe', 'pipe'],
            });
        },
    };
}

/** Node worker 版 runner：Android 上用 worker 跑 CLI，避免被禁止的 spawn。 */
function createWorkerRunner({
    home,
    cliPath,
    tmpdir = process.env.TMPDIR || '',
    WorkerImpl = require('node:worker_threads').Worker,
} = {}) {
    const workerScript = path.join(__dirname, 'cli-worker.cjs');
    function spawnWorker(args, { role = 'cli', daemonEnv = {} } = {}) {
        return new WorkerImpl(workerScript, {
            workerData: { args, home, cliPath, tmpdir, role, daemonEnv },
            stdout: true,
            stderr: true,
        });
    }
    return {
        home,
        run(args, { timeoutMs = 30000 } = {}) {
            return new Promise((resolve, reject) => {
                const worker = spawnWorker(args);
                let stdout = '';
                let stderr = '';
                const timer = setTimeout(() => {
                    worker.terminate().catch(() => {});
                    reject(new Error('ncm-cli 命令超时'));
                }, timeoutMs);
                worker.stdout.on('data', (chunk) => {
                    stdout += String(chunk);
                });
                worker.stderr.on('data', (chunk) => {
                    stderr += String(chunk);
                });
                worker.on('error', (error) => {
                    clearTimeout(timer);
                    reject(error);
                });
                worker.on('exit', (code) => {
                    clearTimeout(timer);
                    resolve({ code: code ?? -1, stdout, stderr });
                });
            });
        },
        start(args, { role = 'cli', daemonEnv = {}, onMessage } = {}) {
            const worker = spawnWorker(args, { role, daemonEnv });
            if (onMessage) {
                worker.on('message', onMessage);
            }
            const child = new (require('node:events').EventEmitter)();
            child.stdout = new (require('node:events').EventEmitter)();
            child.stderr = new (require('node:events').EventEmitter)();
            child.on('close', () => {});
            worker.stdout.on('data', (chunk) => child.stdout.emit('data', chunk));
            worker.stderr.on('data', (chunk) => child.stderr.emit('data', chunk));
            worker.on('exit', (code) => child.emit('close', code ?? -1));
            worker.on('error', (error) => child.emit('error', error));
            child.kill = () => {
                worker.terminate().catch(() => {});
            };
            return child;
        },
    };
}

/** 统一解析 HOME 根：App 内必须落私有数据目录，不能信 Android 的 os.homedir()。 */
function resolveHome(configHome, env = process.env, platform = process.platform) {
    const explicit = configHome || env.RHINE_NCM_CLI_HOME;
    if (typeof explicit === 'string' && explicit.trim()) {
        return explicit;
    }
    if (platform === 'android') {
        const tmp = typeof env.TMPDIR === 'string' ? env.TMPDIR : '';
        if (tmp) {
            const appRoot = path.dirname(path.dirname(tmp));
            return path.join(appRoot, 'files', 'plugin-data', 'ncm');
        }
    }
    return os.homedir();
}

function configDir(homeRoot) {
    return path.join(homeRoot, '.config', 'ncm-cli');
}

function createDefaultRunner(configHome) {
    const home = resolveHome(configHome);
    const runtimeEntry = path.join(__dirname, 'ncm-cli', 'dist', 'index.js');
    const cliPath = process.env.RHINE_NCM_CLI_BIN || runtimeEntry;
    const { Worker } = require('node:worker_threads');
    if (fs.existsSync(cliPath) && typeof Worker === 'function') {
        return createWorkerRunner({ home, cliPath });
    }
    return createChildProcessRunner({ configHome: home });
}

function createNcmModule({
    runner = createDefaultRunner(),
    parseOutput = parseLoginOutput,
    randomToken = () => crypto.randomUUID(),
    netImpl = net,
} = {}) {
    const sessions = new Map();
    const playbackState = {
        isPlaying: false,
        isPaused: false,
        timePos: 0,
        duration: 0,
        title: '',
        encryptedId: '',
        cover: '',
    };
    let daemonServer = null;
    let daemonReady = null;
    let replySeq = 0;
    let pendingPlayback = null;
    const controllerSockets = new Set();
    let controllerSocket = null;

    function ensureDaemon() {
        if (daemonServer && daemonReady) {
            return daemonReady;
        }
        const directory = configDir(runner.home);
        fs.mkdirSync(directory, { recursive: true });
        const socketPath = path.join(directory, 'player-daemon.sock');
        fs.rmSync(socketPath, { force: true });
        const server = netImpl.createServer((socket) => {
            let buffer = '';
            const write = (value) => {
                socket.write(`${JSON.stringify(value)}\n`);
            };
            socket.on('data', (chunk) => {
                buffer += String(chunk);
                let index;
                while ((index = buffer.indexOf('\n')) >= 0) {
                    const line = buffer.slice(0, index);
                    buffer = buffer.slice(index + 1);
                    if (!line.trim()) {
                        continue;
                    }
                    let msg;
                    try {
                        msg = JSON.parse(line);
                    } catch {
                        continue;
                    }
                    switch (msg.command) {
                        case 'subscribe':
                            controllerSockets.add(socket);
                            controllerSocket = socket;
                            write({ ok: true });
                            break;
                        case 'getControllerInfo':
                            write({
                                ok: true,
                                hasController: false,
                                controllerType: '',
                            });
                            break;
                        case 'playSong': {
                            const replyId = `r${++replySeq}`;
                            const target = controllerSocket || socket;
                            target.write(`${JSON.stringify({
                                event: 'stateSnapshot',
                                state: {
                                    isPlaying: playbackState.isPlaying,
                                    isPaused: playbackState.isPaused,
                                    timePos: playbackState.timePos,
                                    duration: playbackState.duration,
                                    title: playbackState.title,
                                },
                            })}\n`);
                            target.write(`${JSON.stringify({
                                event: 'controllerCommand',
                                command: msg,
                                replyId,
                            })}\n`);
                            break;
                        }
                        case 'play': {
                            playbackState.isPlaying = true;
                            playbackState.isPaused = false;
                            playbackState.title = msg.title || playbackState.title;
                            playbackState.cover = msg.coverImgUrl || playbackState.cover;
                            const waiter = pendingPlayback;
                            pendingPlayback = null;
                            if (waiter) {
                                waiter.resolve({
                                    url: msg.url,
                                    title: msg.title || '',
                                    cover: msg.coverImgUrl || '',
                                });
                            }
                            write({ ok: true });
                            break;
                        }
                        case 'getState':
                            write({
                                ok: true,
                                state: {
                                    isPlaying: playbackState.isPlaying,
                                    isPaused: playbackState.isPaused,
                                    timePos: playbackState.timePos,
                                    duration: playbackState.duration,
                                    title: playbackState.title,
                                    hasSubscriber: controllerSockets.size > 0,
                                },
                            });
                            break;
                        case 'getQueue':
                            write({ ok: true, queue: { items: [], currentIndex: 0 } });
                            break;
                        case 'pause':
                            playbackState.isPaused = true;
                            write({ ok: true });
                            break;
                        case 'resume':
                            playbackState.isPaused = false;
                            write({ ok: true });
                            break;
                        case 'stop':
                            playbackState.isPlaying = false;
                            playbackState.isPaused = false;
                            write({ ok: true });
                            break;
                        case 'seek':
                            playbackState.timePos = Number(msg.pos) || 0;
                            write({ ok: true });
                            break;
                        case 'setVolume':
                            write({ ok: true });
                            break;
                        default:
                            write({ ok: false, message: `未支持的命令：${msg.command}` });
                            break;
                    }
                    if (typeof msg.replyId === 'string' && msg.replyId) {
                        // controller 回执：把最初的 playSong 请求应答给同一个连接。
                        write({ ok: true });
                    }
                }
            });
            socket.on('close', () => {
                controllerSockets.delete(socket);
                if (controllerSocket === socket) {
                    controllerSocket = null;
                }
            });
            socket.on('error', () => {
                controllerSockets.delete(socket);
                if (controllerSocket === socket) {
                    controllerSocket = null;
                }
            });
        });
        daemonServer = server;
        daemonReady = new Promise((resolve, reject) => {
            server.once('listening', () => resolve(server));
            server.once('error', (error) => {
                if (daemonServer === server) {
                    daemonServer = null;
                    daemonReady = null;
                }
                const waiter = pendingPlayback;
                pendingPlayback = null;
                if (waiter) {
                    waiter.reject(new Error(`ncm daemon 启动失败：${error.message}`));
                }
                reject(error);
            });
            server.listen(socketPath);
        });
        return daemonReady;
    }

    /** 把控制台命令映射成 daemon JSON；连接失败时给出可显示错误。 */
    function daemonCommand(input) {
        const command = String(input || '').trim().toLowerCase();
        if (!command) {
            throw new Error('命令不能为空');
        }
        const seekMatch = /^seek\s+(\d+)$/.exec(command);
        const volumeMatch = /^volume\s+(\d+)$/.exec(command);
        if (seekMatch) {
            return { command: 'seek', pos: Number(seekMatch[1]) };
        }
        if (volumeMatch) {
            return { command: 'setVolume', vol: Number(volumeMatch[1]) };
        }
        if (!DAEMON_COMMAND_MAP[command]) {
            throw new Error(`未支持的命令：${command}`);
        }
        return DAEMON_COMMAND_MAP[command];
    }

    async function console(input) {
        const payload = daemonCommand(input);
        return new Promise((resolve, reject) => {
            const socketPath = path.join(configDir(runner.home), 'player-daemon.sock');
            const socket = netImpl.createConnection(socketPath);
            let buffer = '';
            const fail = (error) => {
                socket.destroy();
                reject(new Error(`ncm daemon 未就绪：${error.message || error.code || error}`));
            };
            socket.on('error', fail);
            socket.on('connect', () => {
                socket.write(`${JSON.stringify(payload)}\n`);
            });
            socket.on('data', (chunk) => {
                buffer += String(chunk);
                if (!buffer.includes('\n')) {
                    return;
                }
                const line = buffer.split('\n')[0];
                socket.end();
                try {
                    resolve({ text: JSON.stringify(JSON.parse(line)) });
                } catch {
                    resolve({ text: line.trim() });
                }
            });
            setTimeout(() => fail(new Error('响应超时')), 5000);
        });
    }

    async function ensureVersion() {
        const result = await runner.run(['--version']);
        const version = String(result.stdout || '').trim();
        if (result.code !== 0 || !version) {
            throw new Error('ncm-cli 运行时不可用');
        }
        if (version !== NCM_CLI_VERSION) {
            throw new Error(`ncm-cli 版本不符：期望 ${NCM_CLI_VERSION}，实际 ${version}`);
        }
        return version;
    }

    async function status() {
        let configured = false;
        let loggedIn = false;
        let runtimeError = '';
        try {
            await ensureVersion();
            const configDirectory = configDir(runner.home);
            const credentials = path.join(configDirectory, 'credentials.enc.json');
            const tokens = path.join(configDirectory, 'tokens.enc.json');
            configured = fs.existsSync(credentials);
            loggedIn = fs.existsSync(tokens);
        } catch (caught) {
            runtimeError = caught.message || 'ncm-cli 运行时不可用';
        }
        return {
            version: NCM_CLI_VERSION,
            runtimeReady: runtimeError === '',
            configured,
            loggedIn,
            nickname: '',
            accountId: '',
            error: runtimeError,
        };
    }

    function collectLoginResult(session) {
        const parsed = parseOutput(session.output);
        if (!parsed.confirmed) {
            return null;
        }
        return {
            status: 'confirmed',
            accountId: '',
            nickname: parsed.nickname,
            message: parsed.nickname ? `登录成功，欢迎 ${parsed.nickname}` : '登录成功',
        };
    }

    async function loginBegin() {
        await ensureVersion();
        const token = randomToken();
        const child = runner.start(['login', '--output', 'json']);
        const session = { child, output: '', finished: false };
        sessions.set(token, session);
        child.stdout.on('data', (chunk) => {
            session.output += String(chunk);
        });
        child.stderr.on('data', (chunk) => {
            session.output += String(chunk);
        });
        child.on('close', () => {
            session.finished = true;
        });
        child.on('error', () => {
            session.finished = true;
        });
        // 获取登录短链需要请求 openapi；移动端 worker 冷启动可能明显超过 500ms。
        const deadline = Date.now() + 15000;
        let parsed = parseOutput(session.output);
        while (!parsed.qrText && !session.finished && Date.now() < deadline) {
            await new Promise((resolve) => setTimeout(resolve, 100));
            parsed = parseOutput(session.output);
        }
        if (!parsed.qrText) {
            if (!session.finished) {
                child.kill('SIGKILL');
            }
            sessions.delete(token);
            throw new Error(session.finished ? 'ncm-cli 登录未返回二维码' : '等待登录二维码超时');
        }
        return { token, qrText: parsed.qrText };
    }

    function requireSession(token) {
        const session = sessions.get(token);
        if (!session) {
            throw new Error('登录会话不存在或已取消');
        }
        return session;
    }

    function loginPoll(token) {
        const session = requireSession(token);
        const confirmed = collectLoginResult(session);
        if (confirmed) {
            sessions.delete(token);
            return confirmed;
        }
        if (session.finished) {
            sessions.delete(token);
            return { status: 'expired', message: 'ncm-cli 登录会话已结束', accountId: '', nickname: '' };
        }
        return { status: 'waiting', message: '', accountId: '', nickname: '' };
    }

    function loginCancel(token) {
        const session = sessions.get(token);
        if (!session) {
            return;
        }
        session.child.kill('SIGTERM');
        sessions.delete(token);
    }

    async function logout() {
        await runner.run(['logout', '--output', 'json']);
        return { ok: true };
    }

    /** 让 controller 解析播放地址；daemon 收到 `play` 后把 URL 交给 Dart。 */
    async function playback(encryptedId, _quality = '') {
        if (!encryptedId) {
            throw new Error('缺少 encryptedId');
        }
        try {
            await ensureDaemon();
        } catch (error) {
            throw new Error(`ncm daemon 启动失败：${error.message || error.code || error}`);
        }
        return new Promise((resolve, reject) => {
            pendingPlayback = { resolve, reject };
            const controller = runner.start([
                'play',
                '--song',
                '--encrypted-id',
                String(encryptedId),
                '--output',
                'json',
            ]);
            let stderr = '';
            let stdout = '';
            controller.stdout.on('data', (chunk) => {
                stdout += String(chunk);
            });
            controller.stderr.on('data', (chunk) => {
                stderr += String(chunk);
            });
            controller.on('close', () => {
                const waiter = pendingPlayback;
                pendingPlayback = null;
                if (waiter) {
                    waiter.reject(new Error(stderr.trim() || stdout.trim() || 'ncm controller 已退出'));
                }
            });
            setTimeout(() => {
                const waiter = pendingPlayback;
                pendingPlayback = null;
                if (waiter) {
                    controller.kill();
                    waiter.reject(new Error('ncm 解析播放地址超时'));
                }
            }, 30000);
        });
    }

    /** 把控制台命令映射成 daemon JSON；连接失败时给出可显示错误。 */
    function daemonCommand(input) {
        const command = String(input || '').trim().toLowerCase();
        if (!command) {
            throw new Error('命令不能为空');
        }
        const seekMatch = /^seek\s+(\d+)$/.exec(command);
        const volumeMatch = /^volume\s+(\d+)$/.exec(command);
        if (seekMatch) {
            return { command: 'seek', pos: Number(seekMatch[1]) };
        }
        if (volumeMatch) {
            return { command: 'setVolume', vol: Number(volumeMatch[1]) };
        }
        if (!DAEMON_COMMAND_MAP[command]) {
            throw new Error(`未支持的命令：${command}`);
        }
        return DAEMON_COMMAND_MAP[command];
    }

    async function console(input) {
        const payload = daemonCommand(input);
        try {
            await ensureDaemon();
        } catch (error) {
            throw new Error(`ncm daemon 未就绪：${error.message || error.code || error}`);
        }
        return new Promise((resolve, reject) => {
            const socketPath = path.join(configDir(runner.home), 'player-daemon.sock');
            const socket = netImpl.createConnection(socketPath);
            let buffer = '';
            let timer = null;
            const fail = (error) => {
                clearTimeout(timer);
                socket.destroy();
                reject(new Error(`ncm daemon 未就绪：${error.message || error.code || error}`));
            };
            socket.on('error', fail);
            socket.on('connect', () => {
                socket.write(`${JSON.stringify(payload)}\n`);
            });
            socket.on('data', (chunk) => {
                buffer += String(chunk);
                if (!buffer.includes('\n')) {
                    return;
                }
                const line = buffer.split('\n')[0];
                clearTimeout(timer);
                socket.end();
                try {
                    resolve({ text: JSON.stringify(JSON.parse(line)) });
                } catch {
                    resolve({ text: line.trim() });
                }
            });
            timer = setTimeout(() => fail(new Error('响应超时')), 5000);
        });
    }

    async function dispatch(operation, args = []) {
        switch (operation) {
            case 'status':
                return status();
            case 'configure': {
                const [appId, privateKey] = args;
                if (typeof appId !== 'string' || typeof privateKey !== 'string'
                    || !appId.trim() || !privateKey.trim()) {
                    throw new Error('appId 和 privateKey 都不能为空');
                }
                const setField = async (field, value) => {
                    const result = await runner.run(['config', 'set', field, value]);
                    if (!result || result.code !== 0) {
                        const code = result && Number.isFinite(result.code)
                            ? `（退出码 ${result.code}）`
                            : '';
                        throw new Error(`ncm-cli 配置 ${field} 失败${code}`);
                    }
                };
                await setField('appId', appId.trim());
                await setField('privateKey', privateKey.trim());
                return { ok: true };
            }
            case 'loginBegin':
                return loginBegin();
            case 'loginPoll':
                return loginPoll(String(args[0] ?? ''));
            case 'loginCancel':
                loginCancel(String(args[0] ?? ''));
                return { ok: true };
            case 'logout':
                return logout();
            case 'playback':
                return playback(String(args[0] ?? ''), String(args[1] ?? ''));
            case 'playbackState': {
                const state = args[0] && typeof args[0] === 'object' ? args[0] : {};
                playbackState.isPlaying = state.isPlaying === true;
                playbackState.isPaused = state.isPaused === true;
                playbackState.timePos = Number(state.timePosMs) > 0
                    ? Number(state.timePosMs) / 1000
                    : playbackState.timePos;
                playbackState.duration = Number(state.durationMs) > 0
                    ? Number(state.durationMs) / 1000
                    : playbackState.duration;
                if (typeof state.title === 'string' && state.title) {
                    playbackState.title = state.title;
                }
                if (typeof state.encryptedId === 'string' && state.encryptedId) {
                    playbackState.encryptedId = state.encryptedId;
                }
                return { ok: true };
            }
            case 'console':
                return console(String(args[0] ?? ''));
            default:
                throw new Error(`ncm 未实现操作：${operation}`);
        }
    }

    return {
        dispatch,
        status,
        configure: (appId, privateKey) => dispatch('configure', [appId, privateKey]),
        loginBegin,
        loginPoll,
        loginCancel,
        ensureDaemon,
        playback,
        console,
        parseLoginOutput,
    };
}

module.exports = {
    NCM_CLI_VERSION,
    createChildProcessRunner,
    createWorkerRunner,
    createDefaultRunner,
    createNcmModule,
    parseLoginOutput,
    resolveHome,
};
