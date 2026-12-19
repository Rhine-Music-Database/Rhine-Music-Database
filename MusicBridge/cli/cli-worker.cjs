// Agent 终端环境的 JavaScript worker：Node 进程内执行 npm、CLI、node 脚本和
// 用户安装的全局 bin，避免 Android 禁止的 child_process.spawn。
//
// nodejs-mobile 会丢弃 Worker 的 workerData/env，配置通过 parentPort 首帧消息传入：
//  - cliPath/evalCode/args/argv0：要执行的 JS 入口或代码；
//  - env/cwd/home/tmpdir：终端环境的变量与目录。
const path = require('node:path');
const fs = require('node:fs');
const os = require('node:os');
const childProcess = require('node:child_process');
const net = require('node:net');
const { EventEmitter } = require('node:events');
const { PassThrough } = require('node:stream');
const { parentPort } = require('node:worker_threads');
const { pathToFileURL } = require('node:url');

function outputText(chunk) {
    if (typeof chunk === 'string') {
        return chunk;
    }
    if (Buffer.isBuffer(chunk)) {
        return chunk.toString('utf8');
    }
    if (ArrayBuffer.isView(chunk)) {
        return Buffer.from(chunk.buffer, chunk.byteOffset, chunk.byteLength).toString('utf8');
    }
    return String(chunk);
}

function capture(stream) {
    return (chunk, encoding, callback) => {
        const data = outputText(chunk);
        if (parentPort && data) {
            parentPort.postMessage({ type: 'env-output', stream, data });
        }
        const done = typeof encoding === 'function' ? encoding : callback;
        if (typeof done === 'function') {
            done();
        }
        return true;
    };
}

if (parentPort) {
    process.stdout.write = capture('stdout');
    process.stderr.write = capture('stderr');
}

function presentLinuxPlatform() {
    if (process.platform !== 'android') {
        return;
    }
    // 部分 CLI / npm 的平台分支不识别 android，但 Android 进程本身是 Linux 环境。
    Object.defineProperty(process, 'platform', {
        value: 'linux',
        configurable: true,
    });
    try {
        os.platform = () => 'linux';
    } catch {
        // os.platform 已随 process.platform 更新时无需处理。
    }
}

function installVirtualCwd(initialCwd) {
    let cwd = path.resolve(initialCwd || process.cwd());
    const originalStatSync = fs.statSync;
    try {
        Object.defineProperty(process, 'cwd', {
            value: () => cwd,
            configurable: true,
            writable: true,
        });
    } catch {
        process.cwd = () => cwd;
    }
    try {
        process.chdir = (directory) => {
            const next = path.resolve(cwd, String(directory || '.'));
            if (!originalStatSync(next).isDirectory()) {
                const error = new Error(`ENOTDIR: not a directory, chdir '${directory}'`);
                error.code = 'ENOTDIR';
                throw error;
            }
            cwd = next;
            process.env.PWD = cwd;
        };
    } catch {
        // Worker 的 process.chdir 属性不可写时保留只读 cwd。
    }

    const resolveRelative = (value) => (
        typeof value === 'string' && value && !path.isAbsolute(value)
            ? path.resolve(cwd, value)
            : value
    );
    const patch = (target, name, pathCount = 1) => {
        const original = target && target[name];
        if (typeof original !== 'function') {
            return;
        }
        target[name] = function patchedFsPath(first, ...rest) {
            if (pathCount >= 2 && rest.length > 0) {
                rest[0] = resolveRelative(rest[0]);
            }
            return original.call(this, resolveRelative(first), ...rest);
        };
    };
    const onePath = [
        'readFile', 'writeFile', 'appendFile', 'readdir', 'stat', 'lstat', 'mkdir',
        'rm', 'rmdir', 'unlink', 'open', 'access', 'realpath', 'readlink', 'truncate',
        'chmod', 'chown', 'createReadStream', 'createWriteStream',
        'readFileSync', 'writeFileSync', 'appendFileSync', 'readdirSync', 'statSync',
        'lstatSync', 'mkdirSync', 'rmSync', 'rmdirSync', 'unlinkSync', 'openSync',
        'accessSync', 'realpathSync', 'readlinkSync', 'truncateSync', 'chmodSync', 'chownSync',
    ];
    for (const name of onePath) {
        patch(fs, name);
    }
    for (const name of ['rename', 'renameSync', 'copyFile', 'copyFileSync']) {
        patch(fs, name, 2);
    }
    let fsPromises;
    try {
        fsPromises = require('node:fs/promises');
    } catch {
        fsPromises = fs.promises;
    }
    for (const name of [
        'readFile', 'writeFile', 'appendFile', 'readdir', 'stat', 'lstat', 'mkdir',
        'rm', 'rmdir', 'unlink', 'open', 'access', 'realpath', 'readlink', 'truncate',
        'chmod', 'chown',
    ]) {
        patch(fsPromises, name);
    }
    for (const name of ['rename', 'copyFile']) {
        patch(fsPromises, name, 2);
    }
    process.env.PWD = cwd;
}

