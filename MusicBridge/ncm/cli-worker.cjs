// ncm-cli 的 worker 进程包装：Node 进程内跑 CLI，避免 Android 上被禁止的 spawn。
//
// nodejs-mobile 会丢弃 Worker 的 workerData/env，因此配置通过 parentPort 首帧
// 消息传入（与现有插件控制 worker 的通信方式一致）：
//  - `args`：除 CLI 名以外的 argv；
//  - `home`：ncm-cli 的 HOME 根（凭证只进这里，不进日志）；
//  - `cliPath`：ncm-cli 的 dist/index.js 绝对路径；
//  - `tmpdir`：移动端可写临时目录。
// CLI 结束（含 process.exit）时 worker 自然退出；长驻命令（login/play）由
// 外层通过 terminate 取消。
const path = require('node:path');
const fs = require('node:fs');
const os = require('node:os');
const { parentPort } = require('node:worker_threads');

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
            parentPort.postMessage({ type: 'ncm-cli-output', stream, data });
        }
        const done = typeof encoding === 'function' ? encoding : callback;
        if (typeof done === 'function') {
            done();
        }
        return true;
    };
}

if (parentPort) {
    // ncm-cli 写完 stdout 后会立即 process.exit；Worker 的异步 stdout 会丢，
    // 通过 parentPort 同步回传实际输出（PTY 下终端写是同步的，所以本机看不出）。
    process.stdout.write = capture('stdout');
    process.stderr.write = capture('stderr');
}

function presentLinuxPlatform() {
    if (process.platform !== 'android') {
        return;
    }
    // ncm-cli 0.1.7 只识别 darwin/linux/win32，Android 会直接 Unsupported platform。
    // 这里只影响隔离的 CLI worker；App 主进程和插件仍保留真实 android 平台。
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

function start(config) {
    const {
        args = [],
        home = '',
        cliPath = '',
        tmpdir = '',
    } = config || {};
    if (!cliPath) {
        process.stderr.write('ncm-cli worker config missing cliPath\n');
        process.exitCode = 1;
        return;
    }
    if (home) {
        const configHome = path.join(home, '.config');
        fs.mkdirSync(path.join(configHome, 'ncm-cli'), { recursive: true });
        process.env.HOME = home;
        process.env.XDG_CONFIG_HOME = configHome;
        // nodejs-mobile Worker 的 C 层环境可能不跟随 process.env，直接覆盖内置函数。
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
    presentLinuxPlatform();
    process.argv = [process.argv[0] || 'node', cliPath, ...args];
    try {
        require(cliPath);
    } catch (error) {
        process.stderr.write(
            `ncm-cli worker error: ${error && error.stack ? error.stack : error}\n`,
        );
        process.exitCode = 1;
    }
}

if (!parentPort) {
    process.stderr.write('ncm-cli worker parentPort unavailable\n');
    process.exitCode = 1;
} else {
    parentPort.once('message', (config) => {
        start(config);
    });
}
