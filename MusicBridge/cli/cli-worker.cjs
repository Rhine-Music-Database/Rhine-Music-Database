// Agent 终端环境的 JavaScript worker：Node 进程内执行 npm、CLI、node 脚本和
// 用户安装的全局 bin，避免 Android 禁止的 child_process.spawn。
//
// nodejs-mobile 会丢弃 Worker 的 workerData/env，配置通过 parentPort 首帧消息传入：
//  - cliPath/evalCode/args/argv0：要执行的 JS 入口或代码；
//  - env/cwd/home/tmpdir：终端环境的变量与目录。
const path = require('node:path');
const fs = require('node:fs');
const os = require('node:os');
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