function fail(error) {
    process.stderr.write(
        `${error && error.stack ? error.stack : error}\n`,
    );
    process.exitCode = 1;
}

// CLI 播放器把播放控制拆在 daemon、后台 worker 与 mpv 三层进程里。
// Android 的 Node 运行时不能 spawn 子进程，这里只在播放兼容层把 Unix socket
// 与 mpv 子进程映射成内存对象，由创建 Worker 的一方转发跨线程连接；原 CLI 无需修改。
function postWorkerMessage(type, payload = {}) {
    if (!parentPort) return;
    try {
        parentPort.postMessage({ type, ...payload });
    } catch {
        // Worker 已退出时忽略。
    }
}

const virtualNet = {
    instanceId: '',
    sequence: 0,
    servers: new Map(),
    sockets: new Map(),
    keepAlive: null,
};

function refreshVirtualNetKeepAlive() {
    if (virtualNet.servers.size > 0 || virtualNet.sockets.size > 0) {
        if (!virtualNet.keepAlive) {
            virtualNet.keepAlive = setInterval(() => {}, 60000);
        }
    } else if (virtualNet.keepAlive) {
        clearInterval(virtualNet.keepAlive);
        virtualNet.keepAlive = null;
    }
}

class VirtualSocket extends EventEmitter {
    constructor({ id = '', path: socketPath = '' } = {}) {
        super();
        this.id = id;
        this.path = socketPath;
        this.destroyed = false;
        this.connecting = false;
        this.paused = false;
        this.readable = true;
        this.writable = true;
        this._connected = false;
        this._remote = false;
        this._peer = null;
        this._outbox = [];
        this._pending = [];
        this._encoding = '';
        this._endQueued = false;
        this._endSent = false;
    }

    _send(data) {
        const buffer = Buffer.isBuffer(data) ? data : Buffer.from(String(data), 'utf8');
        if (this._peer) {
            this._peer._receive(buffer);
        } else if (this._remote) {
            postWorkerMessage('cli-net-data', {
                id: this.id,
                data: buffer.toString('base64'),
            });
        }
    }

    _receive(data) {
        if (this.destroyed) return;
        const buffer = Buffer.isBuffer(data) ? data : Buffer.from(String(data), 'utf8');
        const chunk = this._encoding ? buffer.toString(this._encoding) : buffer;
        if (this.paused || this.listenerCount('data') === 0) {
            this._pending.push(chunk);
            this.emit('readable');
            return;
        }
        this.emit('data', chunk);
    }

    _flushInbox() {
        while (!this.paused && this._pending.length && this.listenerCount('data') > 0) {
            this.emit('data', this._pending.shift());
        }
    }

    _flushOutbox() {
        if (!this._connected || this.destroyed) return;
        while (this._outbox.length) {
            this._send(this._outbox.shift());
        }
        if (this._endQueued) this._end();
    }

    _end() {
        if (this._endSent) return;
        this._endSent = true;
        this.writable = false;
        if (this._peer) {
            if (!this._peer.destroyed) this._peer.emit('end');
        } else if (this._remote) {
            postWorkerMessage('cli-net-end', { id: this.id });
        }
    }

    _closeRemote() {
        if (this.destroyed) return;
        this.destroyed = true;
        this.readable = false;
        this.writable = false;
        const peer = this._peer;
        this._peer = null;
        if (peer && !peer.destroyed) peer._closeRemote();
        if (virtualNet.sockets.get(this.id) === this) {
            virtualNet.sockets.delete(this.id);
        }
        refreshVirtualNetKeepAlive();
        this.emit('end');
        this.emit('close', false);
    }

