// ncm-cli 的 worker 进程包装：Node 进程内跑 CLI，避免 Android 上被禁止的 spawn。
//
//  - `workerData.args`：除 CLI 名以外的 argv；
//  - `workerData.home`：ncm-cli 的 HOME 根（凭证只进这里，不进日志）；
//  - `workerData.cliPath`：ncm-cli 的 dist/index.js 绝对路径。
// CLI 结束（含 process.exit）时 worker 自然退出；长驻命令（login/play）由
// 外层通过 terminate 取消。
const path = require('node:path');
const fs = require('node:fs');
const os = require('node:os');
const { workerData } = require('node:worker_threads');

const {
    args = [],
    home = '',
    cliPath = '',
    tmpdir = '',
} = workerData || {};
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
process.argv = [process.argv[0] || 'node', cliPath || 'ncm-cli', ...args];
try {
    require(cliPath);
} catch (error) {
    process.stderr.write(
        `ncm-cli worker error: ${error && error.stack ? error.stack : error}\n`,
    );
    process.exitCode = 1;
}