    on(event, listener) {
        super.on(event, listener);
        if (event === 'data') {
            process.nextTick(() => this._flushInbox());
        }
        return this;
    }

    addListener(event, listener) {
        return this.on(event, listener);
    }

    write(chunk, encoding, callback) {
        if (this.destroyed) {
            const error = new Error('CLI socket 已关闭');
            if (typeof callback === 'function') callback(error);
            return false;
        }
        const done = typeof encoding === 'function' ? encoding : callback;
        const data = Buffer.isBuffer(chunk)
            ? chunk
            : Buffer.from(String(chunk), typeof encoding === 'string' ? encoding : 'utf8');
        if (!this._connected) this._outbox.push(data);
        else this._send(data);
        if (typeof done === 'function') process.nextTick(done);
        return true;
    }

    end(chunk, encoding, callback) {
        const done = typeof chunk === 'function'
            ? chunk
            : (typeof encoding === 'function' ? encoding : callback);
        if (chunk !== undefined && chunk !== null && typeof chunk !== 'function') {
            this.write(chunk, typeof encoding === 'string' ? encoding : undefined);
        }
        this._endQueued = true;
        if (this._connected) this._end();
        if (typeof done === 'function') process.nextTick(done);
        return this;
    }

    pause() {
        this.paused = true;
        return this;
    }

    resume() {
        this.paused = false;
        this._flushInbox();
        return this;
    }

    setEncoding(encoding) {
        this._encoding = encoding;
        return this;
    }

    setTimeout(_milliseconds, callback) {
        if (typeof callback === 'function') this.once('timeout', callback);
        return this;
    }

    setNoDelay() {
        return this;
    }

    setKeepAlive() {
        return this;
    }

    ref() {
        return this;
    }

    unref() {
        return this;
    }

    address() {
        return { address: this.path, family: 'UNIX', port: 0 };
    }

    destroy(error) {
        if (this.destroyed) return this;
        this.destroyed = true;
        this.readable = false;
        this.writable = false;
        const peer = this._peer;
        this._peer = null;
        if (peer && !peer.destroyed) {
            if (peer._remote) {
                peer._closeRemote();
            } else {
                peer.destroy();
            }
        }
        if (this._remote) {
            postWorkerMessage('cli-net-close', { id: this.id });
        }
        if (virtualNet.sockets.get(this.id) === this) {
            virtualNet.sockets.delete(this.id);
        }
        refreshVirtualNetKeepAlive();
        if (error && this.listenerCount('error') > 0) {
            this.emit('error', error);
        }
        this.emit('close', Boolean(error));
        return this;
    }
}

function unixSocketPathFromArgs(args) {
    for (const arg of args) {
        if (typeof arg === 'string' && arg.startsWith('/')) return arg;
        if (arg && typeof arg === 'object' && typeof arg.path === 'string'
            && arg.path.startsWith('/')
            && arg.port === undefined
            && arg.host === undefined
            && arg.hostname === undefined) {
            return arg.path;
        }
    }
    return '';
}

function flushVirtualSocket(socket, error = null) {
    if (!socket || socket.destroyed) return;
    socket.connecting = false;
    socket._connected = !error;
    if (error) {
        if (socket.listenerCount('error') > 0) socket.emit('error', error);
        socket.destroy();
        return;
    }
    socket.emit('connect');
    socket._flushOutbox();
}

function openRemoteVirtualConnection(id, socketPath) {
    const server = virtualNet.servers.get(socketPath);
    if (!server) {
        postWorkerMessage('cli-net-close', { id });
        return;
    }
    const socket = new VirtualSocket({ id, path: socketPath });
    socket._connected = true;
    socket._remote = true;
    virtualNet.sockets.set(id, socket);
    server.emit('connection', socket);
    postWorkerMessage('cli-net-opened', { id });
}

function installVirtualNetReceiver() {
    if (!parentPort) return;
    parentPort.on('message', (message) => {
        if (!message || typeof message !== 'object') return;
        if (message.type === 'cli-net-open') {
            openRemoteVirtualConnection(String(message.id || ''), String(message.path || ''));
            return;
        }
        const socket = virtualNet.sockets.get(String(message.id || ''));
        if (!socket) return;
        if (message.type === 'cli-net-connected') {
            flushVirtualSocket(socket);
        } else if (message.type === 'cli-net-error') {
            const error = new Error(String(message.message || 'CLI socket 连接失败'));
            error.code = String(message.code || 'ENOENT');
            flushVirtualSocket(socket, error);
        } else if (message.type === 'cli-net-data') {
            socket._receive(Buffer.from(String(message.data || ''), 'base64'));
        } else if (message.type === 'cli-net-end') {
            if (!socket.destroyed) socket.emit('end');
        } else if (message.type === 'cli-net-close') {
            socket._closeRemote();
        }
    });
}

function mpvSocketPath(args) {
    const values = Array.isArray(args) ? args.map((item) => String(item || '')) : [];
    for (let index = 0; index < values.length; index += 1) {
        const value = values[index];
        if (value.startsWith('--input-ipc-server=')) {
            return value.slice('--input-ipc-server='.length);
        }
        if (value === '--input-ipc-server' && index + 1 < values.length) {
            return values[index + 1];
        }
    }
    return '';
}

function createVirtualMpv(args) {
    const socketPath = mpvSocketPath(args);
    if (!socketPath) {
        throw new Error('CLI 播放拦截缺少 mpv IPC 地址');
    }

    const child = new EventEmitter();
    child.pid = Math.max(1, process.pid);
    child.spawnfile = 'mpv';
    child.spawnargs = Array.isArray(args) ? args.map(String) : [];
    child.stdin = new PassThrough();
    child.stdout = new PassThrough();
    child.stderr = new PassThrough();
    child.stdin.resume();
    child.stdout.resume();
    child.stderr.resume();
    child.killed = false;
    child.exitCode = null;
    child.signalCode = null;
    child.ref = () => child;
    child.unref = () => child;

    const sockets = new Set();
    let closed = false;
    const server = new net.Server();
    server.on('connection', (socket) => {
        sockets.add(socket);
        let buffer = '';
        socket.on('data', (chunk) => {
            buffer += outputText(chunk);
            let newline = buffer.indexOf('\n');
            while (newline >= 0) {
                const line = buffer.slice(0, newline).trim();
                buffer = buffer.slice(newline + 1);
                newline = buffer.indexOf('\n');
                if (!line) continue;
                let message = null;
                try {
                    message = JSON.parse(line);
                } catch {
                    continue;
                }
                if (!message || typeof message !== 'object') continue;
                const command = Array.isArray(message.command) ? message.command : [];
                const reply = { error: 'success' };
                if (Object.prototype.hasOwnProperty.call(message, 'request_id')) {
                    reply.request_id = message.request_id;
                }
                if (command[0] === 'loadfile') {
                    const url = String(command[1] || '').trim();
                    if (/^https?:\/\//i.test(url)) {
                        postWorkerMessage('cli-playback-url', { url });
                    } else {
                        reply.error = '无法识别播放地址';
                        const protocol = (() => {
                            const match = url.match(/^([A-Za-z][A-Za-z0-9+.-]*):/);
                            return match ? match[1].toLowerCase() : '';
                        })();
                        postWorkerMessage('cli-playback-error', {
                            message: protocol
                                ? `播放器收到的地址协议不受支持（${protocol}）`
                                : '播放器启动后没有收到媒体地址',
                        });
                    }
                } else if (command[0] === 'get_property') {
                    const name = String(command[1] || '');
                    if (name === 'time-pos' || name === 'duration') {
                        reply.data = 0;
                    } else if (name === 'pause' || name === 'core-idle') {
                        reply.data = false;
                    } else {
                        reply.data = '';
                    }
                }
                try {
                    socket.write(`${JSON.stringify(reply)}\n`);
                } catch {
                    // 连接已关闭时忽略回复。
                }
            }
        });
        socket.on('close', () => sockets.delete(socket));
        socket.on('error', () => sockets.delete(socket));
    });
    server.on('error', (error) => {
        postWorkerMessage('cli-playback-error', {
            message: String(error && error.message ? error.message : error),
        });
        if (child.listenerCount('error') > 0) {
            child.emit('error', error);
        }
    });
    server.listen(socketPath);

    const close = () => {
        if (closed) return;
        closed = true;
        for (const socket of sockets) {
            try {
                socket.destroy();
            } catch {
                // 连接可能已经关闭。
            }
        }
        sockets.clear();
        try {
            server.close();
        } catch {
            // server 尚未启动或已经关闭。
        }
        try {
            fs.rmSync(socketPath, { force: true });
        } catch {
            // 临时 socket 不存在时忽略。
        }
    };
    child.kill = () => {
        if (child.killed) return true;
        child.killed = true;
        close();
        setImmediate(() => {
            child.exitCode = 0;
            child.emit('exit', 0, null);
            child.emit('close', 0, null);
        });
        return true;
    };
    child.destroy = () => child.kill();
    return child;
}

function createDetachedPlayStub(command, args) {
    const child = new EventEmitter();
    child.pid = Math.max(1, process.pid + 1);
    child.spawnfile = String(command || 'node');
    child.spawnargs = Array.isArray(args) ? args.map(String) : [];
    child.stdin = new PassThrough();
    child.stdout = new PassThrough();
    child.stderr = new PassThrough();
    child.stdin.resume();
    child.stdout.resume();
    child.stderr.resume();
    child.killed = false;
    child.exitCode = null;
    child.signalCode = null;
    child.ref = () => child;
    child.unref = () => child;
    child.kill = () => {
        if (child.killed) return true;
        child.killed = true;
        process.nextTick(() => {
            child.exitCode = 0;
            child.emit('exit', 0, null);
            child.emit('close', 0, null);
        });
        return true;
    };
    child.destroy = () => child.kill();
    process.nextTick(() => {
        if (!child.killed) child.emit('spawn');
    });
    return child;
}

function isDetachedPlaySpawn(executable, args, options) {
    if (!options || options.detached !== true || !Array.isArray(args)) return false;
    const values = args.map((item) => String(item || ''));
    if (!values.includes('play')) return false;
    const nodeNames = new Set([
        'node',
        'nodejs',
        'nodejs-mobile',
        'node.exe',
        path.basename(process.execPath).toLowerCase(),
    ]);
    if (nodeNames.has(executable)) return true;
    return values.some((value) => (
        value.toLowerCase().includes('ncm-cli')
        || value.toLowerCase().includes('@music163')
    ));
}

function installPlaybackBridge(instanceId) {
    virtualNet.instanceId = String(instanceId || `worker-${process.pid}`);
    virtualNet.sequence = 0;
    virtualNet.servers.clear();
    virtualNet.sockets.clear();
    if (virtualNet.keepAlive) {
        clearInterval(virtualNet.keepAlive);
        virtualNet.keepAlive = null;
    }
    installVirtualNetReceiver();

    const originalSpawn = childProcess.spawn;
    childProcess.spawn = function patchedSpawn(command, args, options) {
        const executable = path.basename(String(command || '')).toLowerCase();
        if (executable === 'mpv' || executable === 'mpv.exe') {
            return createVirtualMpv(Array.isArray(args) ? args : []);
        }
        if (isDetachedPlaySpawn(executable, args, options)) {
            const env = {};
            if (options && options.env && typeof options.env === 'object') {
                for (const [key, value] of Object.entries(options.env)) {
                    if (typeof value === 'string') env[key] = value;
                }
            }
            postWorkerMessage('cli-playback-spawn', {
                args: args.slice(1).map((item) => String(item || '')),
                env,
                cwd: options && options.cwd ? String(options.cwd) : '',
            });
            return createDetachedPlayStub(command, args);
        }
        return originalSpawn.call(this, command, args, options);
    };

    const originalListen = net.Server.prototype.listen;
    net.Server.prototype.listen = function patchedListen(...args) {
        const socketPath = unixSocketPathFromArgs(args);
        if (!socketPath) {
            return originalListen.apply(this, args);
        }
        const callback = args.find((arg) => typeof arg === 'function') || null;
        try {
            if (virtualNet.servers.has(socketPath) && virtualNet.servers.get(socketPath) !== this) {
                const error = new Error(`listen EADDRINUSE: ${socketPath}`);
                error.code = 'EADDRINUSE';
                if (this.listenerCount('error') > 0) this.emit('error', error);
                return this;
            }
            fs.mkdirSync(path.dirname(socketPath), { recursive: true });
            fs.writeFileSync(socketPath, '');
        } catch {
            // 占位文件仅用于兼容 existsSync 检查。
        }
        this._virtualPath = socketPath;
        try {
            Object.defineProperty(this, 'listening', {
                value: true,
                writable: true,
                configurable: true,
            });
        } catch {
            // 运行时不支持覆盖 listening 时仍可正常工作。
        }
        virtualNet.servers.set(socketPath, this);
        refreshVirtualNetKeepAlive();
        postWorkerMessage('cli-net-listen', { path: socketPath });
        postWorkerMessage('cli-playback-listening', { path: socketPath });
        process.nextTick(() => {
            if (!this._virtualPath) return;
            this.emit('listening');
            if (typeof callback === 'function') callback();
        });
        return this;
    };

    const originalClose = net.Server.prototype.close;
    net.Server.prototype.close = function patchedClose(callback) {
        if (!this._virtualPath) {
            return originalClose.apply(this, arguments);
        }
        const socketPath = this._virtualPath;
        this._virtualPath = '';
        try {
            Object.defineProperty(this, 'listening', {
                value: false,
                writable: true,
                configurable: true,
            });
        } catch {
            // 忽略只读 listening 属性。
        }
        if (virtualNet.servers.get(socketPath) === this) {
            virtualNet.servers.delete(socketPath);
        }
        refreshVirtualNetKeepAlive();
        postWorkerMessage('cli-net-unlisten', { path: socketPath });
        try {
            if (fs.statSync(socketPath).isFile()) fs.rmSync(socketPath, { force: true });
        } catch {
            // 占位文件可能已被外部清理。
        }
        process.nextTick(() => {
            this.emit('close');
            if (typeof callback === 'function') callback();
        });
        return this;
    };

    const originalAddress = net.Server.prototype.address;
    net.Server.prototype.address = function patchedAddress() {
        if (this._virtualPath) return this._virtualPath;
        return originalAddress.apply(this, arguments);
    };

    const originalRef = net.Server.prototype.ref;
    net.Server.prototype.ref = function patchedRef() {
        if (this._virtualPath) return this;
        return typeof originalRef === 'function'
            ? originalRef.apply(this, arguments)
            : this;
    };

    const originalUnref = net.Server.prototype.unref;
    net.Server.prototype.unref = function patchedUnref() {
        if (this._virtualPath) return this;
        return typeof originalUnref === 'function'
            ? originalUnref.apply(this, arguments)
            : this;
    };

    const originalCreateConnection = net.createConnection;
    net.createConnection = function patchedCreateConnection(...args) {
        const socketPath = unixSocketPathFromArgs(args);
        if (!socketPath) {
            return originalCreateConnection.apply(this, args);
        }
        const connectListener = args.find((arg) => typeof arg === 'function') || null;
        const socket = new VirtualSocket({
            id: `${virtualNet.instanceId}:${++virtualNet.sequence}`,
            path: socketPath,
        });
        socket.connecting = true;
        virtualNet.sockets.set(socket.id, socket);
        refreshVirtualNetKeepAlive();
        if (typeof connectListener === 'function') {
            socket.once('connect', connectListener);
        }
        const localServer = virtualNet.servers.get(socketPath);
        if (localServer) {
            const serverSocket = new VirtualSocket({ path: socketPath });
            serverSocket._connected = true;
            socket._peer = serverSocket;
            serverSocket._peer = socket;
            process.nextTick(() => {
                if (!localServer._virtualPath || socket.destroyed) return;
                localServer.emit('connection', serverSocket);
                flushVirtualSocket(socket);
            });
        } else {
            socket._remote = true;
            postWorkerMessage('cli-net-connect', { id: socket.id, path: socketPath });
        }
        return socket;
    };
    net.connect = net.createConnection;
}

let stdinStream = null;

function start(config) {
    const {
        cliPath = '',
        evalCode = '',
        evalMode = false,
        args = [],
        argv0 = '',
        env = {},
        commandName = '',
        home = '',
        tmpdir = '',
        cwd = '',
        playbackBridge = false,
        instanceId = '',
    } = config || {};

    for (const [key, value] of Object.entries(env)) {
        if (typeof value === 'string') {
            process.env[key] = value;
        }
    }
    if (home) {
        const configHome = path.join(home, '.config');
        fs.mkdirSync(configHome, { recursive: true });
        if (/^[A-Za-z0-9][A-Za-z0-9._-]*$/.test(commandName)) {
            fs.mkdirSync(path.join(configHome, commandName), { recursive: true });
        }
        process.env.HOME = home;
        process.env.XDG_CONFIG_HOME = configHome;
        os.homedir = () => home;
    }
    const tempDirectory = tmpdir || process.env.TMPDIR || '';
    if (tempDirectory) {
        fs.mkdirSync(tempDirectory, { recursive: true });
        process.env.TMPDIR = tempDirectory;
        process.env.TMP = tempDirectory;
        process.env.TEMP = tempDirectory;
        os.tmpdir = () => tempDirectory;
    }

    installVirtualCwd(cwd || home || process.cwd());
    presentLinuxPlatform();
    if (playbackBridge === true) {
        installPlaybackBridge(instanceId);
    }

    stdinStream = new PassThrough();
    stdinStream.isTTY = true;
    stdinStream.isRaw = false;
    const stdinListening = () => stdinStream.isRaw
        || stdinStream.listenerCount('readable') > 0
        || (stdinStream.listenerCount('data') > 0 && !stdinStream.isPaused());
    const refreshParentPortRef = () => {
        if (!parentPort || typeof parentPort.ref !== 'function'
            || typeof parentPort.unref !== 'function') {
            return;
        }
        if (stdinListening() || stdinStream.isRaw) {
            parentPort.ref();
        } else {
            parentPort.unref();
        }
    };
    stdinStream.setRawMode = (mode) => {
        stdinStream.isRaw = Boolean(mode);
        setImmediate(refreshParentPortRef);
        return stdinStream;
    };
    stdinStream.on('newListener', (event) => {
        if ((event === 'data' || event === 'readable') && parentPort?.ref) {
            setImmediate(refreshParentPortRef);
        }
    });
    stdinStream.on('removeListener', (event) => {
        if (event === 'data' || event === 'readable') {
            setImmediate(refreshParentPortRef);
        }
    });
    stdinStream.on('pause', refreshParentPortRef);
    stdinStream.on('resume', refreshParentPortRef);
    stdinStream.on('end', refreshParentPortRef);
    stdinStream.on('close', refreshParentPortRef);
    try {
        Object.defineProperty(process, 'stdin', {
            value: stdinStream,
            configurable: true,
            writable: true,
        });
    } catch {
        // 某些运行时不允许替换 process.stdin；交互式输入会被忽略。
    }
    for (const stream of [process.stdout, process.stderr]) {
        if (!stream) continue;
        try {
            Object.defineProperty(stream, 'isTTY', {
                value: true,
                configurable: true,
            });
            Object.defineProperty(stream, 'columns', {
                value: 100,
                writable: true,
                configurable: true,
            });
            Object.defineProperty(stream, 'rows', {
                value: 40,
                writable: true,
                configurable: true,
            });
        } catch {
            // 只读流对象保留默认属性。
        }
    }
    const executable = argv0 || cliPath || 'node';
    process.argv = evalMode
        ? [process.argv[0] || 'node', ...args]
        : [process.argv[0] || 'node', executable, ...args];

    if (evalCode) {
        try {
            eval(evalCode);
        } catch (error) {
            fail(error);
        }
        refreshParentPortRef();
        return;
    }
    if (!cliPath) {
        fail(new Error('终端 worker 缺少入口脚本'));
        refreshParentPortRef();
        return;
    }
    try {
        try {
            require(cliPath);
        } catch (error) {
            if (error && error.code === 'ERR_REQUIRE_ESM') {
                import(pathToFileURL(cliPath).href)
                    .then(() => refreshParentPortRef())
                    .catch((importError) => {
                        fail(importError);
                        refreshParentPortRef();
                    });
                return;
            }
            throw error;
        }
    } catch (error) {
        fail(error);
    }
    refreshParentPortRef();
}

if (!parentPort) {
    process.stderr.write('终端 worker parentPort 不可用\n');
    process.exitCode = 1;
} else {
    let started = false;
    parentPort.on('message', (message) => {
        if (!started) {
            started = true;
            start(message);
            return;
        }
        if (!message || !stdinStream) {
            return;
        }
        if (message.type === 'env-input') {
            stdinStream.write(String(message.data || ''));
        } else if (message.type === 'env-input-end') {
            stdinStream.end();
        }
    });
}
