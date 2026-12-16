// 通用 Agent 终端环境（行动模式内置，非插件）。
//
// 目标：
//  * 为本地 Agent（OpenClaw 等）提供一个隔离的 Node/npm 终端环境；
//  * APK 不预装具体 CLI，首次使用 npm 时自举真实 npm 10 运行时；
//  * 用户可以在终端中安装并执行任意 JS CLI，命令输出经 parentPort 流式回传，
//    不依赖 Android 子进程。
//
// 安全约束：文件操作限制在应用私有环境根目录内；凭证/密钥不写日志；
// npm 生命周期脚本禁用（nodejs-mobile 无法 spawn 子进程），包源码仍按原样安装。
const crypto = require('node:crypto');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { EventEmitter } = require('node:events');
const { extractTarGz } = require('./tar.cjs');
const { normalizeLyrics } = require('../lyrics-format.cjs');

const NPM_RUNTIME_VERSION = '10.9.4';
const NPM_RUNTIME_INTEGRITY =
    'sha512-OnUG836FwboQIbqtefDNlyR0gTHzIfwRfE3DuiNewBvnMnWEpB0VEXwBlFVgqpNzIgYo/MHh3d2Hel/pszapAA==';
const MAX_JOB_OUTPUT = 2 * 1024 * 1024;
const MAX_BACKEND_OUTPUT = 8 * 1024 * 1024;
const BACKEND_TIMEOUT_MS = 30000;
const SWCO_LOCK_NAME = '1.lock';

const BUILTIN_NAMES = new Set([
    ':', '.', '[', 'base64', 'basename', 'bash', 'cat', 'cd', 'chmod', 'clear',
    'command', 'cp', 'curl', 'cut', 'date', 'diff', 'dirname', 'du', 'echo',
    'egrep', 'env', 'eval', 'exec', 'export', 'false', 'fgrep', 'file', 'find',
    'grep', 'head', 'help', 'hostname', 'id', 'less', 'ln', 'ls', 'md5sum',
    'mkdir', 'more', 'mv', 'nl', 'node', 'npm', 'npx', 'printenv', 'printf',
    'pwd', 'readlink', 'realpath', 'reset', 'rev', 'rm', 'rmdir', 'sed', 'seq',
    'set', 'sha1sum', 'sha256sum', 'sh', 'sleep', 'sort', 'source', 'stat', 'tac',
    'swco', 'tail', 'tee', 'test', 'touch', 'tr', 'tree', 'true', 'truncate', 'type',
    'uname', 'uniq', 'unset', 'wc', 'wget', 'which', 'whoami', 'xargs',
]);

/** 统一解析 HOME 根：App 内必须落私有数据目录，不能信 Android 的 os.homedir()。 */
function resolveHome(configHome, env = process.env, platform = process.platform) {
    const explicit = configHome || env.RHINE_CLI_HOME || env.RHINE_AGENT_HOME;
    if (typeof explicit === 'string' && explicit.trim()) {
        return explicit;
    }
    if (platform === 'android') {
        const tmp = typeof env.TMPDIR === 'string' ? env.TMPDIR : '';
        if (tmp) {
            const appRoot = path.dirname(path.dirname(tmp));
            return path.join(appRoot, 'files', 'plugin-data', 'cli');
        }
    }
    return os.homedir();
}

function ensureDirectory(directory) {
    fs.mkdirSync(directory, { recursive: true });
}

function canonicalDirectory(directory) {
    ensureDirectory(directory);
    try {
        return fs.realpathSync(directory);
    } catch {
        return path.resolve(directory);
    }
}

function isInside(root, target) {
    const relative = path.relative(path.resolve(root), path.resolve(target));
    return relative === '' || (!relative.startsWith('..') && !path.isAbsolute(relative));
}

function isAllowedPath(shell, target) {
    const resolved = path.resolve(target);
    return isInside(shell.home, resolved)
        || (typeof shell.tmpdir === 'string' && shell.tmpdir && isInside(shell.tmpdir, resolved))
        || resolved === '/dev/null';
}

function resolveEnvPath(shell, raw, { mustExist = false } = {}) {
    let value = String(raw === undefined || raw === null || raw === '' ? '.' : raw);
    if (value === '~') {
        value = shell.home;
    } else if (value.startsWith('~/')) {
        value = path.join(shell.home, value.slice(2));
    }
    const resolved = path.isAbsolute(value)
        ? path.resolve(value)
        : path.resolve(shell.cwd, value);
    if (!isAllowedPath(shell, resolved)) {
        throw new Error(`路径超出终端环境根目录：${raw}`);
    }
    if (mustExist && !fs.existsSync(resolved)) {
        throw new Error(`路径不存在：${raw}`);
    }
    return resolved;
}

function createInitialEnv(home, tmpdir) {
    const bin = path.join(home, '.npm-global', 'bin');
    const localBin = path.join(home, '.local', 'bin');
    const homeBin = path.join(home, 'bin');
    const registry = process.env.RHINE_NPM_REGISTRY
        || process.env.npm_config_registry
        || 'https://registry.npmmirror.com';
    return {
        HOME: home,
        PWD: home,
        OLDPWD: '',
        XDG_CONFIG_HOME: path.join(home, '.config'),
        XDG_CACHE_HOME: path.join(home, '.cache'),
        XDG_DATA_HOME: path.join(home, '.local', 'share'),
        TMPDIR: tmpdir,
        TMP: tmpdir,
        TEMP: tmpdir,
        USER: 'rhine',
        LOGNAME: 'rhine',
        SHELL: 'sh',
        TERM: 'xterm-256color',
        COLORTERM: 'truecolor',
        LANG: 'C.UTF-8',
        PAGER: 'cat',
        '?': '0',
        '$': String(process.pid),
        PATH: [bin, localBin, homeBin].join(path.delimiter),
        npm_config_prefix: path.join(home, '.npm-global'),
        npm_config_cache: path.join(home, '.npm'),
        npm_config_registry: registry,
        npm_config_ignore_scripts: 'true',
        npm_config_audit: 'false',
        npm_config_fund: 'false',
        npm_config_update_notifier: 'false',
        npm_config_color: 'false',
        RHINE_AGENT_ENV: '1',
        RHINE_AGENT_HOME: home,
    };
}

/** 把一行命令拆成 shell token（支持引号、转义、管道和重定向运算符）。 */
function tokenizeShell(input) {
    const tokens = [];
    let current = null;
    let quote = null;
    let escaped = false;
    const source = String(input || '');
    const startWord = () => {
        if (!current) current = { segments: [], started: false };
        current.started = true;
    };
    const addSegment = (text, activeQuote) => {
        if (!text) return;
        startWord();
        const last = current.segments[current.segments.length - 1];
        if (last && last.quote === activeQuote) {
            last.text += text;
        } else {
            current.segments.push({ quote: activeQuote, text });
        }
    };
    const endWord = () => {
        if (current && current.started) {
            tokens.push({ type: 'word', segments: current.segments });
        }
        current = null;
    };

    let index = 0;
    while (index < source.length) {
        const character = source[index];
        const next = source[index + 1];
        if (escaped) {
            if (character === '\n') {
                escaped = false;
                index += 1;
                continue;
            }
            addSegment(character, '\\');
            escaped = false;
            index += 1;
            continue;
        }
        if (quote === "'") {
            if (character === "'") {
                quote = null;
            } else {
                addSegment(character, "'");
            }
            index += 1;
            continue;
        }
        if (quote === '"') {
            if (character === '"') {
                quote = null;
                index += 1;
                continue;
            }
            if (character === '\\' && next === '\n') {
                index += 2;
                continue;
            }
            if (character === '\\' && next && '"\\$`'.includes(next)) {
                addSegment(next, '\\');
                index += 2;
                continue;
            }
            addSegment(character, '"');
            index += 1;
            continue;
        }
        if (character === '\\') {
            escaped = true;
            startWord();
            index += 1;
            continue;
        }
        if (character === "'" || character === '"') {
            quote = character;
            startWord();
            index += 1;
            continue;
        }
        if (character === '#' && !current) {
            while (index < source.length && source[index] !== '\n') index += 1;
            continue;
        }
        if (/\s/.test(character)) {
            endWord();
            const previous = tokens[tokens.length - 1];
            const continuation = !previous || (
                previous.type === 'operator'
                && ['|', '&&', '||', '>', '>>', '<', '2>', '2>>', '&>', '&>>', '2>&1']
                    .includes(previous.value)
            );
            if ((character === '\n' || character === '\r')
                && !continuation
                && previous?.value !== ';') {
                tokens.push({ type: 'operator', value: ';' });
            }
            index += 1;
            continue;
        }
        if (character === '&' && next === '&') {
            endWord();
            tokens.push({ type: 'operator', value: '&&' });
            index += 2;
            continue;
        }
        if (character === '|' && next === '|') {
            endWord();
            tokens.push({ type: 'operator', value: '||' });
            index += 2;
            continue;
        }
        if (character === '|') {
            endWord();
            tokens.push({ type: 'operator', value: '|' });
            index += 1;
            continue;
        }
        if (character === ';') {
            endWord();
            tokens.push({ type: 'operator', value: ';' });
            index += 1;
            continue;
        }
        if ((character === '1' || character === '2') && next === '>' && !current) {
            endWord();
            if (source[index + 2] === '&' && source[index + 3] === '1') {
                tokens.push({ type: 'operator', value: `${character}>&1` });
                index += 4;
                continue;
            }
            const op = source[index + 2] === '>'
                ? `${character}>>`
                : `${character}>`;
            tokens.push({ type: 'operator', value: op });
            index += op.length;
            continue;
        }
        if (character === '&' && next === '>' && !current) {
            const op = source[index + 2] === '>' ? '&>>' : '&>';
            endWord();
            tokens.push({ type: 'operator', value: op });
            index += op.length;
            continue;
        }
        if (character === '>' && next === '>') {
            endWord();
            tokens.push({ type: 'operator', value: '>>' });
            index += 2;
            continue;
        }
        if (character === '>' || character === '<') {
            endWord();
            tokens.push({ type: 'operator', value: character });
            index += 1;
            continue;
        }
        addSegment(character, null);
        index += 1;
    }
    if (escaped) addSegment('\\', '\\');
    if (quote) throw new Error('命令引号未闭合');
    endWord();
    return tokens;
}

function expandText(text, env) {
    return text.replace(
        /\$(?:(\?|\$)|(\{([A-Za-z_][A-Za-z0-9_]*)(?::-([^}]*))?\})|([A-Za-z_][A-Za-z0-9_]*))/g,
        (_match, special, _bracedWhole, braced, fallback, bare) => {
            if (special === '?') return env['?'] ?? '0';
            if (special === '$') return env.$ ?? '';
            const name = braced || bare;
            const value = env[name];
            if (value === undefined && fallback !== undefined) return fallback;
            return value ?? '';
        },
    );
}

function expandWord(word, env) {
    let result = '';
    for (const segment of word.segments || []) {
        if (segment.quote === null || segment.quote === '"') {
            result += expandText(segment.text, env);
        } else {
            result += segment.text;
        }
    }
    const first = (word.segments || [])[0];
    if (first && first.quote === null && result.startsWith('~')) {
        if (result === '~') {
            result = env.HOME || '';
        } else if (result.startsWith('~/')) {
            result = `${env.HOME || ''}${result.slice(1)}`;
        }
    }
    return result;
}

function hasUnquotedGlob(word) {
    return (word.segments || []).some(
        (segment) => segment.quote === null && /[*?\[]/.test(segment.text),
    );
}

function globSegmentRegex(segment, { caseInsensitive = false } = {}) {
    let source = '';
    for (let index = 0; index < segment.length; index += 1) {
        const character = segment[index];
        if (character === '*') {
            source += '.*';
        } else if (character === '?') {
            source += '.';
        } else if (character === '[') {
            const close = segment.indexOf(']', index + 1);
            if (close > index + 1) {
                const body = segment.slice(index + 1, close).replace(/^!/, '^');
                source += `[${body}]`;
                index = close;
            } else {
                source += '\\[';
            }
        } else {
            source += character.replace(/[\\^$.*+?()[\]{}|]/g, '\\$&');
        }
    }
    return new RegExp(`^${source}$`, caseInsensitive ? 'i' : '');
}

function expandGlob(shell, rawPattern) {
    const pattern = String(rawPattern || '');
    if (!/[*?\[]/.test(pattern)) return [pattern];
    const absolute = path.isAbsolute(pattern)
        ? path.resolve(pattern)
        : path.resolve(shell.cwd, pattern);
    if (!isAllowedPath(shell, absolute)) return [pattern];
    const parts = absolute.split(path.sep).filter(Boolean);
    let prefix = path.sep;
    let startIndex = 0;
    while (startIndex < parts.length && !/[*?\[]/.test(parts[startIndex])) {
        prefix = path.join(prefix, parts[startIndex]);
        startIndex += 1;
    }
    try {
        if (!fs.existsSync(prefix) || !fs.statSync(prefix).isDirectory()) return [pattern];
    } catch {
        return [pattern];
    }
    let candidates = [prefix];
    for (let partIndex = startIndex; partIndex < parts.length; partIndex += 1) {
        const segment = parts[partIndex];
        const matcher = globSegmentRegex(segment);
        const next = [];
        for (const candidate of candidates) {
            let names;
            try {
                names = fs.readdirSync(candidate);
            } catch {
                continue;
            }
            for (const entry of names) {
                if (entry.startsWith('.') && !segment.startsWith('.')) continue;
                if (!matcher.test(entry)) continue;
                const full = path.join(candidate, entry);
                if (partIndex < parts.length - 1) {
                    try {
                        if (!fs.statSync(full).isDirectory()) continue;
                    } catch {
                        continue;
                    }
                }
                next.push(full);
            }
        }
        candidates = next;
        if (!candidates.length) break;
    }
    if (!candidates.length) return [pattern];
    candidates.sort();
    return candidates.map((candidate) => (
        path.isAbsolute(pattern)
            ? candidate
            : path.relative(shell.cwd, candidate) || '.'
    ));
}

function parseShell(tokens) {
    const chains = [];
    let pipeline = [];
    let stage = { argv: [], redirects: [] };
    let pendingRedirect = null;
    let trailingPipe = false;
    const redirectOps = new Set(['>', '>>', '<', '2>', '2>>', '&>', '&>>']);

    const finishStage = () => {
        if (pendingRedirect) throw new Error('重定向目标缺失');
        if (stage.redirects.length && !stage.argv.length) throw new Error('重定向缺少命令');
        if (stage.argv.length || stage.redirects.length) pipeline.push(stage);
        stage = { argv: [], redirects: [] };
    };
    const finishChain = (connector) => {
        if (trailingPipe) throw new Error('管道右侧缺少命令');
        finishStage();
        if (!pipeline.length) {
            if (connector === ';') return;
            throw new Error('命令不完整');
        }
        chains.push({ pipeline, next: connector || null });
        pipeline = [];
        trailingPipe = false;
    };

    for (const token of tokens) {
        if (token.type === 'word') {
            if (pendingRedirect) {
                stage.redirects.push({ op: pendingRedirect, target: token });
                pendingRedirect = null;
            } else {
                stage.argv.push(token);
                trailingPipe = false;
            }
            continue;
        }
        const operator = token.value;
        if (redirectOps.has(operator)) {
            if (pendingRedirect) throw new Error('重定向目标缺失');
            pendingRedirect = operator;
            continue;
        }
        if (operator === '2>&1') {
            if (!stage.argv.length) throw new Error('重定向缺少命令');
            stage.redirects.push({ op: operator, target: null });
            continue;
        }
        if (operator === '|') {
            if (!stage.argv.length) throw new Error('管道两侧缺少命令');
            finishStage();
            trailingPipe = true;
            continue;
        }
        finishChain(operator);
    }
    if (pendingRedirect) throw new Error('重定向目标缺失');
    if (trailingPipe) throw new Error('管道右侧缺少命令');
    finishStage();
    if (pipeline.length) {
        chains.push({ pipeline, next: null });
    } else if (chains.length && ['&&', '||'].includes(chains[chains.length - 1].next)) {
        throw new Error('命令不完整');
    }
    if (chains.length && chains[chains.length - 1].next === ';') {
        chains[chains.length - 1].next = null;
    }
    return chains;
}

function createWorkerRunner({
    home,
    tmpdir = process.env.TMPDIR || path.join(home, '.tmp'),
} = {}) {
    const { Worker } = require('node:worker_threads');
    const workerScript = path.join(__dirname, 'cli-worker.cjs');
    const virtualServers = new Map();
    const virtualPeers = new Map();

    // 播放兼容层的虚拟 Unix socket 代理：Worker 报出监听路径，连接与数据在父线程中转。
    function sendVirtualMessage(target, message) {
        if (!target || typeof target.postMessage !== 'function') return;
        try {
            target.postMessage(message);
        } catch {
            // Worker 已退出时丢弃消息。
        }
    }

    function handleVirtualNetMessage(child, message) {
        const type = String(message.type || '');
        const id = String(message.id || '');
        if (type === 'cli-net-listen') {
            const socketPath = String(message.path || '');
            if (socketPath) virtualServers.set(socketPath, child);
            return;
        }
        if (type === 'cli-net-unlisten') {
            const socketPath = String(message.path || '');
            if (socketPath && virtualServers.get(socketPath) === child) {
                virtualServers.delete(socketPath);
            }
            return;
        }
        if (type === 'cli-net-connect') {
            const socketPath = String(message.path || '');
            const owner = virtualServers.get(socketPath);
            if (!id || !owner) {
                sendVirtualMessage(child, {
                    type: 'cli-net-error',
                    id,
                    code: 'ENOENT',
                    message: `connect ENOENT ${socketPath}`,
                });
                return;
            }
            virtualPeers.set(id, { client: child, server: owner });
            sendVirtualMessage(owner, { type: 'cli-net-open', id, path: socketPath });
            return;
        }
        if (type === 'cli-net-opened') {
            const peer = virtualPeers.get(id);
            if (peer) {
                sendVirtualMessage(peer.client, { type: 'cli-net-connected', id });
            }
            return;
        }
        if (type === 'cli-net-data' || type === 'cli-net-end') {
            const peer = virtualPeers.get(id);
            if (!peer) return;
            const target = peer.client === child ? peer.server : peer.client;
            sendVirtualMessage(target, message);
            return;
        }
        if (type === 'cli-net-close') {
            const peer = virtualPeers.get(id);
            if (!peer) return;
            const target = peer.client === child ? peer.server : peer.client;
            sendVirtualMessage(target, { type: 'cli-net-close', id });
            virtualPeers.delete(id);
        }
    }

    function spawn(config = {}) {
        const instanceId = crypto.randomUUID();
        const worker = new Worker(workerScript, {
            stdout: true,
            stderr: true,
        });
        const child = new EventEmitter();
        child.stdout = new EventEmitter();
        child.stderr = new EventEmitter();
        child.on('close', () => {});
        worker.on('message', (message) => {
            if (message && message.type === 'env-output') {
                const stream = message.stream === 'stderr' ? child.stderr : child.stdout;
                stream.emit('data', String(message.data || ''));
                return;
            }
            if (message && typeof message.type === 'string'
                && message.type.startsWith('cli-net-')) {
                handleVirtualNetMessage(child, message);
                return;
            }
            if (message && typeof message === 'object') {
                child.emit('message', message);
            }
        });
        if (worker.stdout) {
            worker.stdout.on('data', (chunk) => child.stdout.emit('data', chunk));
        }
        if (worker.stderr) {
            worker.stderr.on('data', (chunk) => child.stderr.emit('data', chunk));
        }
        worker.on('exit', (code) => {
            for (const [socketPath, owner] of virtualServers) {
                if (owner === child) virtualServers.delete(socketPath);
            }
            for (const [id, peer] of virtualPeers) {
                if (peer.client !== child && peer.server !== child) continue;
                const other = peer.client === child ? peer.server : peer.client;
                sendVirtualMessage(other, { type: 'cli-net-close', id });
                virtualPeers.delete(id);
            }
            child.emit('close', code ?? -1);
        });
        worker.on('error', (error) => child.emit('error', error));
        child.kill = () => worker.terminate().catch(() => {});
        child.postMessage = (message) => {
            try {
                worker.postMessage(message);
            } catch {
                // worker 已退出时丢弃消息。
            }
        };
        child.write = (data) => {
            try {
                worker.postMessage({ type: 'env-input', data: String(data || '') });
            } catch {
                // worker 已退出时丢弃输入。
            }
        };
        child.endInput = () => {
            try {
                worker.postMessage({ type: 'env-input-end' });
            } catch {
                // worker 已退出时忽略。
            }
        };
        worker.postMessage({
            cliPath: config.cliPath || '',
            evalCode: config.evalCode || '',
            evalMode: config.evalMode === true,
            args: config.args || [],
            argv0: config.argv0 || '',
            commandName: config.commandName || '',
            env: config.env || {},
            home,
            tmpdir,
            cwd: config.cwd || home,
            playbackBridge: config.playbackBridge === true,
            instanceId,
        });
        return child;
    }
    return { home, tmpdir, spawn };
}

function createDefaultRunner(configHome) {
    const home = canonicalDirectory(resolveHome(configHome));
    const tmpdir = canonicalDirectory(process.env.TMPDIR || path.join(home, '.tmp'));
    return createWorkerRunner({ home, tmpdir });
}

function createJob() {
    return {
        id: crypto.randomUUID(),
        output: '',
        done: false,
        exitCode: null,
        activeChild: null,
        cancelled: false,
        pendingClear: false,
        truncated: false,
        append(text) {
            if (!text) return;
            const value = String(text);
            if (this.output.length >= MAX_JOB_OUTPUT) {
                if (!this.truncated) {
                    this.truncated = true;
                    this.output += '\n[输出过长，已截断]\n';
                }
                return;
            }
            const remaining = MAX_JOB_OUTPUT - this.output.length;
            this.output += value.length > remaining ? value.slice(0, remaining) : value;
            if (value.length > remaining) {
                this.truncated = true;
                this.output += '\n[输出过长，已截断]\n';
            }
        },
    };
}

function waitChild(child) {
    return new Promise((resolve) => {
        let settled = false;
        const finish = (code) => {
            if (settled) return;
            settled = true;
            resolve(typeof code === 'number' ? code : 1);
        };
        child.once('error', () => finish(1));
        child.once('close', finish);
    });
}

function resolveExecutableCandidate(shell, candidate, display = candidate) {
    let stat;
    try {
        if (!fs.existsSync(candidate)) return null;
        stat = fs.statSync(candidate);
    } catch {
        return null;
    }
    if (!stat.isFile()) return null;
    let real;
    try {
        real = fs.realpathSync(candidate);
    } catch {
        real = path.resolve(candidate);
    }
    if (!isInside(shell.home, real)) return null;
    return { path: real, display };
}

function isDirectoryInside(home, candidate) {
    try {
        if (!fs.existsSync(candidate) || !fs.statSync(candidate).isDirectory()) return false;
        return isInside(home, fs.realpathSync(candidate));
    } catch {
        return false;
    }
}

function listGlobalPackageDirs(nodeModulesDir, home) {
    const packages = [];
    let entries;
    try {
        entries = fs.readdirSync(nodeModulesDir);
    } catch {
        return packages;
    }
    for (const entry of entries) {
        if (!entry || entry.startsWith('.')) continue;
        const first = path.join(nodeModulesDir, entry);
        if (!isDirectoryInside(home, first)) continue;
        if (!entry.startsWith('@')) {
            packages.push(first);
            continue;
        }
        let scoped;
        try {
            scoped = fs.readdirSync(first);
        } catch {
            continue;
        }
        for (const child of scoped) {
            if (!child || child.startsWith('.')) continue;
            const second = path.join(first, child);
            if (isDirectoryInside(home, second)) packages.push(second);
        }
    }
    return packages;
}

function findBinInPackageDirs(shell, roots, name) {
    const seen = new Set();
    for (const root of roots) {
        const resolvedRoot = path.resolve(root);
        if (seen.has(resolvedRoot)) continue;
        seen.add(resolvedRoot);
        for (const packageDir of listGlobalPackageDirs(resolvedRoot, shell.home)) {
            const manifestPath = path.join(packageDir, 'package.json');
            let manifest;
            try {
                manifest = JSON.parse(fs.readFileSync(manifestPath, 'utf8'));
            } catch {
                continue;
            }
            let binMap = manifest && manifest.bin;
            if (typeof binMap === 'string') {
                const packageName = typeof manifest.name === 'string'
                    && manifest.name
                    ? manifest.name
                    : path.basename(packageDir);
                const command = packageName.slice(packageName.lastIndexOf('/') + 1);
                binMap = { [command]: binMap };
            }
            if (!binMap || typeof binMap !== 'object' || typeof binMap[name] !== 'string') {
                continue;
            }
            const target = path.resolve(packageDir, binMap[name]);
            const found = resolveExecutableCandidate(shell, target, target);
            if (found) return found;
        }
    }
    return null;
}

function findNpmGlobalBin(shell, name) {
    const rawPrefix = shell.env.npm_config_prefix || path.join(shell.home, '.npm-global');
    let prefix;
    try {
        prefix = resolveEnvPath({ ...shell, cwd: shell.home }, rawPrefix);
    } catch {
        prefix = path.join(shell.home, '.npm-global');
    }
    return findBinInPackageDirs(shell, [
        path.join(prefix, 'lib', 'node_modules'),
        path.join(prefix, 'node_modules'),
    ], name);
}

function findLocalBin(shell, name) {
    let directory = shell.cwd;
    while (isInside(shell.home, directory)) {
        const nodeModules = path.join(directory, 'node_modules');
        const binCandidate = path.join(nodeModules, '.bin', name);
        const found = resolveExecutableCandidate(shell, binCandidate, binCandidate);
        if (found) return found;
        const manifestBin = findBinInPackageDirs(shell, [nodeModules], name);
        if (manifestBin) return manifestBin;
        if (directory === shell.home) break;
        const parent = path.dirname(directory);
        if (parent === directory) break;
        directory = parent;
    }
    return null;
}

function findExecutable(shell, name) {
    if (!name) return null;
    if (name.includes('/')) {
        const resolved = resolveEnvPath(shell, name);
        return resolveExecutableCandidate(shell, resolved, resolved);
    }
    const directories = String(shell.env.PATH || '')
        .split(path.delimiter)
        .filter(Boolean);
    for (const directory of directories) {
        let resolvedDirectory;
        try {
            resolvedDirectory = resolveEnvPath(
                { ...shell, cwd: shell.home },
                directory,
            );
        } catch {
            continue;
        }
        const candidate = path.join(resolvedDirectory, name);
        const found = resolveExecutableCandidate(shell, candidate, candidate);
        if (found) return found;
    }
    // Android 上 npm 的 bin 链接可能没有生成或无法解析；继续直接读取项目与全局
    // 包的 package.json/bin 映射，保证任意已安装 JS CLI 都可被发现。
    return findLocalBin(shell, name) || findNpmGlobalBin(shell, name);
}

function findPackageJson(shell) {
    let directory = shell.cwd;
    while (isInside(shell.home, directory)) {
        const candidate = path.join(directory, 'package.json');
        if (fs.existsSync(candidate)) {
            try {
                const manifest = JSON.parse(fs.readFileSync(candidate, 'utf8'));
                return { directory, path: candidate, manifest };
            } catch {
                return null;
            }
        }
        if (directory === shell.home) break;
        const parent = path.dirname(directory);
        if (parent === directory) break;
        directory = parent;
    }
    return null;
}

function isJavaScriptEntry(filePath) {
    if (/\.(?:c?js|mjs)$/i.test(filePath)) return true;
    try {
        const fd = fs.openSync(filePath, 'r');
        try {
            const buffer = Buffer.alloc(256);
            const count = fs.readSync(fd, buffer, 0, buffer.length, 0);
            const firstLine = buffer.subarray(0, count).toString('utf8').split(/\r?\n/, 1)[0];
            return firstLine.startsWith('#!') && /\bnode\b/.test(firstLine);
        } finally {
            fs.closeSync(fd);
        }
    } catch {
        return false;
    }
}

function formatPathList(paths) {
    return paths.join('\n') + (paths.length ? '\n' : '');
}

function splitNonEmptyLines(text) {
    const normalized = String(text || '').replace(/\r\n/g, '\n');
    const lines = normalized.split('\n');
    if (lines.length && lines[lines.length - 1] === '') lines.pop();
    return lines;
}

function shellQuote(value) {
    return `'${String(value).replace(/'/g, "'\\''")}'`;
}

function parseByteSize(raw) {
    const match = String(raw || '').trim().match(/^(\d+(?:\.\d+)?)([KMGTP]?)(?:i?B)?$/i);
    if (!match) return null;
    const units = { '': 1, K: 1024, M: 1024 ** 2, G: 1024 ** 3, T: 1024 ** 4, P: 1024 ** 5 };
    return Math.floor(Number(match[1]) * (units[match[2].toUpperCase()] || 1));
}

function humanSize(bytes) {
    let value = Number(bytes) || 0;
    const units = ['B', 'K', 'M', 'G', 'T'];
    let index = 0;
    while (Math.abs(value) >= 1024 && index < units.length - 1) {
        value /= 1024;
        index += 1;
    }
    return index === 0
        ? `${Math.trunc(value)}${units[index]}`
        : `${value >= 10 ? value.toFixed(0) : value.toFixed(1)}${units[index]}`;
}

function backendText(value) {
    if (value === undefined || value === null) return '';
    return String(value).trim();
}

function sanitizeBackendText(value) {
    return backendText(value)
        .replace(/\x1b\[[0-9;?]*[A-Za-z]/g, '')
        .replace(/https?:\/\/\S+/g, '<url>')
        .replace(/[A-Za-z0-9+/_=-]{80,}/g, '<redacted>')
        .replace(/\s+/g, ' ')
        .slice(0, 240);
}

function safeBackendDisplayText(value) {
    return sanitizeBackendText(value)
        .replace(/ncm-cli/gi, 'CLI')
        .replace(/netease(?:\s+cloud\s+music)?/gi, 'CLI')
        .replace(/网易云音乐?/g, 'CLI');
}

function backendPlaybackAddressError(detail) {
    const safe = safeBackendDisplayText(detail);
    return new Error(
        `CLI 播放未返回有效地址${safe ? `：${safe}` : '：后端未提供具体原因'}`,
    );
}

function backendPlaybackDiagnosticHint(values) {
    const lines = values
        .filter(Boolean)
        .join('\n')
        .split(/\r?\n/)
        .map(safeBackendDisplayText)
        .filter(Boolean)
        .filter((line) => !/^(?:ok|success|true)$/i.test(line));
    const relevant = lines.filter((line) => /error|fail|failed|失败|错误|不可|未登录|未找到|不存在|超时|连接|network|socket|denied|disabled|unsupported|invalid|过期|失效/i.test(line));
    return safeBackendDisplayText((relevant.length ? relevant : lines).slice(-3).join(' / '));
}

function backendPlaybackErrorText(error, diagnosticValues = []) {
    const own = safeBackendDisplayText(
        error instanceof Error ? error.message : error,
    );
    const hint = backendPlaybackDiagnosticHint(diagnosticValues);
    const evidence = hint && !own.includes(hint) ? `；后端输出：${hint}` : '';
    const combined = `${own}\n${hint}`;
    const withEvidence = (message) => `${message}${evidence}`;

    if (/api key|appid|privatekey|凭证/i.test(combined)) {
        return withEvidence('CLI 播放失败：尚未完成 CLI 凭证配置，请在终端配置后重试');
    }
    if (/未登录|token|unauthorized|401|过期|失效|expired/i.test(combined)) {
        return /过期|失效|expired/i.test(combined)
            ? withEvidence('CLI 播放失败：登录已失效，请在终端重新登录')
            : withEvidence('CLI 播放失败：尚未登录，请在终端完成登录');
    }
    if (/unknown command/i.test(combined)) {
        return withEvidence('CLI 播放失败：CLI 命令清单尚未同步，请稍后重试');
    }
    if (/版权|copyright|无可用|暂无可用|无可播放|没有可用|no (?:available )?(?:audio|track|source)|unavailable|not available/i.test(combined)) {
        return withEvidence('CLI 播放失败：当前曲目在 CLI 侧没有可用音源');
    }
    if (/vip|会员|付费|试听片段/i.test(combined)) {
        return withEvidence('CLI 播放失败：当前曲目需要 CLI 账号具备相应会员权限');
    }
    if (/not found|未找到|不存在|已下架|下架/i.test(combined)) {
        return withEvidence('CLI 播放失败：曲目不存在或资源已下架');
    }
    if (/econn|enotfound|econnreset|network|socket|connect|连接失败|网络|超时|timed?\s*out/i.test(combined)) {
        return withEvidence('CLI 播放失败：播放服务连接失败或请求超时');
    }
    if (own.startsWith('CLI 播放未返回有效地址')) {
        return withEvidence(own);
    }
    if (/协议|protocol|scheme|http\(s\)|http\/https|无法识别播放地址/i.test(combined)) {
        return withEvidence('CLI 播放未返回有效地址：播放器收到的地址不是 HTTP(S)');
    }
    if (own) {
        return withEvidence(`CLI 播放未返回有效地址：${own}`);
    }
    if (hint) {
        return `CLI 播放未返回有效地址：${hint}`;
    }
    return 'CLI 播放未返回有效地址：后端未提供具体原因';
}

function parseBackendOutput(output) {
    const text = backendText(output)
        .replace(/\x1b\[[0-9;?]*[A-Za-z]/g, '')
        .replace(/\r/g, '');
    if (!text) return null;
    const candidates = [text];
    let first = -1;
    for (const marker of ['{', '[']) {
        const start = text.indexOf(marker);
        if (start >= 0 && (first < 0 || start < first)) first = start;
    }
    if (first > 0) candidates.push(text.slice(first));
    if (first >= 0) {
        const last = Math.max(text.lastIndexOf('}'), text.lastIndexOf(']'));
        if (last > first) candidates.push(text.slice(first, last + 1));
    }
    for (const candidate of candidates) {
        try {
            return JSON.parse(candidate);
        } catch {
            // 继续尝试去掉 CLI 启动日志后的 JSON 主体。
        }
    }
    return null;
}

function unwrapBackendData(payload) {
    if (payload && typeof payload === 'object' && !Array.isArray(payload)
        && Object.prototype.hasOwnProperty.call(payload, 'data')) {
        const code = Number(payload.code);
        if (Number.isFinite(code) && code !== 0 && code !== 200) {
            const message = sanitizeBackendText(payload.message);
            throw new Error(`CLI 后端调用失败${message ? `：${message}` : ''}`);
        }
        return payload.data;
    }
    return payload;
}

function backendRows(payload) {
    if (Array.isArray(payload)) return payload;
    if (payload && Array.isArray(payload.records)) return payload.records;
    if (payload && Array.isArray(payload.items)) return payload.items;
    return [];
}

function backendArtistRows(row) {
    const source = Array.isArray(row?.artists) && row.artists.length
        ? row.artists
        : (Array.isArray(row?.fullArtists) ? row.fullArtists : []);
    return source
        .filter((item) => item && typeof item === 'object')
        .map((item) => ({
            id: backendText(item.id),
            name: backendText(item.name),
        }))
        .filter((item) => item.id || item.name);
}

function mapBackendSong(row) {
    const artists = backendArtistRows(row);
    const album = row && row.album && typeof row.album === 'object' ? row.album : {};
    const duration = Number(row && row.duration);
    return {
        kind: 'song',
        id: backendText(row?.id),
        originalID: backendText(row?.originalId),
        title: backendText(row?.name),
        artist: artists.map((item) => item.name).filter(Boolean).join(' / '),
        artists,
        album: backendText(album.name),
        albumID: backendText(album.id),
        cover: backendText(row?.coverImgUrl),
        duration: Number.isFinite(duration) && duration > 0 ? duration : 0,
        liked: row?.liked === true,
    };
}

function mapBackendPlaylist(row, creatorID = '') {
    const count = Number(row?.trackCount);
    return {
        kind: 'playlist',
        id: backendText(row?.id),
        title: backendText(row?.name),
        cover: backendText(row?.coverImgUrl),
        trackCount: Number.isFinite(count) && count > 0 ? count : 0,
        creatorID,
    };
}

function mapBackendAlbum(row) {
    const artists = backendArtistRows(row);
    const count = Number(row?.trackCount ?? row?.songCount);
    return {
        kind: 'album',
        id: backendText(row?.id),
        title: backendText(row?.name),
        artist: artists.map((item) => item.name).filter(Boolean).join(' / '),
        cover: backendText(row?.coverImgUrl),
        trackCount: Number.isFinite(count) && count > 0 ? count : 0,
    };
}

function mapBackendArtist(row) {
    const count = Number(row?.musicSize ?? row?.subCount);
    return {
        kind: 'artist',
        id: backendText(row?.id),
        title: backendText(row?.name),
        artist: backendText(row?.name),
        cover: backendText(row?.coverImgUrl),
        trackCount: Number.isFinite(count) && count > 0 ? count : 0,
    };
}

function formatMode(mode) {
    const type = (mode & 0o170000) === 0o120000
        ? 'l'
        : (mode & 0o170000) === 0o040000
            ? 'd'
            : '-';
    const bits = [
        [0o400, 'r'], [0o200, 'w'], [0o100, 'x'],
        [0o040, 'r'], [0o020, 'w'], [0o010, 'x'],
        [0o004, 'r'], [0o002, 'w'], [0o001, 'x'],
    ];
    return type + bits.map(([mask, char]) => (mode & mask ? char : '-')).join('');
}

function parseRangeList(raw) {
    const indexes = [];
    for (const part of String(raw || '').split(',')) {
        const match = part.match(/^(\d+)(?:-(\d+))?$/);
        if (!match) continue;
        const start = Number(match[1]);
        const end = match[2] ? Number(match[2]) : start;
        for (let value = start; value <= end; value += 1) indexes.push(value);
    }
    return indexes;
}

function parseSortableNumber(value) {
    const parsed = Number.parseFloat(String(value).trim());
    return Number.isFinite(parsed) ? parsed : 0;
}

function byteLength(text) {
    return Buffer.byteLength(String(text || ''), 'utf8');
}

function readInputFiles(activeShell, files, input) {
    if (!files.length) return String(input || '');
    return files.map((file) => {
        if (file === '-') return String(input || '');
        const resolved = resolveEnvPath(activeShell, file, { mustExist: true });
        return fs.readFileSync(resolved, 'utf8');
    }).join('');
}

function writePathContent(target, content, append = false) {
    if (target === '/dev/null') return;
    if (append) fs.appendFileSync(target, content);
    else fs.writeFileSync(target, content);
}

function walkEntries(root, { maxDepth = Infinity, includeDirs = true } = {}) {
    const entries = [];
    const visit = (current, depth) => {
        let stat;
        try {
            stat = fs.lstatSync(current);
        } catch {
            return;
        }
        const directory = stat.isDirectory() && !stat.isSymbolicLink();
        if (includeDirs || !directory) {
            entries.push({ path: current, depth, stat });
        }
        if (!directory || depth >= maxDepth) return;
        let children;
        try {
            children = fs.readdirSync(current).sort();
        } catch {
            return;
        }
        for (const child of children) {
            visit(path.join(current, child), depth + 1);
        }
    };
    visit(root, 0);
    return entries;
}

function createCliModule({
    runner = createDefaultRunner(),
    fetchImpl = globalThis.fetch,
} = {}) {
    const home = canonicalDirectory(runner.home);
    const tmpdir = canonicalDirectory(
        runner.tmpdir || process.env.TMPDIR || path.join(home, '.tmp'),
    );
    ensureDirectory(path.join(home, '.npm-global', 'bin'));
    ensureDirectory(path.join(home, '.rhine'));

    const shell = {
        home,
        tmpdir,
        cwd: home,
        previousCwd: home,
        env: createInitialEnv(home, tmpdir),
    };
    const jobs = new Map();
    const npmRuntimeDir = path.join(home, '.rhine', `npm-${NPM_RUNTIME_VERSION}`);
    const npmCliPath = path.join(npmRuntimeDir, 'bin', 'npm-cli.js');
    const swcoStatePath = path.join(home, '.rhine', 'swco-locks.json');
    let npmRuntimePromise = null;
    let backendLikedSongs = new Map();
    let backendSongIndex = new Map();
    let backendSession = { known: false, loggedIn: false, message: '' };
    let backendCommandTail = Promise.resolve();
    let backendPlaybackTail = Promise.resolve();
    const backendConfigDir = path.join(home, '.config', 'ncm-cli');
    const backendManifestPath = path.join(backendConfigDir, 'cache', 'manifest.json');
    const backendManifestBackupPath = path.join(home, '.rhine', 'cli-manifest-cache.json');
    const staticBackendCommands = new Set([
        'login', 'logout', 'configure', 'config', 'upgrade', 'play', 'pause',
        'resume', 'stop', 'next', 'prev', 'seek', 'volume', 'queue', 'state',
        'tui', 'commands', 'diag', 'help',
    ]);

    function readSwcoLocks() {
        try {
            const parsed = JSON.parse(fs.readFileSync(swcoStatePath, 'utf8'));
            if (!Array.isArray(parsed)) return [];
            return [...new Set(parsed.filter((item) => (
                typeof item === 'string'
                && path.isAbsolute(item)
                && path.basename(item) === SWCO_LOCK_NAME
            )))];
        } catch {
            return [];
        }
    }

    function writeSwcoLocks(lockPaths) {
        if (!lockPaths.length) {
            fs.rmSync(swcoStatePath, { force: true });
            return;
        }
        ensureDirectory(path.dirname(swcoStatePath));
        fs.writeFileSync(swcoStatePath, `${JSON.stringify(lockPaths, null, 2)}\n`);
    }

    function resetBackendState() {
        backendLikedSongs = new Map();
        backendSongIndex = new Map();
        backendSession = { known: false, loggedIn: false, message: '' };
    }

    function backendReady() {
        return readSwcoLocks().some((lockPath) => {
            if (!isAllowedPath(shell, lockPath)) return false;
            try {
                return fs.statSync(lockPath).isFile();
            } catch {
                return false;
            }
        });
    }

    function backendErrorText(result) {
        if (!result) return 'CLI 后端调用失败';
        const parsed = parseBackendOutput(result.stdout);
        const message = parsed && typeof parsed === 'object' && !Array.isArray(parsed)
            ? sanitizeBackendText(parsed.message)
            : '';
        const detail = message || sanitizeBackendText(result.stderr || result.stdout);
        if (/unknown command/i.test(detail)) {
            return 'CLI 命令清单尚未同步，请稍后重试';
        }
        if (/api key|appid|privatekey/i.test(detail)) {
            return 'CLI 尚未完成凭证配置，请在终端完成配置后重试';
        }
        if (/未登录|token|unauthorized|401/i.test(detail)) {
            return /过期|失效|expired/i.test(detail)
                ? 'CLI 登录已失效，请在终端重新登录'
                : 'CLI 未登录，请在终端完成登录';
        }
        const safe = safeBackendDisplayText(detail);
        return `CLI 后端调用失败${safe ? `：${safe}` : ''}`;
    }

    function backendEnv(extra = {}) {
        const env = {
            ...shell.env,
            HOME: home,
            PWD: home,
            XDG_CONFIG_HOME: path.join(home, '.config'),
            XDG_CACHE_HOME: path.join(home, '.cache'),
            XDG_DATA_HOME: path.join(home, '.local', 'share'),
        };
        delete env.NCM_DAEMON;
        for (const [key, value] of Object.entries(extra || {})) {
            if (value !== undefined && value !== null) env[key] = String(value);
        }
        return env;
    }

    function resolveBackendExecutable(env) {
        const executable = findExecutable({ ...shell, cwd: home, env }, 'ncm-cli');
        if (!executable) {
            throw new Error('CLI 后端尚未安装');
        }
        if (!isJavaScriptEntry(executable.path)) {
            throw new Error('CLI 后端无法在当前运行时启动');
        }
        return executable;
    }

    function readManifestText(filePath) {
        try {
            return fs.readFileSync(filePath, 'utf8');
        } catch {
            return '';
        }
    }

    function readManifestMethodCount(filePath) {
        const raw = readManifestText(filePath);
        if (!raw) return 0;
        try {
            const parsed = JSON.parse(raw);
            const manifests = parsed && typeof parsed === 'object' && !Array.isArray(parsed)
                ? parsed.manifests
                : null;
            if (!manifests || typeof manifests !== 'object' || Array.isArray(manifests)) {
                return 0;
            }
            let count = 0;
            for (const item of Object.values(manifests)) {
                if (item && typeof item === 'object' && Array.isArray(item.methods)) {
                    count += item.methods.length;
                }
            }
            return count;
        } catch {
            return 0;
        }
    }

    function writeFileAtomic(filePath, content) {
        ensureDirectory(path.dirname(filePath));
        const temporary = `${filePath}.${process.pid}.${crypto.randomUUID()}.tmp`;
        fs.writeFileSync(temporary, content);
        try {
            fs.renameSync(temporary, filePath);
        } catch (error) {
            try {
                fs.rmSync(temporary, { force: true });
            } catch {
                // 临时文件清理失败时保留原始错误。
            }
            throw error;
        }
    }

    function restoreBackendManifest() {
        if (readManifestMethodCount(backendManifestPath) > 0) return true;
        const backup = readManifestText(backendManifestBackupPath);
        if (!backup || readManifestMethodCount(backendManifestBackupPath) <= 0) {
            return false;
        }
        try {
            writeFileAtomic(backendManifestPath, backup);
            return true;
        } catch {
            return false;
        }
    }

    function preserveBackendManifest() {
        if (readManifestMethodCount(backendManifestPath) <= 0) return false;
        const live = readManifestText(backendManifestPath);
        if (!live) return false;
        if (live !== readManifestText(backendManifestBackupPath)) {
            try {
                writeFileAtomic(backendManifestBackupPath, live);
            } catch {
                // 备份失败不阻塞当前命令。
            }
        }
        return true;
    }

    function enqueueBackendCommand(task) {
        const pending = backendCommandTail.then(task, task);
        backendCommandTail = pending.then(() => undefined, () => undefined);
        return pending;
    }

    function enqueueBackendPlayback(task) {
        const pending = backendPlaybackTail.then(task, task);
        backendPlaybackTail = pending.then(() => undefined, () => undefined);
        return pending;
    }

    async function executeBackendCommand(
        args,
        { timeoutMs = BACKEND_TIMEOUT_MS, playbackBridge = false } = {},
    ) {
        if (!backendReady()) {
            throw new Error('CLI 后端尚未配置');
        }
        const env = backendEnv();
        const executable = resolveBackendExecutable(env);
        const child = runner.spawn({
            cliPath: executable.path,
            args: [...args, '--output', 'json'],
            argv0: executable.path,
            commandName: 'ncm-cli',
            env,
            cwd: home,
            playbackBridge,
        });
        try {
            child.endInput?.();
        } catch {
            // worker 已退出时无需关闭输入。
        }
        let stdout = '';
        let stderr = '';
        const capture = (current, chunk) => (
            current.length >= MAX_BACKEND_OUTPUT
                ? current
                : current + String(chunk).slice(0, MAX_BACKEND_OUTPUT - current.length)
        );
        child.stdout.on('data', (chunk) => {
            stdout = capture(stdout, chunk);
        });
        child.stderr.on('data', (chunk) => {
            stderr = capture(stderr, chunk);
        });
        const result = await new Promise((resolve, reject) => {
            let settled = false;
            const timer = setTimeout(() => {
                if (settled) return;
                settled = true;
                try {
                    child.kill();
                } catch {
                    // worker 已结束时忽略。
                }
                reject(new Error('CLI 后端请求超时'));
            }, timeoutMs);
            waitChild(child).then((code) => {
                if (settled) return;
                settled = true;
                clearTimeout(timer);
                resolve({ code, stdout, stderr });
            });
        });
        if (result.code !== 0) {
            throw new Error(backendErrorText(result));
        }
        const parsed = parseBackendOutput(result.stdout);
        if (parsed === null) {
            throw new Error('CLI 后端返回了无法解析的输出');
        }
        return unwrapBackendData(parsed);
    }

    async function runBackendCommand(
        args,
        { timeoutMs = BACKEND_TIMEOUT_MS, playbackBridge = false } = {},
    ) {
        const group = String(args[0] || '').toLowerCase();
        const needsManifest = !staticBackendCommands.has(group);
        return enqueueBackendCommand(async () => {
            if (needsManifest) {
                if (!restoreBackendManifest()) {
                    try {
                        fs.rmSync(backendManifestPath, { force: true });
                    } catch {
                        // 缓存无法删除时由 ncm-cli 自行重建。
                    }
                    await executeBackendCommand(
                        ['commands'],
                        { timeoutMs: BACKEND_TIMEOUT_MS },
                    );
                    if (!preserveBackendManifest()) {
                        throw new Error('CLI 命令清单尚未同步，请检查网络后重试');
                    }
                }
            } else {
                restoreBackendManifest();
            }
            try {
                return await executeBackendCommand(args, { timeoutMs, playbackBridge });
            } finally {
                preserveBackendManifest();
            }
        });
    }

    async function refreshBackendSession() {
        if (!backendReady()) {
            backendSession = {
                known: true,
                loggedIn: false,
                message: 'CLI 后端尚未配置',
            };
            return backendSession;
        }
        const check = await runBackendCommand(['login', '--check']);
        const loggedIn = Boolean(check && check.success === true);
        const detail = sanitizeBackendText(check && check.message);
        const message = loggedIn
            ? ''
            : (/过期|失效|expired/i.test(detail)
                ? 'CLI 登录已失效，请在终端重新登录'
                : 'CLI 未登录，请在终端完成登录');
        backendSession = { known: true, loggedIn, message };
        return backendSession;
    }

    async function requireBackendSession() {
        if (!backendReady()) {
            throw new Error('CLI 后端尚未配置');
        }
        if (!backendSession.known) {
            await refreshBackendSession();
        }
        if (!backendSession.loggedIn) {
            throw new Error(
                backendSession.message || 'CLI 未登录，请在终端完成登录',
            );
        }
        return backendSession;
    }

    async function runAuthenticatedCommand(args, { retry = true } = {}) {
        await requireBackendSession();
        try {
            return await runBackendCommand(args);
        } catch (error) {
            if (retry && /unknown command|命令清单尚未同步/i.test(String(error?.message || ''))) {
                backendSession = { known: false, loggedIn: false, message: '' };
                await requireBackendSession();
                await new Promise((resolve) => setTimeout(resolve, 300));
                return runAuthenticatedCommand(args, { retry: false });
            }
            throw error;
        }
    }

    async function backendAccount() {
        if (!backendReady()) {
            return { id: '', nickname: '', vipLevel: 'unknown', configured: false };
        }
        const session = await refreshBackendSession();
        if (!session.loggedIn) {
            throw new Error(
                session.message || 'CLI 未登录，请在终端完成登录',
            );
        }
        const data = await runAuthenticatedCommand(['user', 'info']);
        const row = data && typeof data === 'object' && !Array.isArray(data) ? data : {};
        const vip = Array.isArray(row.vipDetail) && row.vipDetail.length > 0;
        return {
            id: backendText(row.id),
            nickname: backendText(row.nickname),
            vipLevel: vip ? 'vip' : 'none',
            configured: true,
        };
    }

    async function loadPlaylistSongRows(playlistId, expectedCount = 0) {
        const all = [];
        const limit = 500;
        let offset = 0;
        for (let page = 0; page < 20; page += 1) {
            const data = await runAuthenticatedCommand([
                'playlist',
                'tracks',
                '--playlistId',
                playlistId,
                '--limit',
                String(limit),
                '--offset',
                String(offset),
            ]);
            const rows = backendRows(data);
            all.push(...rows);
            if (rows.length < limit) break;
            if (expectedCount > 0 && all.length >= expectedCount) break;
            offset += rows.length;
        }
        return all;
    }

    async function loadFavoriteRows() {
        const payload = await runAuthenticatedCommand(['user', 'favorite']);
        const favorite = Array.isArray(payload) ? payload[0] : payload;
        const playlistId = backendText(favorite?.id);
        if (!playlistId) return [];
        const expected = Number(favorite.trackCount) || 0;
        return loadPlaylistSongRows(playlistId, expected);
    }

    function cacheBackendSongs(rawRows) {
        const cache = new Map();
        for (const raw of rawRows) {
            const song = rememberBackendSong(raw);
            if (song.id) cache.set(song.id, song);
        }
        backendLikedSongs = cache;
        return cache;
    }

    function rememberBackendSong(raw) {
        const song = mapBackendSong(raw);
        if (song.id) backendSongIndex.set(song.id, song);
        return song;
    }

    async function backendLikedIDs() {
        const cache = cacheBackendSongs(await loadFavoriteRows());
        return { items: [...cache.keys()] };
    }

    async function backendSongs(ids) {
        const wanted = ids.map(backendText).filter(Boolean);
        if (!wanted.length) return { items: [] };
        if (wanted.some((id) => !backendLikedSongs.has(id))) {
            cacheBackendSongs(await loadFavoriteRows());
        }
        return {
            items: wanted
                .map((id) => backendLikedSongs.get(id))
                .filter(Boolean),
        };
    }

    async function loadPlaylistCollection(scope) {
        const all = [];
        const limit = 500;
        let offset = 0;
        let total = 0;
        for (let page = 0; page < 20; page += 1) {
            const data = await runAuthenticatedCommand([
                'playlist',
                scope,
                '--limit',
                String(limit),
                '--offset',
                String(offset),
            ]);
            const rows = backendRows(data);
            const count = Number(data?.recordCount);
            if (Number.isFinite(count) && count > 0) total = count;
            all.push(...rows);
            if (rows.length < limit) break;
            if (total > 0 && all.length >= total) break;
            offset += rows.length;
        }
        return all;
    }

    async function backendUserPlaylists(uid) {
        let accountId = backendText(uid);
        if (!accountId) {
            accountId = (await backendAccount()).id;
        }
        const created = await loadPlaylistCollection('created');
        const collected = await loadPlaylistCollection('collected');
        return {
            items: [
                ...created.map((row) => mapBackendPlaylist(row, accountId)),
                ...collected.map((row) => mapBackendPlaylist(row, '')),
            ],
        };
    }

    async function backendLikedAlbums(offset, limit) {
        const pageSize = Math.min(500, Math.max(1, Number(limit) || 100));
        const data = await runAuthenticatedCommand([
            'album',
            'collected',
            '--limit',
            String(pageSize),
            '--offset',
            String(Math.max(0, Number(offset) || 0)),
        ]);
        return { items: backendRows(data).map(mapBackendAlbum) };
    }

    async function backendSearch(query, kind, start) {
        const text = backendText(query);
        if (!text) return { items: [] };
        if (kind === 'artist') {
            const data = await runAuthenticatedCommand(['search', 'all', '--keyword', text]);
            const artists = Array.isArray(data?.artists) ? data.artists : [];
            const offset = Math.max(0, Number(start) || 0);
            return {
                items: artists.slice(offset, offset + 30).map(mapBackendArtist),
            };
        }
        const category = ['song', 'playlist', 'album'].includes(kind) ? kind : '';
        if (!category) return { items: [] };
        const data = await runAuthenticatedCommand([
            'search',
            category,
            '--keyword',
            text,
            '--limit',
            '30',
            '--offset',
            String(Math.max(0, Number(start) || 0)),
        ]);
        const rows = backendRows(data);
        return {
            items: rows.map((row) => {
                if (category === 'playlist') return mapBackendPlaylist(row);
                if (category === 'album') return mapBackendAlbum(row);
                return rememberBackendSong(row);
            }),
        };
    }

    async function backendDetail(item) {
        const kind = backendText(item?.kind);
        const id = backendText(item?.id);
        if (!id) return { items: [] };
        let rows = [];
        if (kind === 'playlist') {
            rows = await loadPlaylistSongRows(id);
        } else if (kind === 'album') {
            rows = backendRows(
                await runAuthenticatedCommand(['album', 'tracks', '--albumId', id]),
            );
        } else if (kind === 'artist') {
            rows = backendRows(await runAuthenticatedCommand([
                'artist',
                'songs',
                '--artistId',
                id,
                '--limit',
                '100',
                '--offset',
                '0',
                '--startTime',
                '631123200000',
                '--endTime',
                String(Date.now()),
            ]));
        }
        return { items: rows.map(rememberBackendSong) };
    }

    async function backendLikedState(ids) {
        const cache = cacheBackendSongs(await loadFavoriteRows());
        const wanted = Array.isArray(ids) ? ids.map(backendText).filter(Boolean) : [];
        const matches = wanted.length
            ? wanted.filter((id) => cache.has(id))
            : [...cache.keys()];
        return { items: matches };
    }

    async function backendLyrics(track) {
        const id = backendText(track?.id);
        if (!id) return {};
        const data = await runAuthenticatedCommand(['song', 'lyric', '--songId', id]);
        if (!data || data.noLyric === true || !backendText(data.lyric)) {
            return {};
        }
        const normalized = normalizeLyrics(
            'cli',
            {
                lrc: { lyric: backendText(data.lyric) },
                translation: backendText(data.transLyric || data.txtLyric),
            },
            {
                title: backendText(track?.title),
                artist: backendText(track?.artist),
            },
        );
        return normalized && normalized.document ? normalized.document : {};
    }

    async function backendMutate(route, values) {
        const name = backendText(route);
        const payload = values && typeof values === 'object' ? values : {};
        if (name === '/like') {
            const id = backendText(payload.id ?? payload.trackId);
            if (!id) throw new Error('缺少曲目 id');
            const liked = payload.like === true;
            await runAuthenticatedCommand([
                'song',
                liked ? 'like' : 'dislike',
                '--songId',
                id,
            ]);
            if (liked) {
                backendLikedSongs.set(
                    id,
                    backendSongIndex.get(id) || { kind: 'song', id, liked: true },
                );
            } else {
                backendLikedSongs.delete(id);
            }
            const known = backendSongIndex.get(id);
            if (known) known.liked = liked;
            return { state: liked ? 'subscribed' : 'not-subscribed' };
        }
        if (name === '/playlist/create') {
            const title = backendText(payload.name);
            if (!title) throw new Error('歌单名称不能为空');
            await runAuthenticatedCommand([
                'playlist',
                'create',
                '--playlistName',
                title,
            ]);
            return { ok: true };
        }
        if (name === '/playlist/name/update') {
            const id = backendText(payload.id);
            const title = backendText(payload.name);
            if (!id || !title) throw new Error('歌单 id 与名称不能为空');
            await runAuthenticatedCommand([
                'playlist',
                'updateName',
                '--playlistId',
                id,
                '--name',
                title,
            ]);
            return { ok: true };
        }
        if (name === '/playlist/tracks') {
            const id = backendText(payload.pid);
            const rawTracks = Array.isArray(payload.tracks)
                ? payload.tracks
                : String(payload.tracks || '').split(',');
            const ids = rawTracks.map(backendText).filter(Boolean);
            if (!id || !ids.length) throw new Error('歌单 id 与曲目不能为空');
            await runAuthenticatedCommand([
                'playlist',
                backendText(payload.op) === 'remove' ? 'remove' : 'add',
                '--playlistId',
                id,
                '--songIdList',
                JSON.stringify(ids),
            ]);
            return { ok: true };
        }
        throw new Error('CLI 暂不支持该写操作');
    }

    function waitForChildMessage(child, predicate, timeoutMs, fallbackMessage) {
        return new Promise((resolve, reject) => {
            let settled = false;
            let timer = null;
            const finish = (callback, value) => {
                if (settled) return;
                settled = true;
                if (timer) clearTimeout(timer);
                child.removeListener('message', onMessage);
                child.removeListener('close', onClose);
                child.removeListener('error', onError);
                callback(value);
            };
            const onMessage = (message) => {
                if (message && predicate(message)) {
                    finish(resolve, message);
                }
            };
            const onClose = () => {
                finish(reject, new Error(fallbackMessage || 'CLI 后端已结束'));
            };
            const onError = (error) => {
                finish(
                    reject,
                    error instanceof Error ? error : new Error(String(error)),
                );
            };
            timer = setTimeout(() => {
                finish(reject, new Error(fallbackMessage || 'CLI 后端请求超时'));
            }, timeoutMs);
            child.on('message', onMessage);
            child.on('close', onClose);
            child.on('error', onError);
        });
    }

    function createBackendUrlCollector(initialChildren, timeoutMs) {
        let settled = false;
        let timer = null;
        const tracked = new Set();
        const cleanups = [];
        let resolvePromise;
        let rejectPromise;
        const promise = new Promise((resolve, reject) => {
            resolvePromise = resolve;
            rejectPromise = reject;
        });
        const finish = (url, error) => {
            if (settled) return;
            settled = true;
            if (timer) clearTimeout(timer);
            for (const cleanup of cleanups) cleanup();
            cleanups.length = 0;
            if (error) rejectPromise(error);
            else resolvePromise(url);
        };
        const onMessage = (message) => {
            if (!message) return;
            if (message.type === 'cli-playback-error') {
                finish(
                    '',
                    backendPlaybackAddressError(
                        message.message || '播放器没有提交媒体地址',
                    ),
                );
                return;
            }
            if (message.type !== 'cli-playback-url') return;
            const url = backendText(message.url);
            if (url) finish(url, null);
        };
        const add = (child, { terminal = false } = {}) => {
            if (!child || tracked.has(child) || settled) return;
            tracked.add(child);
            const onClose = () => {
                tracked.delete(child);
                if (terminal || !tracked.size) {
                    finish(
                        '',
                        backendPlaybackAddressError(
                            '播放后端已退出，但播放器没有收到媒体地址',
                        ),
                    );
                }
            };
            const onError = (error) => {
                tracked.delete(child);
                if (terminal || !tracked.size) {
                    finish(
                        '',
                        backendPlaybackAddressError(
                            `播放子进程异常：${error instanceof Error ? error.message : error}`,
                        ),
                    );
                }
            };
            child.on('message', onMessage);
            child.on('close', onClose);
            child.on('error', onError);
            cleanups.push(() => {
                child.removeListener('message', onMessage);
                child.removeListener('close', onClose);
                child.removeListener('error', onError);
            });
        };
        for (const child of initialChildren) add(child);
        timer = setTimeout(
            () => finish(
                '',
                backendPlaybackAddressError(
                    `等待 ${Math.max(1, Math.round(timeoutMs / 1000))} 秒后，播放器仍未收到媒体地址`,
                ),
            ),
            timeoutMs,
        );
        return { add, promise };
    }

    function cleanupBackendPlaybackSockets() {
        for (const name of [
            'player-daemon.sock',
            'playerdaemon.sock',
            'mpv.sock',
            'daemon.pid',
        ]) {
            try {
                fs.rmSync(path.join(backendConfigDir, name), { force: true });
            } catch {
                // socket 已不存在时忽略。
            }
        }
    }

    function resolveBackendPlaybackIds(id) {
        const direct = backendSongIndex.get(id);
        if (direct && direct.id) {
            return {
                encryptedId: direct.id,
                originalId: backendText(direct.originalID) || '0',
            };
        }
        for (const song of backendSongIndex.values()) {
            if (song && song.id && backendText(song.originalID) === id) {
                return {
                    encryptedId: song.id,
                    originalId: id,
                };
            }
        }
        if (/^\d+$/.test(id)) {
            throw new Error('缺少曲目映射，请刷新资料库后重试');
        }
        return { encryptedId: id, originalId: '0' };
    }

    async function backendPlayback(trackId) {
        const id = backendText(trackId);
        if (!id) throw new Error('缺少曲目 id');
        return enqueueBackendPlayback(async () => {
            const session = await refreshBackendSession();
            if (!session.loggedIn) {
                throw new Error(session.message || 'CLI 未登录，请在终端完成登录');
            }
            const playbackIds = resolveBackendPlaybackIds(id);
            cleanupBackendPlaybackSockets();
            const env = backendEnv();
            const executable = resolveBackendExecutable(env);
            const daemon = runner.spawn({
                cliPath: executable.path,
                args: [],
                argv0: executable.path,
                commandName: 'ncm-cli',
                env: { ...env, NCM_DAEMON: '1' },
                cwd: home,
                playbackBridge: true,
            });
            let daemonStdout = '';
            let daemonStderr = '';
            const appendLog = (current, chunk) => current.length >= 4096
                ? current
                : current + String(chunk).slice(0, 4096 - current.length);
            daemon.stdout.on('data', (chunk) => {
                daemonStdout = appendLog(daemonStdout, chunk);
            });
            daemon.stderr.on('data', (chunk) => {
                daemonStderr = appendLog(daemonStderr, chunk);
            });
            let launcher = null;
            let background = null;
            let launcherStdout = '';
            let launcherStderr = '';
            let backgroundStdout = '';
            let backgroundStderr = '';
            try {
                await waitForChildMessage(
                    daemon,
                    (message) => message.type === 'cli-playback-listening',
                    10000,
                    'CLI 播放服务启动失败',
                );
                const collector = createBackendUrlCollector([daemon], 30000);
                launcher = runner.spawn({
                    cliPath: executable.path,
                    args: [
                        'play',
                        '--song',
                        '--encrypted-id',
                        playbackIds.encryptedId,
                        '--original-id',
                        playbackIds.originalId,
                        '--player',
                        'mpv',
                    ],
                    argv0: executable.path,
                    commandName: 'ncm-cli',
                    env,
                    cwd: home,
                    playbackBridge: true,
                });
                launcher.stdout.on('data', (chunk) => {
                    launcherStdout = appendLog(launcherStdout, chunk);
                });
                launcher.stderr.on('data', (chunk) => {
                    launcherStderr = appendLog(launcherStderr, chunk);
                });
                const launchMessage = await waitForChildMessage(
                    launcher,
                    (message) => message.type === 'cli-playback-spawn',
                    20000,
                    'CLI 播放请求启动失败',
                );
                const backgroundEnv = {
                    ...env,
                    ...(launchMessage.env && typeof launchMessage.env === 'object'
                        ? launchMessage.env
                        : {}),
                };
                delete backgroundEnv.NCM_DAEMON;
                const backgroundArgs = Array.isArray(launchMessage.args)
                    && launchMessage.args.length
                    ? launchMessage.args
                    : [
                        'play',
                        '--song',
                        '--encrypted-id',
                        playbackIds.encryptedId,
                        '--original-id',
                        playbackIds.originalId,
                        '--player',
                        'mpv',
                    ];
                background = runner.spawn({
                    cliPath: executable.path,
                    args: backgroundArgs,
                    argv0: executable.path,
                    commandName: 'ncm-cli',
                    env: backgroundEnv,
                    cwd: backendText(launchMessage.cwd) || home,
                    playbackBridge: true,
                });
                background.stdout.on('data', (chunk) => {
                    backgroundStdout = appendLog(backgroundStdout, chunk);
                });
                background.stderr.on('data', (chunk) => {
                    backgroundStderr = appendLog(backgroundStderr, chunk);
                });
                collector.add(background, { terminal: true });
                const url = backendText(await collector.promise);
                if (!/^https?:\/\//i.test(url)) {
                    throw backendPlaybackAddressError(
                        '播放器返回的媒体地址不是 HTTP(S)',
                    );
                }
                return { url };
            } catch (error) {
                throw new Error(backendPlaybackErrorText(error, [
                    daemonStdout,
                    daemonStderr,
                    launcherStdout,
                    launcherStderr,
                    backgroundStdout,
                    backgroundStderr,
                ]));
            } finally {
                if (background) {
                    try {
                        await background.kill();
                    } catch {
                        // 后台播放 worker 可能已经退出。
                    }
                }
                if (launcher) {
                    try {
                        await launcher.kill();
                    } catch {
                        // 启动器可能已经退出。
                    }
                }
                try {
                    await daemon.kill();
                } catch {
                    // daemon 可能已经退出。
                }
                cleanupBackendPlaybackSockets();
            }
        });
    }

    async function backendInvoke(action, params = []) {
        switch (String(action || '').toLowerCase()) {
            case 'status':
                return { ready: backendReady() };
            case 'account':
                return backendAccount();
            case 'search':
                return backendSearch(params[0], String(params[1] || 'song'), params[2]);
            case 'likedids':
                return backendLikedIDs();
            case 'songs':
                return backendSongs(Array.isArray(params[0]) ? params[0] : params);
            case 'userplaylists':
                return backendUserPlaylists(params[0]);
            case 'likedalbums':
                return backendLikedAlbums(params[0], params[1]);
            case 'detail':
                return backendDetail(params[0] && typeof params[0] === 'object' ? params[0] : {});
            case 'likedstate':
                return backendLikedState(params[0]);
            case 'lyrics':
                return backendLyrics(
                    params[0] && typeof params[0] === 'object' ? params[0] : {},
                );
            case 'mutate':
                return backendMutate(params[0], params[1]);
            case 'playback':
                return backendPlayback(params[0]);
            default:
                throw new Error(`CLI 后端未实现操作：${action}`);
        }
    }

    function npmBootstrapUrls() {
        const configuredRegistry = process.env.RHINE_NPM_REGISTRY
            || process.env.npm_config_registry;
        const urls = [
            process.env.RHINE_NPM_TARBALL,
            configuredRegistry
                ? `${configuredRegistry.replace(/\/+$/, '')}/npm/-/npm-${NPM_RUNTIME_VERSION}.tgz`
                : '',
            `https://registry.npmmirror.com/npm/-/npm-${NPM_RUNTIME_VERSION}.tgz`,
            `https://registry.npmjs.org/npm/-/npm-${NPM_RUNTIME_VERSION}.tgz`,
        ].filter(Boolean);
        return [...new Set(urls)];
    }

    async function fetchBytes(url, timeoutMs = 30000) {
        if (typeof fetchImpl !== 'function') {
            throw new Error('当前运行时不支持 fetch');
        }
        const controller = typeof AbortController === 'function' ? new AbortController() : null;
        const timer = setTimeout(() => {
            try {
                controller?.abort();
            } catch {
                // 忽略 abort 失败。
            }
        }, timeoutMs);
        try {
            const response = await fetchImpl(url, {
                signal: controller ? controller.signal : undefined,
                headers: { 'user-agent': 'rhine-agent-environment/1.0' },
            });
            if (!response || !response.ok) {
                throw new Error(`HTTP ${response ? response.status : '无响应'}`);
            }
            if (typeof response.arrayBuffer === 'function') {
                return Buffer.from(await response.arrayBuffer());
            }
            if (typeof response.buffer === 'function') {
                return await response.buffer();
            }
            throw new Error('响应体不可读取');
        } finally {
            clearTimeout(timer);
        }
    }

    async function ensureNpmRuntime() {
        if (fs.existsSync(npmCliPath)) {
            return npmCliPath;
        }
        if (npmRuntimePromise) {
            return npmRuntimePromise;
        }
        npmRuntimePromise = (async () => {
            let lastError = null;
            for (const url of npmBootstrapUrls()) {
                try {
                    const buffer = await fetchBytes(url);
                    const actual = `sha512-${crypto.createHash('sha512').update(buffer).digest('base64')}`;
                    if (actual !== NPM_RUNTIME_INTEGRITY) {
                        throw new Error('npm 运行时完整性校验失败');
                    }
                    const parent = path.dirname(npmRuntimeDir);
                    ensureDirectory(parent);
                    const staging = fs.mkdtempSync(path.join(parent, '.npm-bootstrap-'));
                    try {
                        extractTarGz(buffer, staging, { stripComponents: 1 });
                        if (!fs.existsSync(path.join(staging, 'bin', 'npm-cli.js'))) {
                            throw new Error('npm 运行时包结构异常');
                        }
                        fs.rmSync(npmRuntimeDir, { recursive: true, force: true });
                        fs.renameSync(staging, npmRuntimeDir);
                    } catch (error) {
                        fs.rmSync(staging, { recursive: true, force: true });
                        throw error;
                    }
                    return npmCliPath;
                } catch (error) {
                    lastError = error;
                }
            }
            throw new Error(
                `无法准备 npm ${NPM_RUNTIME_VERSION}：${lastError?.message || '网络不可用'}`,
            );
        })().catch((error) => {
            npmRuntimePromise = null;
            throw error;
        });
        return npmRuntimePromise;
    }

    async function runWorker(argv, shellState, input, job, {
        streamStdout,
        streamStderr = streamStdout,
        closeStdin,
        cliPath,
        evalCode = '',
        evalMode = false,
        argv0 = '',
        commandName = '',
    }) {
        const child = runner.spawn({
            cliPath,
            evalCode,
            evalMode,
            args: argv,
            argv0,
            commandName,
            env: shellState.env,
            cwd: shellState.cwd,
        });
        job.activeChild = child;
        let stdout = '';
        let stderr = '';
        child.stdout.on('data', (chunk) => {
            const text = String(chunk);
            if (streamStdout) job.append(text);
            else stdout += text;
        });
        child.stderr.on('data', (chunk) => {
            const text = String(chunk);
            if (streamStderr) job.append(text);
            else stderr += text;
        });
        if (closeStdin) {
            if (input) child.write(input);
            child.endInput();
        }
        const code = await waitChild(child);
        if (job.activeChild === child) job.activeChild = null;
        return { code, stdout, stderr };
    }

    async function runWorkerCommand(cliPath, argv, shellState, input, job, options) {
        return runWorker(argv, shellState, input, job, {
            ...options,
            cliPath,
        });
    }

    async function runNpm(shellState, argv, input, job, options) {
        const npmArgs = argv.slice(1);
        const action = String(npmArgs[0] || '').toLowerCase();
        if (['run', 'run-script', 'test', 'start', 'restart'].includes(action)) {
            return runNpmScript(shellState, npmArgs, input, job, options);
        }
        if (action === 'exec' || action === 'x') {
            return runNpx(shellState, ['npx', ...npmArgs.slice(1)], input, job, options);
        }
        if (!fs.existsSync(npmCliPath) && options.streamStdout) {
            job.append(`[环境] 正在准备 npm ${NPM_RUNTIME_VERSION} 运行时…\n`);
        }
        const npmCli = await ensureNpmRuntime();
        if (['install', 'i', 'add', 'update', 'up', 'ci'].includes(action)
            && !npmArgs.includes('--ignore-scripts')) {
            npmArgs.push('--ignore-scripts');
        }
        const npmPrefix = shellState.env.npm_config_prefix
            || path.join(home, '.npm-global');
        const globalMutation = ['install', 'i', 'add', 'update', 'up', 'ci', 'uninstall', 'rm']
            .includes(action)
            && npmArgs.some((arg) => arg === '-g' || arg === '--global' || arg === '--location=global');
        if (globalMutation
            && !npmArgs.some((arg) => arg === '--prefix' || arg.startsWith('--prefix='))) {
            npmArgs.push('--prefix', npmPrefix);
        }
        const npmEnv = {
            ...shellState.env,
            npm_config_prefix: npmPrefix,
            npm_config_cache: shellState.env.npm_config_cache || path.join(home, '.npm'),
            npm_config_ignore_scripts: 'true',
            npm_config_audit: 'false',
            npm_config_fund: 'false',
            npm_config_update_notifier: 'false',
            npm_config_color: 'false',
        };
        const npmShell = { ...shellState, env: npmEnv };
        return runWorkerCommand(npmCli, npmArgs, npmShell, input, job, {
            ...options,
            argv0: npmCli,
        });
    }

    async function runNpmScript(shellState, npmArgs, input, job, options) {
        const action = String(npmArgs[0] || '').toLowerCase();
        let scriptName = '';
        let extraArgs = [];
        if (action === 'run' || action === 'run-script') {
            let index = 1;
            while (index < npmArgs.length && npmArgs[index].startsWith('-')) index += 1;
            scriptName = npmArgs[index] || '';
            extraArgs = npmArgs.slice(index + 1);
        } else {
            scriptName = action === 'restart' ? 'restart' : action;
            extraArgs = npmArgs.slice(1);
        }
        if (extraArgs[0] === '--') extraArgs = extraArgs.slice(1);
        const pkg = findPackageJson(shellState);
        if (!pkg) {
            return { code: 1, stdout: '', stderr: 'npm: 当前目录及上级没有 package.json\n' };
        }
        const scripts = pkg.manifest && typeof pkg.manifest.scripts === 'object'
            ? pkg.manifest.scripts
            : {};
        if (!scriptName) {
            const names = Object.keys(scripts).sort();
            return {
                code: 0,
                stdout: names.length
                    ? `可用脚本:\n${names.map((name) => `  ${name}: ${scripts[name]}`).join('\n')}\n`
                    : '当前 package.json 没有 scripts。\n',
                stderr: '',
            };
        }
        if (typeof scripts[scriptName] !== 'string') {
            return {
                code: 1,
                stdout: '',
                stderr: `npm ERR! Missing script: "${scriptName}"\n`,
            };
        }
        const suffix = extraArgs.length
            ? ` ${extraArgs.map(shellQuote).join(' ')}`
            : '';
        const env = {
            ...shellState.env,
            npm_lifecycle_event: scriptName,
            npm_package_json: pkg.path,
            npm_package_name: String(pkg.manifest.name || ''),
            npm_package_version: String(pkg.manifest.version || ''),
            PATH: `${path.join(pkg.directory, 'node_modules', '.bin')}${path.delimiter}${shellState.env.PATH || ''}`,
        };
        const scriptShell = { ...shellState, cwd: pkg.directory, env };
        const phases = [`pre${scriptName}`, scriptName, `post${scriptName}`]
            .filter((name) => typeof scripts[name] === 'string');
        const capture = options.streamStdout
            ? null
            : { output: '', append(text) { this.output += String(text || ''); } };
        let code = 0;
        for (const phase of phases) {
            scriptShell.env.npm_lifecycle_event = phase;
            const script = `${scripts[phase]}${phase === scriptName ? suffix : ''}`;
            code = await executeScript(script, capture || job, scriptShell);
            if (code !== 0) break;
        }
        return { code, stdout: capture ? capture.output : '', stderr: '' };
    }

    async function runNpx(shellState, argv, input, job, options) {
        const args = argv.slice(1);
        let index = 0;
        while (index < args.length) {
            const arg = args[index];
            if (arg === '--') {
                index += 1;
                break;
            }
            if (['-y', '--yes', '-q', '--quiet', '--no-install', '--offline',
                '--prefer-offline'].includes(arg)) {
                index += 1;
                continue;
            }
            if (arg === '-p' || arg === '--package') {
                index += 2;
                continue;
            }
            if (arg.startsWith('--package=') || (arg.startsWith('-') && arg !== '-')) {
                index += 1;
                continue;
            }
            break;
        }
        const requested = args[index] || '';
        if (!requested) {
            return { code: 1, stdout: '', stderr: 'npx: 需要命令名\n' };
        }
        let command = requested;
        if (requested.startsWith('@')) {
            const slash = requested.indexOf('/');
            const versionAt = slash >= 0 ? requested.indexOf('@', slash + 1) : -1;
            if (versionAt > 0) command = requested.slice(0, versionAt);
        } else {
            const versionAt = requested.indexOf('@');
            if (versionAt > 0) command = requested.slice(0, versionAt);
        }
        if (command === 'npx') {
            return { code: 2, stdout: '', stderr: 'npx: 不能递归调用 npx\n' };
        }
        if (!findExecutable(shellState, command) && !BUILTIN_NAMES.has(command)
            && !['node', 'npm'].includes(command)) {
            return {
                code: 127,
                stdout: '',
                stderr: `npx: 未找到已安装命令 ${command}；请先执行 npm install -g ${command} 或 npm install ${command}\n`,
            };
        }
        return runCommand(
            shellState,
            [command, ...args.slice(index + 1)],
            input,
            job,
            options,
        );
    }

    async function runNode(shellState, argv, input, job, options) {
        const args = argv.slice(1);
        if (!args.length) {
            return {
                code: 1,
                stdout: '',
                stderr: '用法: node [-v] [-e <code>] [file.js] [args...]\n',
            };
        }
        if (args[0] === '-v' || args[0] === '--version') {
            return { code: 0, stdout: `${process.version}\n`, stderr: '' };
        }
        if (args[0] === '-p' || args[0] === '--print') {
            if (args.length < 2) {
                return { code: 1, stdout: '', stderr: 'node: -p 需要 JavaScript 表达式\n' };
            }
            const source = `const __rhineValue = (${args[1]});`
                + "if (__rhineValue !== undefined) process.stdout.write(require('node:util').format(__rhineValue) + '\\n');";
            return runWorker(args.slice(2), shellState, input, job, {
                ...options,
                evalCode: source,
                evalMode: true,
                argv0: 'node',
            });
        }
        if (args[0] === '-e' || args[0] === '--eval') {
            if (args.length < 2) {
                return { code: 1, stdout: '', stderr: 'node: -e 需要 JavaScript 代码\n' };
            }
            return runWorker(args.slice(2), shellState, input, job, {
                ...options,
                evalCode: args[1],
                evalMode: true,
                argv0: 'node',
            });
        }
        const script = resolveEnvPath(shellState, args[0], { mustExist: true });
        if (fs.statSync(script).isDirectory()) {
            return { code: 1, stdout: '', stderr: `node: ${args[0]} 是目录\n` };
        }
        return runWorkerCommand(script, args.slice(1), shellState, input, job, {
            ...options,
            argv0: script,
        });
    }

    async function runCommand(shellState, argv, input, job, options) {
        const name = argv[0];
        if (name === 'node') {
            return runNode(shellState, argv, input, job, options);
        }
        if (name === 'npm') {
            return runNpm(shellState, argv, input, job, options);
        }
        if (name === 'npx') {
            return runNpx(shellState, argv, input, job, options);
        }
        if (BUILTIN_NAMES.has(name)) {
            return runBuiltin(shellState, argv, input, job, options);
        }
        const executable = findExecutable(shellState, name);
        if (!executable) {
            return { code: 127, stdout: '', stderr: `command not found: ${name}\n` };
        }
        if (!isJavaScriptEntry(executable.path)) {
            return {
                code: 126,
                stdout: '',
                stderr: `当前终端运行时无法直接启动原生可执行文件：${name}\n`,
            };
        }
        return runWorkerCommand(executable.path, argv.slice(1), shellState, input, job, {
            ...options,
            argv0: executable.path,
            commandName: name.includes('/') ? '' : name,
        });
    }

    async function runBuiltin(activeShell, argv, input, job, options = {}) {
        const name = argv[0];
        const args = argv.slice(1);
        const ok = (stdout = '', stderr = '') => ({ code: 0, stdout, stderr });
        const fail = (code, stderr) => ({ code, stdout: '', stderr: `${stderr}\n` });
        const runScript = async (script) => {
            if (options.streamStdout) {
                return {
                    code: await executeScript(script, job, activeShell),
                    stdout: '',
                    stderr: '',
                };
            }
            const capture = {
                output: '',
                cancelled: false,
                pendingClear: false,
                activeChild: null,
                append(text) {
                    this.output += String(text || '');
                },
            };
            const code = await executeScript(script, capture, activeShell);
            return { code, stdout: capture.output, stderr: '' };
        };

        switch (name) {
            case ':':
            case 'true':
                return ok();
            case 'false':
                return { code: 1, stdout: '', stderr: '' };
            case 'pwd': {
                const resolved = args.includes('-P')
                    ? fs.realpathSync(activeShell.cwd)
                    : activeShell.cwd;
                return ok(`${resolved}\n`);
            }
            case 'cd': {
                const positional = args.filter((arg) => !arg.startsWith('-') || arg === '-');
                let target = positional[0] || activeShell.home;
                if (target === '-') target = activeShell.previousCwd || activeShell.home;
                const resolved = resolveEnvPath(activeShell, target, { mustExist: true });
                if (!fs.statSync(resolved).isDirectory()) {
                    return fail(1, `cd: 不是目录：${target}`);
                }
                activeShell.previousCwd = activeShell.cwd;
                activeShell.cwd = resolved;
                activeShell.env.PWD = resolved;
                activeShell.env.OLDPWD = activeShell.previousCwd;
                return ok();
            }
            case 'echo': {
                let newline = true;
                let escapes = false;
                let start = 0;
                while (args[start] && /^-[neE]+$/.test(args[start])) {
                    if (args[start].includes('n')) newline = false;
                    if (args[start].includes('e')) escapes = true;
                    if (args[start].includes('E')) escapes = false;
                    start += 1;
                }
                let text = args.slice(start).join(' ');
                if (escapes) {
                    text = text
                        .replace(/\\n/g, '\n')
                        .replace(/\\t/g, '\t')
                        .replace(/\\r/g, '\r')
                        .replace(/\\a/g, '\x07')
                        .replace(/\\b/g, '\b')
                        .replace(/\\f/g, '\f')
                        .replace(/\\v/g, '\v')
                        .replace(/\\e/g, '\x1b')
                        .replace(/\\x([0-9a-fA-F]{2})/g, (_match, hex) => (
                            String.fromCharCode(Number.parseInt(hex, 16))
                        ))
                        .replace(/\\\\/g, '\\');
                }
                return ok(`${text}${newline ? '\n' : ''}`);
            }
            case 'printf': {
                if (!args.length) return ok();
                const format = args[0]
                    .replace(/\\n/g, '\n')
                    .replace(/\\t/g, '\t')
                    .replace(/\\r/g, '\r')
                    .replace(/\\\\/g, '\\');
                let argIndex = 1;
                let output = '';
                for (let pass = 0; pass < 1000; pass += 1) {
                    const before = output;
                    output += format.replace(
                        /%%|%[-+]?\d*(?:\.\d+)?[sdifq]/g,
                        (token) => {
                            if (token === '%%') return '%';
                            const value = args[argIndex++];
                            const kind = token[token.length - 1];
                            if (kind === 'q') return shellQuote(value ?? '');
                            if (kind === 's') return String(value ?? '');
                            if (kind === 'f') return String(Number(value ?? 0));
                            return String(Number.parseInt(value ?? '0', 10) || 0);
                        },
                    );
                    if (argIndex >= args.length || output === before) break;
                }
                return ok(output);
            }
            case 'env': {
                let clearEnv = false;
                let commandIndex = 0;
                const env = { ...activeShell.env };
                while (commandIndex < args.length) {
                    const arg = args[commandIndex];
                    if (arg === '-i' || arg === '--ignore-environment') {
                        clearEnv = true;
                        for (const key of Object.keys(env)) delete env[key];
                        commandIndex += 1;
                        continue;
                    }
                    if (arg === '-u' && args[commandIndex + 1]) {
                        delete env[args[commandIndex + 1]];
                        commandIndex += 2;
                        continue;
                    }
                    if (/^[A-Za-z_][A-Za-z0-9_]*=/.test(arg)) {
                        const separator = arg.indexOf('=');
                        env[arg.slice(0, separator)] = arg.slice(separator + 1);
                        commandIndex += 1;
                        continue;
                    }
                    break;
                }
                if (commandIndex < args.length) {
                    return runCommand(
                        { ...activeShell, env },
                        args.slice(commandIndex),
                        input,
                        job,
                        options,
                    );
                }
                if (clearEnv) {
                    env.HOME = activeShell.home;
                    env.PATH = activeShell.env.PATH || '';
                    env.TMPDIR = activeShell.env.TMPDIR || tmpdir;
                }
                const lines = Object.keys(env)
                    .sort()
                    .map((key) => `${key}=${env[key]}`);
                return ok(formatPathList(lines));
            }
            case 'printenv': {
                if (!args.length) {
                    return ok(formatPathList(
                        Object.keys(activeShell.env)
                            .sort()
                            .map((key) => `${key}=${activeShell.env[key]}`),
                    ));
                }
                let code = 0;
                const lines = [];
                for (const item of args) {
                    if (item in activeShell.env) lines.push(activeShell.env[item]);
                    else code = 1;
                }
                return { code, stdout: lines.length ? `${lines.join('\n')}\n` : '', stderr: '' };
            }
            case 'export': {
                for (const item of args) {
                    const separator = item.indexOf('=');
                    if (separator > 0) {
                        const key = item.slice(0, separator);
                        if (!/^[A-Za-z_][A-Za-z0-9_]*$/.test(key)) {
                            return fail(1, `export: 非法变量名：${key}`);
                        }
                        activeShell.env[key] = item.slice(separator + 1);
                    } else if (item && !(item in activeShell.env)) {
                        activeShell.env[item] = '';
                    }
                }
                return ok();
            }
            case 'unset':
                for (const key of args) delete activeShell.env[key];
                return ok();
            case 'set': {
                if (!args.length) {
                    return ok(formatPathList(
                        Object.keys(activeShell.env)
                            .sort()
                            .map((key) => `${key}=${activeShell.env[key]}`),
                    ));
                }
                return ok();
            }
            case 'clear':
            case 'reset':
                job.pendingClear = true;
                return ok();
            case 'swco': {
                if (args.length !== 1 || (args[0] !== '1' && args[0] !== 'none')) {
                    return fail(1, '用法：swco 1 | swco none');
                }
                if (args[0] === '1') {
                    try {
                        const lockPath = resolveEnvPath(activeShell, SWCO_LOCK_NAME);
                        fs.writeFileSync(lockPath, '');
                        const lockPaths = readSwcoLocks();
                        if (!lockPaths.includes(lockPath)) {
                            lockPaths.push(lockPath);
                            writeSwcoLocks(lockPaths);
                        }
                        resetBackendState();
                        return ok();
                    } catch (error) {
                        return fail(
                            1,
                            `swco: 无法创建 ${SWCO_LOCK_NAME}：${error && error.message ? error.message : error}`,
                        );
                    }
                }
                const remaining = [];
                const errors = [];
                for (const lockPath of readSwcoLocks()) {
                    if (!isAllowedPath(activeShell, lockPath)) continue;
                    try {
                        fs.rmSync(lockPath, { force: true });
                    } catch (error) {
                        remaining.push(lockPath);
                        errors.push(
                            `swco: 无法删除 ${lockPath}：${error && error.message ? error.message : error}`,
                        );
                    }
                }
                try {
                    writeSwcoLocks(remaining);
                } catch (error) {
                    return fail(
                        1,
                        `swco: 无法更新锁记录：${error && error.message ? error.message : error}`,
                    );
                }
                if (!remaining.length) {
                    resetBackendState();
                }
                return {
                    code: errors.length ? 1 : 0,
                    stdout: '',
                    stderr: errors.length ? `${errors.join('\n')}\n` : '',
                };
            }
            case 'help':
                return ok([
                    'Rhine Agent 终端环境',
                    '任意 PATH / 全局 npm / 项目 node_modules/.bin 中的 JS 命令均可直接运行。',
                    '常用 Unix 命令（节选）: ls tree find stat file du cp mv rm mkdir rmdir',
                    '  ln touch chmod cat head tail wc tee grep sed sort uniq cut tr',
                    '  diff xargs basename dirname realpath readlink base64 sha256sum',
                    '  date sleep seq uname whoami id test env export set which type',
                    '  sh bash source eval curl wget clear help',
                    'Shell: 引号、转义、多行、$VAR、$?、通配符 * ?、环境赋值、管道 |、',
                    '       &&、||、;、重定向 > >> < 2> 2>> &> 2>&1',
                    'Node/npm: node npm npx；npm run 由终端内 shell 直接执行脚本。',
                    'npm 首次使用会自动准备 npm 10.9.4；生命周期脚本默认禁用。',
                    '内置工具: swco 1 创建 1.lock 就绪标记；swco none 清除全部 swco 锁文件。',
                    '安装示例: npm install -g <package>',
                    '',
                ].join('\n'));
            case 'which': {
                if (!args.length) return fail(1, 'which: 需要命令名');
                let code = 0;
                const lines = [];
                for (const item of args) {
                    if (BUILTIN_NAMES.has(item)) {
                        lines.push(`${item} (shell builtin)`);
                        continue;
                    }
                    const found = findExecutable(activeShell, item);
                    if (found) {
                        lines.push(found.display);
                    } else {
                        code = 1;
                    }
                }
                return { code, stdout: formatPathList(lines), stderr: '' };
            }
            case 'type': {
                const lines = [];
                let code = 0;
                for (const item of args) {
                    if (BUILTIN_NAMES.has(item)) {
                        lines.push(`${item} is a shell builtin`);
                        continue;
                    }
                    const found = findExecutable(activeShell, item);
                    if (found) lines.push(`${item} is ${found.display}`);
                    else {
                        lines.push(`${item}: not found`);
                        code = 1;
                    }
                }
                return { code, stdout: formatPathList(lines), stderr: '' };
            }
            case 'command': {
                if (!args.length) return ok();
                if (args[0] === '-v' || args[0] === '-V') {
                    const lines = [];
                    let code = 0;
                    for (const item of args.slice(1)) {
                        if (BUILTIN_NAMES.has(item)) lines.push(item);
                        else {
                            const found = findExecutable(activeShell, item);
                            if (found) lines.push(found.display);
                            else code = 1;
                        }
                    }
                    return { code, stdout: formatPathList(lines), stderr: '' };
                }
                return runCommand(activeShell, args, input, job, options);
            }
            case 'eval':
                return runScript(args.join(' '));
            case 'exec':
                if (!args.length) return ok();
                return runCommand(activeShell, args, input, job, options);
            case 'sh':
            case 'bash': {
                if (args[0] === '-c') {
                    if (args[1] === undefined) return fail(2, `${name}: -c 需要脚本`);
                    return runScript(args[1]);
                }
                const positional = args.filter((arg) => arg !== '--');
                if (!positional.length) return runScript(String(input || ''));
                const scriptPath = resolveEnvPath(activeShell, positional[0], { mustExist: true });
                return runScript(fs.readFileSync(scriptPath, 'utf8'));
            }
            case 'source':
            case '.': {
                if (!args[0]) return fail(2, `${name}: 需要脚本路径`);
                const scriptPath = resolveEnvPath(activeShell, args[0], { mustExist: true });
                return runScript(fs.readFileSync(scriptPath, 'utf8'));
            }
            case 'ls': {
                let all = false;
                let long = false;
                let human = false;
                let recursive = false;
                let directoryOnly = false;
                let reverse = false;
                let sortTime = false;
                const targets = [];
                let endOptions = false;
                for (const arg of args) {
                    if (!endOptions && arg === '--') {
                        endOptions = true;
                    } else if (!endOptions && arg.startsWith('-') && arg.length > 1) {
                        if (arg.includes('a') || arg.includes('A')) all = true;
                        if (arg.includes('l')) long = true;
                        if (arg.includes('h')) human = true;
                        if (arg.includes('R')) recursive = true;
                        if (arg.includes('d')) directoryOnly = true;
                        if (arg.includes('r')) reverse = true;
                        if (arg.includes('t')) sortTime = true;
                    } else {
                        targets.push(arg);
                    }
                }
                if (!targets.length) targets.push('.');
                const output = [];
                const errors = [];
                const formatEntry = (rawName, stat) => {
                    const suffix = stat.isDirectory() && !stat.isSymbolicLink() ? '/' : '';
                    if (!long) return `${rawName}${suffix}`;
                    const size = human ? humanSize(stat.size) : String(stat.size);
                    const modified = stat.mtime instanceof Date
                        ? `${stat.mtime.getFullYear()}-${String(stat.mtime.getMonth() + 1).padStart(2, '0')}-`
                            + `${String(stat.mtime.getDate()).padStart(2, '0')} `
                            + `${String(stat.mtime.getHours()).padStart(2, '0')}:`
                            + `${String(stat.mtime.getMinutes()).padStart(2, '0')}`
                        : '';
                    return `${formatMode(stat.mode)} ${size.padStart(8)} ${modified} ${rawName}${suffix}`;
                };
                const listDirectory = (resolved, display) => {
                    let entries;
                    try {
                        entries = fs.readdirSync(resolved);
                    } catch (error) {
                        errors.push(`ls: ${display}: ${error.message}`);
                        return;
                    }
                    if (!all) entries = entries.filter((entry) => !entry.startsWith('.'));
                    entries.sort((a, b) => {
                        if (sortTime) {
                            const left = fs.lstatSync(path.join(resolved, a)).mtimeMs;
                            const right = fs.lstatSync(path.join(resolved, b)).mtimeMs;
                            return right - left || a.localeCompare(b);
                        }
                        return a.localeCompare(b);
                    });
                    if (reverse) entries.reverse();
                    if (targets.length > 1 || recursive) output.push(`${display}:`);
                    for (const entry of entries) {
                        const full = path.join(resolved, entry);
                        let entryStat;
                        try {
                            entryStat = long ? fs.lstatSync(full) : fs.statSync(full);
                        } catch (error) {
                            errors.push(`ls: ${entry}: ${error.message}`);
                            continue;
                        }
                        output.push(formatEntry(entry, entryStat));
                    }
                    if (recursive) {
                        for (const entry of entries) {
                            const full = path.join(resolved, entry);
                            try {
                                const stat = fs.lstatSync(full);
                                if (stat.isDirectory() && !stat.isSymbolicLink()) {
                                    listDirectory(full, display === '.' ? `./${entry}` : `${display}/${entry}`);
                                }
                            } catch {
                                // 条目在遍历期间消失时跳过。
                            }
                        }
                    }
                };
                for (const target of targets) {
                    let resolved;
                    try {
                        resolved = resolveEnvPath(activeShell, target, { mustExist: true });
                    } catch (error) {
                        errors.push(`ls: ${error.message}`);
                        continue;
                    }
                    const stat = fs.lstatSync(resolved);
                    if (!stat.isDirectory() || directoryOnly) {
                        output.push(formatEntry(target, stat));
                    } else {
                        listDirectory(resolved, target);
                    }
                }
                return {
                    code: errors.length ? 1 : 0,
                    stdout: formatPathList(output),
                    stderr: errors.length ? `${errors.join('\n')}\n` : '',
                };
            }
            case 'cat': {
                let numberAll = false;
                let numberNonBlank = false;
                const files = [];
                for (const arg of args) {
                    if (arg === '-n') numberAll = true;
                    else if (arg === '-b') numberNonBlank = true;
                    else if (arg !== '--') files.push(arg);
                }
                let text = readInputFiles(activeShell, files, input);
                if (numberAll || numberNonBlank) {
                    let lineNumber = 1;
                    text = splitNonEmptyLines(text).map((line) => {
                        if (!numberNonBlank || line.length) {
                            return `${String(lineNumber++).padStart(6, ' ')}\t${line}`;
                        }
                        return line;
                    }).join('\n') + (text.endsWith('\n') ? '\n' : '');
                }
                return ok(text);
            }
            case 'mkdir': {
                let recursive = false;
                let verbose = false;
                const targets = [];
                for (const arg of args) {
                    if (arg.startsWith('-') && arg.length > 1) {
                        if (arg.includes('p')) recursive = true;
                        if (arg.includes('v')) verbose = true;
                    } else if (arg !== '--') {
                        targets.push(arg);
                    }
                }
                if (!targets.length) return fail(1, 'mkdir: 需要目录名');
                const output = [];
                for (const target of targets) {
                    const resolved = resolveEnvPath(activeShell, target);
                    if (fs.existsSync(resolved) && !recursive) {
                        return fail(1, `mkdir: 目录已存在：${target}`);
                    }
                    fs.mkdirSync(resolved, { recursive });
                    if (verbose) output.push(`created directory '${target}'`);
                }
                return ok(formatPathList(output));
            }
            case 'rm': {
                let recursive = false;
                let force = false;
                let verbose = false;
                const targets = [];
                for (const arg of args) {
                    if (arg.startsWith('-') && arg.length > 1) {
                        if (arg.includes('r') || arg.includes('R')) recursive = true;
                        if (arg.includes('f')) force = true;
                        if (arg.includes('v')) verbose = true;
                    } else if (arg !== '--') {
                        targets.push(arg);
                    }
                }
                if (!targets.length) return fail(1, 'rm: 需要路径');
                const output = [];
                for (const target of targets) {
                    const resolved = resolveEnvPath(activeShell, target);
                    if (resolved === activeShell.home) {
                        return fail(1, 'rm: 拒绝删除终端环境根目录');
                    }
                    if (!fs.existsSync(resolved)) {
                        if (!force) return fail(1, `rm: 路径不存在：${target}`);
                        continue;
                    }
                    fs.rmSync(resolved, { recursive, force });
                    if (verbose) output.push(`removed '${target}'`);
                }
                return ok(formatPathList(output));
            }
            case 'cp': {
                let recursive = false;
                let noClobber = false;
                let verbose = false;
                const paths = [];
                for (const arg of args) {
                    if (arg.startsWith('-') && arg.length > 1) {
                        if (arg.includes('r') || arg.includes('R')) recursive = true;
                        if (arg.includes('n')) noClobber = true;
                        if (arg.includes('v')) verbose = true;
                    } else if (arg !== '--') {
                        paths.push(arg);
                    }
                }
                if (paths.length < 2) return fail(1, 'cp: 需要源路径和目标路径');
                const destination = resolveEnvPath(activeShell, paths[paths.length - 1]);
                const destStat = fs.existsSync(destination) ? fs.statSync(destination) : null;
                if (paths.length > 2 && !(destStat && destStat.isDirectory())) {
                    return fail(1, 'cp: 目标不是目录');
                }
                const output = [];
                for (const rawSource of paths.slice(0, -1)) {
                    const source = resolveEnvPath(activeShell, rawSource, { mustExist: true });
                    const target = destStat && destStat.isDirectory()
                        ? path.join(destination, path.basename(source))
                        : destination;
                    if (noClobber && fs.existsSync(target)) continue;
                    if (fs.statSync(source).isDirectory() && !recursive) {
                        return fail(1, `cp: 复制目录需要 -r：${rawSource}`);
                    }
                    fs.cpSync(source, target, { recursive, force: true });
                    if (verbose) output.push(`'${rawSource}' -> '${target}'`);
                }
                return ok(formatPathList(output));
            }
            case 'mv': {
                let noClobber = false;
                let verbose = false;
                const paths = [];
                for (const arg of args) {
                    if (arg.startsWith('-') && arg.length > 1) {
                        if (arg.includes('n')) noClobber = true;
                        if (arg.includes('v')) verbose = true;
                    } else if (arg !== '--') {
                        paths.push(arg);
                    }
                }
                if (paths.length < 2) return fail(1, 'mv: 需要源路径和目标路径');
                const destination = resolveEnvPath(activeShell, paths[paths.length - 1]);
                const destStat = fs.existsSync(destination) ? fs.statSync(destination) : null;
                if (paths.length > 2 && !(destStat && destStat.isDirectory())) {
                    return fail(1, 'mv: 目标不是目录');
                }
                const output = [];
                for (const rawSource of paths.slice(0, -1)) {
                    const source = resolveEnvPath(activeShell, rawSource, { mustExist: true });
                    const target = destStat && destStat.isDirectory()
                        ? path.join(destination, path.basename(source))
                        : destination;
                    if (noClobber && fs.existsSync(target)) continue;
                    try {
                        fs.renameSync(source, target);
                    } catch (error) {
                        if (error.code !== 'EXDEV') throw error;
                        fs.cpSync(source, target, { recursive: true, force: true });
                        fs.rmSync(source, { recursive: true, force: true });
                    }
                    if (verbose) output.push(`renamed '${rawSource}' -> '${target}'`);
                }
                return ok(formatPathList(output));
            }
            case 'touch': {
                let noCreate = false;
                const files = [];
                for (const arg of args) {
                    if (arg === '-c' || arg === '--no-create') noCreate = true;
                    else if (arg === '-a' || arg === '-m') continue;
                    else if (arg !== '--') files.push(arg);
                }
                if (!files.length) return fail(1, 'touch: 需要路径');
                const now = new Date();
                for (const target of files) {
                    const resolved = resolveEnvPath(activeShell, target);
                    if (fs.existsSync(resolved)) {
                        fs.utimesSync(resolved, now, now);
                    } else if (!noCreate) {
                        const fd = fs.openSync(resolved, 'a');
                        fs.closeSync(fd);
                    }
                }
                return ok();
            }
            case 'head':
            case 'tail': {
                let count = 10;
                let bytes = false;
                let follow = false;
                let quiet = false;
                let verbose = false;
                let index = 0;
                while (index < args.length) {
                    const arg = args[index];
                    if (arg === '--') {
                        index += 1;
                        break;
                    }
                    if (arg === '-n' && args[index + 1] !== undefined) {
                        count = Number.parseInt(args[index + 1], 10) || 0;
                        index += 2;
                        continue;
                    }
                    if (arg.startsWith('-n') && arg.length > 2) {
                        count = Number.parseInt(arg.slice(2), 10) || 0;
                        index += 1;
                        continue;
                    }
                    if (arg === '-c' && args[index + 1] !== undefined) {
                        bytes = true;
                        count = Number.parseInt(args[index + 1], 10) || 0;
                        index += 2;
                        continue;
                    }
                    if (arg.startsWith('-c') && arg.length > 2) {
                        bytes = true;
                        count = Number.parseInt(arg.slice(2), 10) || 0;
                        index += 1;
                        continue;
                    }
                    if (/^-\d+$/.test(arg)) {
                        count = Number.parseInt(arg.slice(1), 10) || 0;
                        index += 1;
                        continue;
                    }
                    if (arg === '-f' || arg === '-F') {
                        follow = true;
                        index += 1;
                        continue;
                    }
                    if (arg === '-q' || arg === '--quiet') {
                        quiet = true;
                        index += 1;
                        continue;
                    }
                    if (arg === '-v' || arg === '--verbose') {
                        verbose = true;
                        index += 1;
                        continue;
                    }
                    if (arg.startsWith('-') && arg.length > 1) {
                        index += 1;
                        continue;
                    }
                    break;
                }
                const files = args.slice(index);
                if (follow && name === 'tail') {
                    if (!options.streamStdout) {
                        return fail(1, 'tail -f 需要直接输出到终端，不能接管道或重定向');
                    }
                    if (!files.length) return fail(1, 'tail -f: 需要文件路径');
                    const resolved = resolveEnvPath(activeShell, files[0], { mustExist: true });
                    const initial = fs.readFileSync(resolved, 'utf8');
                    const initialLines = splitNonEmptyLines(initial);
                    if (initialLines.length) {
                        job.append(`${initialLines.slice(-count).join('\n')}\n`);
                    }
                    let position = fs.statSync(resolved).size;
                    while (!job.cancelled) {
                        await new Promise((resolve) => setTimeout(resolve, 250));
                        let size;
                        try {
                            size = fs.statSync(resolved).size;
                        } catch {
                            break;
                        }
                        if (size < position) position = 0;
                        if (size > position) {
                            const fd = fs.openSync(resolved, 'r');
                            try {
                                const buffer = Buffer.alloc(size - position);
                                fs.readSync(fd, buffer, 0, buffer.length, position);
                                job.append(buffer.toString('utf8'));
                            } finally {
                                fs.closeSync(fd);
                            }
                            position = size;
                        }
                    }
                    return { code: job.cancelled ? 130 : 0, stdout: '', stderr: '' };
                }
                const sources = files.length
                    ? files.map((file) => ({
                        name: file,
                        text: file === '-'
                            ? String(input || '')
                            : fs.readFileSync(
                                resolveEnvPath(activeShell, file, { mustExist: true }),
                                'utf8',
                            ),
                    }))
                    : [{ name: '', text: String(input || '') }];
                const output = [];
                for (const source of sources) {
                    if (sources.length > 1 && (verbose || !quiet)) {
                        output.push(`==> ${source.name} <==\n`);
                    }
                    if (bytes) {
                        const buffer = Buffer.from(source.text, 'utf8');
                        output.push(
                            (name === 'head'
                                ? buffer.subarray(0, count)
                                : buffer.subarray(Math.max(0, buffer.length - count))).toString('utf8'),
                        );
                    } else {
                        const lines = splitNonEmptyLines(source.text);
                        const selected = name === 'head'
                            ? lines.slice(0, count)
                            : lines.slice(-count);
                        output.push(selected.length ? `${selected.join('\n')}\n` : '');
                    }
                }
                return ok(output.join(''));
            }
            case 'less':
            case 'more':
                return runBuiltin(activeShell, ['cat', ...args], input, job, options);
            case 'wc': {
                let linesFlag = false;
                let wordsFlag = false;
                let bytesFlag = false;
                let charsFlag = false;
                const files = [];
                for (const arg of args) {
                    if (arg.startsWith('-') && arg.length > 1 && arg !== '--') {
                        if (arg.includes('l')) linesFlag = true;
                        if (arg.includes('w')) wordsFlag = true;
                        if (arg.includes('c')) bytesFlag = true;
                        if (arg.includes('m')) charsFlag = true;
                    } else if (arg !== '--') {
                        files.push(arg);
                    }
                }
                if (!linesFlag && !wordsFlag && !bytesFlag && !charsFlag) {
                    linesFlag = true;
                    wordsFlag = true;
                    bytesFlag = true;
                }
                const sources = files.length
                    ? files.map((file) => ({
                        name: file,
                        text: file === '-'
                            ? String(input || '')
                            : fs.readFileSync(
                                resolveEnvPath(activeShell, file, { mustExist: true }),
                                'utf8',
                            ),
                    }))
                    : [{ name: '', text: String(input || '') }];
                const counts = (text) => ({
                    l: (String(text).match(/\n/g) || []).length,
                    w: String(text).trim() ? String(text).trim().split(/\s+/).length : 0,
                    c: byteLength(text),
                    m: Array.from(String(text)).length,
                });
                const totals = { l: 0, w: 0, c: 0, m: 0 };
                const lines = [];
                for (const source of sources) {
                    const value = counts(source.text);
                    for (const key of Object.keys(totals)) totals[key] += value[key];
                    const parts = [];
                    if (linesFlag) parts.push(String(value.l).padStart(7));
                    if (wordsFlag) parts.push(String(value.w).padStart(7));
                    if (bytesFlag) parts.push(String(value.c).padStart(7));
                    if (charsFlag) parts.push(String(value.m).padStart(7));
                    lines.push(`${parts.join(' ')}${source.name ? ` ${source.name}` : ''}`);
                }
                if (sources.length > 1) {
                    const parts = [];
                    if (linesFlag) parts.push(String(totals.l).padStart(7));
                    if (wordsFlag) parts.push(String(totals.w).padStart(7));
                    if (bytesFlag) parts.push(String(totals.c).padStart(7));
                    if (charsFlag) parts.push(String(totals.m).padStart(7));
                    lines.push(`${parts.join(' ')} total`);
                }
                return ok(formatPathList(lines));
            }
            case 'tee': {
                let append = false;
                const files = [];
                for (const arg of args) {
                    if (arg === '-a' || arg === '--append') append = true;
                    else if (arg !== '--' && !arg.startsWith('-')) files.push(arg);
                }
                for (const file of files) {
                    const resolved = resolveEnvPath(activeShell, file);
                    writePathContent(resolved, String(input || ''), append);
                }
                return ok(String(input || ''));
            }
            case 'tac': {
                const files = args.filter((arg) => arg !== '--' && !arg.startsWith('-'));
                const lines = splitNonEmptyLines(readInputFiles(activeShell, files, input));
                return ok(lines.length ? `${lines.reverse().join('\n')}\n` : '');
            }
            case 'nl': {
                const files = args.filter((arg) => arg !== '--' && !arg.startsWith('-'));
                const text = readInputFiles(activeShell, files, input);
                const lines = splitNonEmptyLines(text);
                return ok(lines.length
                    ? `${lines.map((line, index) => `${String(index + 1).padStart(6, ' ')}\t${line}`).join('\n')}\n`
                    : '');
            }
            case 'rev': {
                const files = args.filter((arg) => arg !== '--' && !arg.startsWith('-'));
                const lines = splitNonEmptyLines(readInputFiles(activeShell, files, input));
                return ok(lines.length
                    ? `${lines.map((line) => Array.from(line).reverse().join('')).join('\n')}\n`
                    : '');
            }
            case 'grep':
            case 'egrep':
            case 'fgrep': {
                let ignoreCase = false;
                let lineNumbers = false;
                let invert = false;
                let countOnly = false;
                let listFiles = false;
                let listNonMatching = false;
                let quiet = false;
                let recursive = false;
                let fixed = false;
                let wordMatch = false;
                let wholeLine = false;
                let forceName = false;
                let noName = false;
                let maxCount = 0;
                let endOptions = false;
                const patterns = [];
                const positional = [];
                const includes = [];
                const excludes = [];
                const excludeDirs = [];
                for (let index = 0; index < args.length; index += 1) {
                    const arg = args[index];
                    if (!endOptions && arg === '--') {
                        endOptions = true;
                        continue;
                    }
                    if (!endOptions && (arg === '-e' || arg === '--regexp')) {
                        patterns.push(args[++index] || '');
                        continue;
                    }
                    if (!endOptions && arg === '-m' && args[index + 1] !== undefined) {
                        maxCount = Number.parseInt(args[++index], 10) || 0;
                        continue;
                    }
                    if (!endOptions && (arg === '--include' || arg === '--exclude'
                        || arg === '--exclude-dir') && args[index + 1] !== undefined) {
                        const value = args[++index];
                        if (arg === '--include') includes.push(value);
                        else if (arg === '--exclude') excludes.push(value);
                        else excludeDirs.push(value);
                        continue;
                    }
                    if (!endOptions && arg.startsWith('--include=')) {
                        includes.push(arg.slice(10));
                        continue;
                    }
                    if (!endOptions && arg.startsWith('--exclude=')) {
                        excludes.push(arg.slice(10));
                        continue;
                    }
                    if (!endOptions && arg.startsWith('--exclude-dir=')) {
                        excludeDirs.push(arg.slice(14));
                        continue;
                    }
                    if (!endOptions && arg.startsWith('-') && arg.length > 1) {
                        const chars = arg.slice(1);
                        for (const character of chars) {
                            if (character === 'i') ignoreCase = true;
                            else if (character === 'n') lineNumbers = true;
                            else if (character === 'v') invert = true;
                            else if (character === 'c') countOnly = true;
                            else if (character === 'l') listFiles = true;
                            else if (character === 'L') listNonMatching = true;
                            else if (character === 'q') quiet = true;
                            else if (character === 'r' || character === 'R') recursive = true;
                            else if (character === 'F') fixed = true;
                            else if (character === 'E') fixed = false;
                            else if (character === 'w') wordMatch = true;
                            else if (character === 'x') wholeLine = true;
                            else if (character === 'H') forceName = true;
                            else if (character === 'h') noName = true;
                        }
                        continue;
                    }
                    positional.push(arg);
                }
                if (name === 'egrep') fixed = false;
                if (name === 'fgrep') fixed = true;
                if (!patterns.length) {
                    if (!positional.length) return fail(2, `${name}: 需要模式`);
                    patterns.push(positional.shift());
                }
                let compiled;
                try {
                    compiled = patterns.map((pattern) => {
                        let source = fixed
                            ? pattern.replace(/[\\^$.*+?()[\]{}|]/g, '\\$&')
                            : pattern;
                        if (wordMatch) source = `\\b(?:${source})\\b`;
                        if (wholeLine) source = `^(?:${source})$`;
                        return new RegExp(source, ignoreCase ? 'i' : '');
                    });
                } catch (error) {
                    return fail(2, `${name}: 无效正则：${error.message}`);
                }
                const matchLine = (line) => compiled.some((regex) => regex.test(line)) !== invert;
                const files = [];
                const errors = [];
                if (recursive) {
                    const roots = positional.length ? positional : ['.'];
                    for (const rawRoot of roots) {
                        const root = resolveEnvPath(activeShell, rawRoot, { mustExist: true });
                        for (const entry of walkEntries(root, { includeDirs: false })) {
                            if (!entry.stat.isFile()) continue;
                            const base = path.basename(entry.path);
                            if (includes.length && !includes.some((pattern) => (
                                globSegmentRegex(pattern).test(base)
                            ))) continue;
                            if (excludes.some((pattern) => globSegmentRegex(pattern).test(base))) continue;
                            if (excludeDirs.some((pattern) => (
                                path.relative(root, entry.path).split(path.sep)
                                    .some((part) => globSegmentRegex(pattern).test(part))
                            ))) continue;
                            files.push({
                                name: path.relative(activeShell.cwd, entry.path) || base,
                                path: entry.path,
                            });
                        }
                    }
                } else if (positional.length) {
                    for (const file of positional) {
                        const resolved = resolveEnvPath(activeShell, file, { mustExist: true });
                        if (fs.statSync(resolved).isDirectory()) {
                            errors.push(`${name}: ${file}: 是目录`);
                        } else {
                            files.push({ name: file, path: resolved });
                        }
                    }
                } else {
                    files.push({ name: '', text: String(input || '') });
                }
                const showName = forceName || (!noName && (files.length > 1 || recursive));
                const output = [];
                let anyMatched = false;
                for (const file of files) {
                    const text = file.text !== undefined
                        ? file.text
                        : fs.readFileSync(file.path, 'utf8');
                    const lines = splitNonEmptyLines(text);
                    let matches = 0;
                    let printedFile = false;
                    for (let lineIndex = 0; lineIndex < lines.length; lineIndex += 1) {
                        const line = lines[lineIndex];
                        if (!matchLine(line)) continue;
                        matches += 1;
                        anyMatched = true;
                        if (quiet) return ok();
                        if (listFiles || listNonMatching) {
                            if (listFiles && file.name && !printedFile) {
                                output.push(file.name);
                                printedFile = true;
                            }
                            continue;
                        }
                        if (countOnly) continue;
                        const prefix = [
                            showName && file.name ? `${file.name}:` : '',
                            lineNumbers ? `${lineIndex + 1}:` : '',
                        ].join('');
                        output.push(`${prefix}${line}`);
                        if (maxCount && matches >= maxCount) break;
                    }
                    if (listNonMatching && matches === 0 && file.name) output.push(file.name);
                    if (countOnly) {
                        output.push(`${showName && file.name ? `${file.name}:` : ''}${matches}`);
                    }
                }
                return {
                    code: errors.length ? 2 : (anyMatched ? 0 : 1),
                    stdout: formatPathList(output),
                    stderr: errors.length ? `${errors.join('\n')}\n` : '',
                };
            }
            case 'find': {
                const roots = [];
                const predicates = [];
                let maxDepth = Infinity;
                let minDepth = 0;
                let print = false;
                let print0 = false;
                let deleteMatches = false;
                let negateNext = false;
                for (let index = 0; index < args.length; index += 1) {
                    const arg = args[index];
                    if (!arg.startsWith('-') && !args.slice(0, index).some((item) => item.startsWith('-'))) {
                        roots.push(arg);
                        continue;
                    }
                    if (arg === '!' || arg === '-not') {
                        negateNext = true;
                        continue;
                    }
                    if (arg === '-name' || arg === '-iname') {
                        const pattern = args[++index] || '';
                        const regex = globSegmentRegex(pattern, { caseInsensitive: arg === '-iname' });
                        predicates.push({
                            negate: negateNext,
                            test: (current) => regex.test(path.basename(current)),
                        });
                        negateNext = false;
                        continue;
                    }
                    if (arg === '-path' || arg === '-ipath') {
                        const pattern = args[++index] || '';
                        const source = pattern
                            .replace(/[.+^${}()|[\]\\]/g, '\\$&')
                            .replace(/\*/g, '.*')
                            .replace(/\?/g, '.');
                        const regex = new RegExp(`^${source}$`, arg === '-ipath' ? 'i' : '');
                        predicates.push({
                            negate: negateNext,
                            test: (current) => regex.test(path.relative(activeShell.cwd, current)),
                        });
                        negateNext = false;
                        continue;
                    }
                    if (arg === '-type') {
                        const type = args[++index] || '';
                        predicates.push({
                            negate: negateNext,
                            test: (current) => {
                                const stat = fs.lstatSync(current);
                                if (type === 'f') return stat.isFile();
                                if (type === 'd') return stat.isDirectory();
                                if (type === 'l') return stat.isSymbolicLink();
                                return false;
                            },
                        });
                        negateNext = false;
                        continue;
                    }
                    if (arg === '-maxdepth') {
                        maxDepth = Math.max(0, Number.parseInt(args[++index] || '0', 10) || 0);
                        continue;
                    }
                    if (arg === '-mindepth') {
                        minDepth = Math.max(0, Number.parseInt(args[++index] || '0', 10) || 0);
                        continue;
                    }
                    if (arg === '-print') {
                        print = true;
                        continue;
                    }
                    if (arg === '-print0') {
                        print0 = true;
                        print = true;
                        continue;
                    }
                    if (arg === '-delete') {
                        deleteMatches = true;
                        continue;
                    }
                }
                if (!roots.length) roots.push('.');
                const matches = [];
                const errors = [];
                for (const rawRoot of roots) {
                    let root;
                    try {
                        root = resolveEnvPath(activeShell, rawRoot, { mustExist: true });
                    } catch (error) {
                        errors.push(`find: ${error.message}`);
                        continue;
                    }
                    for (const entry of walkEntries(root, { maxDepth, includeDirs: true })) {
                        if (entry.depth < minDepth) continue;
                        const matched = predicates.every((predicate) => (
                            predicate.test(entry.path) !== predicate.negate
                        ));
                        if (!matched) continue;
                        matches.push({ ...entry, rawRoot, root });
                    }
                }
                if (deleteMatches) {
                    const ordered = [...matches]
                        .filter((entry) => entry.path !== entry.root)
                        .sort((left, right) => right.depth - left.depth);
                    for (const entry of ordered) {
                        try {
                            fs.rmSync(entry.path, { recursive: entry.stat.isDirectory(), force: true });
                        } catch (error) {
                            errors.push(`find: ${error.message}`);
                        }
                    }
                }
                const output = [];
                if (!deleteMatches || print) {
                    for (const entry of matches) {
                        const display = path.isAbsolute(entry.rawRoot)
                            ? entry.path
                            : path.relative(activeShell.cwd, entry.path) || '.';
                        if (print0) output.push(`${display}\0`);
                        else output.push(display);
                    }
                }
                return {
                    code: errors.length ? 1 : 0,
                    stdout: print0 ? output.join('') : formatPathList(output),
                    stderr: errors.length ? `${errors.join('\n')}\n` : '',
                };
            }
            case 'rmdir': {
                let parents = false;
                const targets = [];
                for (const arg of args) {
                    if (arg === '-p' || arg === '--parents') parents = true;
                    else if (arg !== '--') targets.push(arg);
                }
                if (!targets.length) return fail(1, 'rmdir: 需要目录名');
                for (const target of targets) {
                    let current = resolveEnvPath(activeShell, target, { mustExist: true });
                    while (current !== activeShell.home) {
                        if (!fs.statSync(current).isDirectory()) {
                            return fail(1, `rmdir: 不是目录：${target}`);
                        }
                        fs.rmdirSync(current);
                        if (!parents) break;
                        const parent = path.dirname(current);
                        if (parent === current) break;
                        current = parent;
                    }
                }
                return ok();
            }
            case 'ln': {
                let symbolic = false;
                let force = false;
                let noDereference = false;
                let verbose = false;
                const paths = [];
                for (const arg of args) {
                    if (arg.startsWith('-') && arg.length > 1 && arg !== '--') {
                        if (arg.includes('s')) symbolic = true;
                        if (arg.includes('f')) force = true;
                        if (arg.includes('n')) noDereference = true;
                        if (arg.includes('v')) verbose = true;
                    } else if (arg !== '--') {
                        paths.push(arg);
                    }
                }
                if (paths.length < 2) return fail(1, 'ln: 需要源路径和目标路径');
                const destination = resolveEnvPath(activeShell, paths[paths.length - 1]);
                const destStat = fs.existsSync(destination) ? fs.lstatSync(destination) : null;
                if (paths.length > 2 && !(destStat && destStat.isDirectory())) {
                    return fail(1, 'ln: 目标不是目录');
                }
                const output = [];
                for (const rawSource of paths.slice(0, -1)) {
                    const source = resolveEnvPath(activeShell, rawSource, {
                        mustExist: !symbolic,
                    });
                    const target = destStat && destStat.isDirectory() && !noDereference
                        ? path.join(destination, path.basename(source))
                        : destination;
                    if (fs.existsSync(target)) {
                        if (!force) return fail(1, `ln: 目标已存在：${target}`);
                        fs.rmSync(target, { recursive: true, force: true });
                    }
                    if (symbolic) fs.symlinkSync(source, target);
                    else fs.linkSync(source, target);
                    if (verbose) output.push(`'${target}' => '${source}'`);
                }
                return ok(formatPathList(output));
            }
            case 'chmod': {
                let recursive = false;
                const positional = [];
                for (const arg of args) {
                    if (arg === '-R' || arg === '--recursive') recursive = true;
                    else if (arg !== '--') positional.push(arg);
                }
                if (positional.length < 2) return fail(1, 'chmod: 需要模式和路径');
                const modeSpec = positional.shift();
                const applyToPath = (target) => {
                    const stat = fs.lstatSync(target);
                    let next = stat.mode & 0o7777;
                    if (/^[0-7]{3,4}$/.test(modeSpec)) {
                        next = Number.parseInt(modeSpec, 8);
                    } else {
                        for (const clause of modeSpec.split(',')) {
                            const match = clause.match(/^([ugoa]*)([+=-])([rwxXst]*)$/);
                            if (!match) throw new Error(`无效模式：${modeSpec}`);
                            const [, whoRaw, operation, perms] = match;
                            const who = whoRaw || 'a';
                            const classes = [];
                            if (who.includes('a') || who.includes('u')) classes.push(6);
                            if (who.includes('a') || who.includes('g')) classes.push(3);
                            if (who.includes('a') || who.includes('o')) classes.push(0);
                            let mask = 0;
                            if (perms.includes('r')) mask |= 4;
                            if (perms.includes('w')) mask |= 2;
                            if (perms.includes('x') || (perms.includes('X') && stat.isDirectory())) mask |= 1;
                            if (perms.includes('s')) mask |= 0o4000;
                            if (perms.includes('t')) mask |= 0o1000;
                            for (const shift of classes) {
                                const bits = (mask & 7) << shift;
                                if (operation === '+') next |= bits;
                                else if (operation === '-') next &= ~bits;
                                else next = (next & ~(7 << shift)) | bits;
                            }
                        }
                    }
                    fs.chmodSync(target, next);
                };
                for (const rawTarget of positional) {
                    const target = resolveEnvPath(activeShell, rawTarget, { mustExist: true });
                    const entries = recursive && fs.statSync(target).isDirectory()
                        ? walkEntries(target).map((entry) => entry.path)
                        : [target];
                    for (const entry of entries) applyToPath(entry);
                }
                return ok();
            }
            case 'truncate': {
                let sizeRaw = '';
                const files = [];
                for (let index = 0; index < args.length; index += 1) {
                    if (args[index] === '-s' && args[index + 1] !== undefined) {
                        sizeRaw = args[++index];
                    } else if (args[index].startsWith('-s')) {
                        sizeRaw = args[index].slice(2);
                    } else if (args[index] !== '--' && !args[index].startsWith('-')) {
                        files.push(args[index]);
                    }
                }
                if (!sizeRaw || !files.length) return fail(1, 'truncate: 需要 -s 大小和路径');
                const relative = /^[+-]/.test(sizeRaw);
                const parsed = parseByteSize(sizeRaw.replace(/^[+-]/, ''));
                if (parsed === null) return fail(1, `truncate: 无效大小：${sizeRaw}`);
                for (const file of files) {
                    const resolved = resolveEnvPath(activeShell, file);
                    if (!fs.existsSync(resolved)) {
                        const fd = fs.openSync(resolved, 'a');
                        fs.closeSync(fd);
                    }
                    const current = fs.statSync(resolved).size;
                    let size = parsed;
                    if (relative) {
                        size = sizeRaw.startsWith('+') ? current + parsed : Math.max(0, current - parsed);
                    }
                    fs.truncateSync(resolved, size);
                }
                return ok();
            }
            case 'tree': {
                let all = false;
                let directoriesOnly = false;
                let maxDepth = Infinity;
                const positional = [];
                for (let index = 0; index < args.length; index += 1) {
                    const arg = args[index];
                    if (arg === '-a') all = true;
                    else if (arg === '-d') directoriesOnly = true;
                    else if (arg === '-L' && args[index + 1] !== undefined) {
                        maxDepth = Math.max(0, Number.parseInt(args[++index], 10) || 0);
                    } else if (arg !== '--' && !arg.startsWith('-')) positional.push(arg);
                }
                const rawRoot = positional[0] || '.';
                const root = resolveEnvPath(activeShell, rawRoot, { mustExist: true });
                if (!fs.statSync(root).isDirectory()) return fail(1, `tree: 不是目录：${rawRoot}`);
                const output = [rawRoot];
                let directoryCount = 0;
                let fileCount = 0;
                const render = (current, prefix, depth) => {
                    if (depth > maxDepth) return;
                    let entries = fs.readdirSync(current).sort();
                    if (!all) entries = entries.filter((entry) => !entry.startsWith('.'));
                    const visible = entries.filter((entry) => {
                        if (!directoriesOnly) return true;
                        try {
                            return fs.lstatSync(path.join(current, entry)).isDirectory();
                        } catch {
                            return false;
                        }
                    });
                    visible.forEach((entry, index) => {
                        const full = path.join(current, entry);
                        const last = index === visible.length - 1;
                        const stat = fs.lstatSync(full);
                        output.push(`${prefix}${last ? '└── ' : '├── '}${entry}`);
                        if (stat.isDirectory() && !stat.isSymbolicLink()) {
                            directoryCount += 1;
                            render(full, `${prefix}${last ? '    ' : '│   '}`, depth + 1);
                        } else {
                            fileCount += 1;
                        }
                    });
                };
                render(root, '', 1);
                output.push('', `${directoryCount} directories, ${fileCount} files`);
                return ok(formatPathList(output));
            }
            case 'stat': {
                let dereference = false;
                let format = '';
                const files = [];
                for (let index = 0; index < args.length; index += 1) {
                    const arg = args[index];
                    if (arg === '-L' || arg === '--dereference') dereference = true;
                    else if (arg === '-c' && args[index + 1] !== undefined) format = args[++index];
                    else if (arg.startsWith('--format=')) format = arg.slice(9);
                    else if (arg !== '--' && !arg.startsWith('-')) files.push(arg);
                }
                if (!files.length) return fail(1, 'stat: 需要路径');
                const output = [];
                for (const file of files) {
                    const resolved = resolveEnvPath(activeShell, file, { mustExist: true });
                    const stat = dereference ? fs.statSync(resolved) : fs.lstatSync(resolved);
                    const type = stat.isSymbolicLink()
                        ? 'symbolic link'
                        : stat.isDirectory()
                            ? 'directory'
                            : stat.isFile()
                                ? 'regular file'
                                : 'other';
                    if (format) {
                        output.push(format
                            .replace(/%n/g, file)
                            .replace(/%s/g, String(stat.size))
                            .replace(/%F/g, type)
                            .replace(/%a/g, (stat.mode & 0o7777).toString(8))
                            .replace(/%A/g, formatMode(stat.mode))
                            .replace(/%Y/g, String(Math.floor(stat.mtimeMs / 1000)))
                            .replace(/%y/g, stat.mtime.toISOString()));
                    } else {
                        output.push(`  File: ${file}`);
                        output.push(`  Size: ${stat.size}`);
                        output.push(`  Type: ${type}`);
                        output.push(`  Mode: ${formatMode(stat.mode)} (${(stat.mode & 0o7777).toString(8)})`);
                        output.push(`Modify: ${stat.mtime.toISOString()}`);
                    }
                }
                return ok(formatPathList(output));
            }
            case 'file': {
                const files = args.filter((arg) => arg !== '--' && !arg.startsWith('-'));
                if (!files.length) return fail(1, 'file: 需要路径');
                const output = [];
                for (const file of files) {
                    const resolved = resolveEnvPath(activeShell, file, { mustExist: true });
                    const stat = fs.lstatSync(resolved);
                    let description = 'data';
                    if (stat.isSymbolicLink()) {
                        description = `symbolic link to ${fs.readlinkSync(resolved)}`;
                    } else if (stat.isDirectory()) {
                        description = 'directory';
                    } else if (stat.isFile()) {
                        const buffer = Buffer.alloc(16);
                        const fd = fs.openSync(resolved, 'r');
                        let count = 0;
                        try {
                            count = fs.readSync(fd, buffer, 0, buffer.length, 0);
                        } finally {
                            fs.closeSync(fd);
                        }
                        const data = buffer.subarray(0, count);
                        if (data.subarray(0, 8).toString('hex') === '89504e470d0a1a0a') description = 'PNG image data';
                        else if (data[0] === 0xff && data[1] === 0xd8) description = 'JPEG image data';
                        else if (data.subarray(0, 3).toString() === 'GIF') description = 'GIF image data';
                        else if (data.subarray(0, 4).toString() === '%PDF') description = 'PDF document';
                        else if (data.subarray(0, 2).toString() === 'PK') description = 'Zip archive data';
                        else if (data[0] === 0x1f && data[1] === 0x8b) description = 'gzip compressed data';
                        else if (!data.includes(0)) description = 'text';
                    }
                    output.push(`${file}: ${description}`);
                }
                return ok(formatPathList(output));
            }
            case 'du': {
                let summary = false;
                let human = false;
                let allFiles = false;
                let maxDepth = Infinity;
                const targets = [];
                for (let index = 0; index < args.length; index += 1) {
                    const arg = args[index];
                    if (arg === '-s') summary = true;
                    else if (arg === '-h') human = true;
                    else if (arg === '-a') allFiles = true;
                    else if (arg === '-d' && args[index + 1] !== undefined) {
                        maxDepth = Math.max(0, Number.parseInt(args[++index], 10) || 0);
                    } else if (arg !== '--' && !arg.startsWith('-')) targets.push(arg);
                }
                if (!targets.length) targets.push('.');
                const output = [];
                const measure = (current) => {
                    const stat = fs.lstatSync(current);
                    if (!stat.isDirectory() || stat.isSymbolicLink()) return stat.size;
                    let total = stat.size;
                    for (const entry of fs.readdirSync(current)) {
                        total += measure(path.join(current, entry));
                    }
                    return total;
                };
                for (const target of targets) {
                    const root = resolveEnvPath(activeShell, target, { mustExist: true });
                    if (summary) {
                        const size = measure(root);
                        output.push(`${human ? humanSize(size) : size}\t${target}`);
                        continue;
                    }
                    const entries = walkEntries(root, { maxDepth: maxDepth + 1 });
                    for (const entry of entries) {
                        if (entry.depth > maxDepth) continue;
                        if (!allFiles && !entry.stat.isDirectory()) continue;
                        const size = measure(entry.path);
                        const display = path.relative(activeShell.cwd, entry.path) || '.';
                        output.push(`${human ? humanSize(size) : size}\t${display}`);
                    }
                }
                return ok(formatPathList(output));
            }
            case 'basename': {
                if (!args.length) return fail(1, 'basename: 需要路径');
                let value = path.basename(args[0].replace(/\/+$/, '') || '/');
                if (args[1] && value.endsWith(args[1])) value = value.slice(0, -args[1].length);
                return ok(`${value}\n`);
            }
            case 'dirname': {
                if (!args.length) return fail(1, 'dirname: 需要路径');
                return ok(`${path.dirname(args[0])}\n`);
            }
            case 'realpath': {
                const positional = args.filter((arg) => arg !== '--' && !arg.startsWith('-'));
                if (!positional.length) return fail(1, 'realpath: 需要路径');
                const output = positional.map((target) => {
                    const resolved = resolveEnvPath(activeShell, target);
                    return fs.existsSync(resolved) ? fs.realpathSync(resolved) : resolved;
                });
                return ok(formatPathList(output));
            }
            case 'readlink': {
                let canonical = false;
                const positional = [];
                for (const arg of args) {
                    if (arg === '-f' || arg === '-e' || arg === '-m') canonical = true;
                    else if (arg !== '--' && !arg.startsWith('-')) positional.push(arg);
                }
                if (!positional.length) return fail(1, 'readlink: 需要路径');
                const output = [];
                const errors = [];
                for (const target of positional) {
                    try {
                        const resolved = resolveEnvPath(activeShell, target);
                        if (canonical) {
                            output.push(fs.existsSync(resolved) ? fs.realpathSync(resolved) : resolved);
                        } else {
                            output.push(fs.readlinkSync(resolved));
                        }
                    } catch (error) {
                        errors.push(`readlink: ${target}: ${error.message}`);
                    }
                }
                return {
                    code: errors.length ? 1 : 0,
                    stdout: formatPathList(output),
                    stderr: errors.length ? `${errors.join('\n')}\n` : '',
                };
            }
            case 'sort': {
                let reverse = false;
                let numeric = false;
                let unique = false;
                let fold = false;
                let keyField = 0;
                let separator = null;
                const files = [];
                for (let index = 0; index < args.length; index += 1) {
                    const arg = args[index];
                    if (arg === '-k' && args[index + 1] !== undefined) {
                        keyField = Number.parseInt(args[++index].split(',')[0], 10) || 0;
                    } else if (arg === '-t' && args[index + 1] !== undefined) {
                        separator = args[++index];
                    } else if (arg.startsWith('-') && arg.length > 1 && arg !== '--') {
                        const chars = arg.slice(1);
                        if (chars.includes('r')) reverse = true;
                        if (chars.includes('n')) numeric = true;
                        if (chars.includes('u')) unique = true;
                        if (chars.includes('f')) fold = true;
                    } else if (arg !== '--') {
                        files.push(arg);
                    }
                }
                const lines = splitNonEmptyLines(readInputFiles(activeShell, files, input));
                const keyOf = (line) => {
                    if (!keyField) return line;
                    const fields = separator
                        ? line.split(separator)
                        : line.trim().split(/\s+/);
                    return fields[keyField - 1] || '';
                };
                lines.sort((left, right) => {
                    const a = keyOf(left);
                    const b = keyOf(right);
                    let order;
                    if (numeric) order = parseSortableNumber(a) - parseSortableNumber(b);
                    else if (fold) order = a.toLowerCase().localeCompare(b.toLowerCase());
                    else order = a.localeCompare(b);
                    return reverse ? -order : order;
                });
                const result = unique
                    ? lines.filter((line, index) => index === 0 || keyOf(line) !== keyOf(lines[index - 1]))
                    : lines;
                return ok(result.length ? `${result.join('\n')}\n` : '');
            }
            case 'uniq': {
                let count = false;
                let duplicates = false;
                let onlyUnique = false;
                let ignoreCase = false;
                const files = [];
                for (const arg of args) {
                    if (arg.startsWith('-') && arg.length > 1 && arg !== '--') {
                        if (arg.includes('c')) count = true;
                        if (arg.includes('d')) duplicates = true;
                        if (arg.includes('u')) onlyUnique = true;
                        if (arg.includes('i')) ignoreCase = true;
                    } else if (arg !== '--') {
                        files.push(arg);
                    }
                }
                const text = readInputFiles(activeShell, files.slice(0, 1), input);
                const lines = splitNonEmptyLines(text);
                const output = [];
                for (let index = 0; index < lines.length;) {
                    let end = index + 1;
                    const key = ignoreCase ? lines[index].toLowerCase() : lines[index];
                    while (end < lines.length
                        && (ignoreCase ? lines[end].toLowerCase() : lines[end]) === key) {
                        end += 1;
                    }
                    const occurrences = end - index;
                    if ((!duplicates || occurrences > 1) && (!onlyUnique || occurrences === 1)) {
                        output.push(`${count ? `${String(occurrences).padStart(7, ' ')} ` : ''}${lines[index]}`);
                    }
                    index = end;
                }
                return ok(output.length ? `${output.join('\n')}\n` : '');
            }
            case 'cut': {
                let delimiter = '\t';
                let fieldList = null;
                let charList = null;
                let suppress = false;
                const files = [];
                for (let index = 0; index < args.length; index += 1) {
                    const arg = args[index];
                    if (arg === '-d' && args[index + 1] !== undefined) delimiter = args[++index];
                    else if (arg === '-f' && args[index + 1] !== undefined) fieldList = parseRangeList(args[++index]);
                    else if (arg === '-c' && args[index + 1] !== undefined) charList = parseRangeList(args[++index]);
                    else if (arg === '-s') suppress = true;
                    else if (arg.startsWith('-') && arg.length > 1 && arg !== '--') {
                        if (arg.includes('s')) suppress = true;
                    } else if (arg !== '--') {
                        files.push(arg);
                    }
                }
                if (!fieldList && !charList) return fail(1, 'cut: 需要 -f 或 -c');
                const lines = splitNonEmptyLines(readInputFiles(activeShell, files, input));
                const output = [];
                for (const line of lines) {
                    if (charList) {
                        const chars = Array.from(line);
                        output.push(charList.map((position) => chars[position - 1] ?? '').join(''));
                    } else if (!line.includes(delimiter)) {
                        if (!suppress) output.push(line);
                    } else {
                        const fields = line.split(delimiter);
                        output.push(fieldList.map((position) => fields[position - 1] ?? '').join(delimiter));
                    }
                }
                return ok(output.length ? `${output.join('\n')}\n` : '');
            }
            case 'tr': {
                let deleteMode = false;
                let squeeze = false;
                let complement = false;
                const positional = [];
                for (const arg of args) {
                    if (arg.startsWith('-') && arg.length > 1 && arg !== '--') {
                        if (arg.includes('d')) deleteMode = true;
                        if (arg.includes('s')) squeeze = true;
                        if (arg.includes('c') || arg.includes('C')) complement = true;
                    } else {
                        positional.push(arg);
                    }
                }
                const expandSet = (value) => {
                    const chars = [];
                    for (let index = 0; index < value.length; index += 1) {
                        if (value[index + 1] === '-' && value[index + 2]) {
                            const start = value.charCodeAt(index);
                            const end = value.charCodeAt(index + 2);
                            for (let code = start; code <= end; code += 1) chars.push(String.fromCharCode(code));
                            index += 2;
                        } else {
                            chars.push(value[index]);
                        }
                    }
                    return chars;
                };
                const set1 = expandSet(positional[0] || '');
                const set2 = expandSet(positional[1] || '');
                let text = Array.from(String(input || ''));
                if (deleteMode) {
                    const remove = new Set(complement
                        ? text.filter((character) => !set1.includes(character))
                        : set1);
                    text = text.filter((character) => !remove.has(character));
                } else if (set1.length) {
                    if (complement) {
                        let next = 0;
                        text = text.map((character) => {
                            if (set1.includes(character)) return character;
                            const replacement = set2[next % set2.length] ?? character;
                            next += 1;
                            return replacement;
                        });
                    } else {
                        const map = new Map(set1.map((character, index) => (
                            [character, set2[index] ?? set2[set2.length - 1] ?? character]
                        )));
                        text = text.map((character) => map.get(character) ?? character);
                    }
                }
                if (squeeze) {
                    const squeezeSet = new Set(set2.length ? set2 : set1);
                    text = text.filter((character, index) => (
                        index === 0 || character !== text[index - 1] || !squeezeSet.has(character)
                    ));
                }
                return ok(text.join(''));
            }
            case 'sed': {
                let quiet = false;
                let inPlace = null;
                const expressions = [];
                const files = [];
                for (let index = 0; index < args.length; index += 1) {
                    const arg = args[index];
                    if (arg === '-n') quiet = true;
                    else if (arg === '-e' && args[index + 1] !== undefined) expressions.push(args[++index]);
                    else if (arg === '-i' || arg === '--in-place') inPlace = '';
                    else if (arg.startsWith('-i')) inPlace = arg.slice(2);
                    else if (arg !== '--') files.push(arg);
                }
                if (!expressions.length && files.length) expressions.push(files.shift());
                if (!expressions.length) return fail(1, 'sed: 需要脚本');
                const parseScript = (script) => {
                    let rest = script.trim();
                    let start = null;
                    let end = null;
                    const range = rest.match(/^(\d+)(?:,(\d+))?/);
                    if (range) {
                        start = Number(range[1]);
                        end = range[2] ? Number(range[2]) : start;
                        rest = rest.slice(range[0].length);
                    }
                    if (rest[0] === 's' && rest[1]) {
                        const delimiter = rest[1];
                        let pattern = '';
                        let replacement = '';
                        let flags = '';
                        let index = 2;
                        for (; index < rest.length; index += 1) {
                            if (rest[index] === '\\' && index + 1 < rest.length) {
                                pattern += rest[index] + rest[index + 1];
                                index += 1;
                            } else if (rest[index] === delimiter) {
                                index += 1;
                                break;
                            } else {
                                pattern += rest[index];
                            }
                        }
                        for (; index < rest.length; index += 1) {
                            if (rest[index] === '\\' && index + 1 < rest.length) {
                                replacement += rest[index] + rest[index + 1];
                                index += 1;
                            } else if (rest[index] === delimiter) {
                                index += 1;
                                break;
                            } else {
                                replacement += rest[index];
                            }
                        }
                        flags = rest.slice(index);
                        return { start, end, type: 's', pattern, replacement, flags };
                    }
                    return { start, end, type: rest[0] || 'p', pattern: '', replacement: '', flags: '' };
                };
                const commands = expressions.flatMap((expression) => expression
                    .split(';')
                    .map((part) => part.trim())
                    .filter(Boolean)
                    .map(parseScript));
                const transform = (text) => {
                    const lines = splitNonEmptyLines(text);
                    const output = [];
                    for (let lineIndex = 0; lineIndex < lines.length; lineIndex += 1) {
                        let line = lines[lineIndex];
                        let deleted = false;
                        let printExtra = false;
                        for (const command of commands) {
                            const lineNumber = lineIndex + 1;
                            const inRange = (command.start === null
                                || (lineNumber >= command.start && lineNumber <= command.end));
                            if (!inRange) continue;
                            if (command.type === 's') {
                                const regex = new RegExp(
                                    command.pattern,
                                    command.flags.includes('i') ? 'gi' : 'g',
                                );
                                line = line.replace(regex, (match, ...groups) => {
                                    let replacement = command.replacement;
                                    replacement = replacement.replace(/&/g, match);
                                    replacement = replacement.replace(/\\(\d)/g, (_m, digit) => (
                                        groups[Number(digit) - 1] ?? ''
                                    ));
                                    return replacement;
                                });
                            } else if (command.type === 'd') {
                                deleted = true;
                                break;
                            } else if (command.type === 'p') {
                                printExtra = true;
                            }
                        }
                        if (!deleted && !quiet) output.push(line);
                        if (!deleted && printExtra) output.push(line);
                    }
                    return output.length ? `${output.join('\n')}\n` : '';
                };
                if (inPlace !== null) {
                    if (!files.length) return fail(1, 'sed -i: 需要文件');
                    for (const file of files) {
                        const resolved = resolveEnvPath(activeShell, file, { mustExist: true });
                        const original = fs.readFileSync(resolved, 'utf8');
                        if (inPlace) fs.writeFileSync(`${resolved}${inPlace}`, original);
                        fs.writeFileSync(resolved, transform(original));
                    }
                    return ok();
                }
                return ok(transform(readInputFiles(activeShell, files, input)));
            }
            case 'diff': {
                let quiet = false;
                const files = [];
                for (const arg of args) {
                    if (arg === '-q' || arg === '--brief') quiet = true;
                    else if (arg !== '--' && !arg.startsWith('-')) files.push(arg);
                }
                if (files.length < 2) return fail(2, 'diff: 需要两个文件');
                const left = readInputFiles(activeShell, [files[0]], input);
                const right = readInputFiles(activeShell, [files[1]], input);
                if (left === right) return ok();
                if (quiet) return { code: 1, stdout: '', stderr: `Files ${files[0]} and ${files[1]} differ\n` };
                const a = splitNonEmptyLines(left);
                const b = splitNonEmptyLines(right);
                let prefix = 0;
                while (prefix < a.length && prefix < b.length && a[prefix] === b[prefix]) prefix += 1;
                let suffix = 0;
                while (suffix < a.length - prefix && suffix < b.length - prefix
                    && a[a.length - 1 - suffix] === b[b.length - 1 - suffix]) suffix += 1;
                const removed = a.slice(prefix, a.length - suffix);
                const added = b.slice(prefix, b.length - suffix);
                const output = [
                    `--- ${files[0]}`,
                    `+++ ${files[1]}`,
                    `@@ -${prefix + 1},${removed.length} +${prefix + 1},${added.length} @@`,
                    ...removed.map((line) => `-${line}`),
                    ...added.map((line) => `+${line}`),
                ];
                return { code: 1, stdout: formatPathList(output), stderr: '' };
            }
            case 'xargs': {
                let nullSeparated = false;
                let noRunIfEmpty = false;
                let replaceToken = '';
                let batchSize = 0;
                const command = [];
                for (let index = 0; index < args.length; index += 1) {
                    const arg = args[index];
                    if (!command.length && arg === '-0') nullSeparated = true;
                    else if (!command.length && arg === '-r') noRunIfEmpty = true;
                    else if (!command.length && arg === '-I' && args[index + 1]) {
                        replaceToken = args[++index];
                    } else if (!command.length && arg === '-n' && args[index + 1]) {
                        batchSize = Number.parseInt(args[++index], 10) || 0;
                    } else if (!command.length && arg === '--') {
                        command.push(...args.slice(index + 1));
                        break;
                    } else {
                        command.push(...args.slice(index));
                        break;
                    }
                }
                const baseCommand = command.length ? command[0] : 'echo';
                const baseArgs = command.slice(1);
                const tokens = nullSeparated
                    ? String(input || '').split('\0').filter(Boolean)
                    : String(input || '').match(/(?:[^\s"']+|"[^"]*"|'[^']*')+/g)?.map((token) => (
                        token.replace(/^(['"])(.*)\1$/, '$2')
                    )) || [];
                if (!tokens.length && noRunIfEmpty) return ok();
                let code = 0;
                const output = [];
                const errors = [];
                const runBatch = async (batch) => {
                    const effectiveArgs = replaceToken
                        ? baseArgs.map((item) => item.replaceAll(replaceToken, batch[0] || ''))
                        : [...baseArgs, ...batch];
                    const result = await runCommand(
                        activeShell,
                        [baseCommand, ...effectiveArgs],
                        '',
                        job,
                        { streamStdout: false, streamStderr: false },
                    );
                    output.push(result.stdout || '');
                    if (result.stderr) errors.push(result.stderr);
                    if (result.code !== 0) code = result.code;
                };
                if (replaceToken) {
                    for (const token of tokens) await runBatch([token]);
                } else if (batchSize > 0) {
                    for (let index = 0; index < tokens.length; index += batchSize) {
                        await runBatch(tokens.slice(index, index + batchSize));
                    }
                } else {
                    await runBatch(tokens);
                }
                return { code, stdout: output.join(''), stderr: errors.join('') };
            }
            case 'base64': {
                let decode = false;
                const files = [];
                for (const arg of args) {
                    if (arg === '-d' || arg === '-D' || arg === '--decode') decode = true;
                    else if (arg === '-w' || arg.startsWith('-w')) continue;
                    else if (arg !== '--' && !arg.startsWith('-')) files.push(arg);
                }
                const text = readInputFiles(activeShell, files, input);
                if (!decode) {
                    const encoded = Buffer.from(text, 'utf8').toString('base64');
                    return ok(encoded ? `${encoded}\n` : '');
                }
                try {
                    const decoded = Buffer.from(text.replace(/\s+/g, ''), 'base64').toString('utf8');
                    return ok(decoded);
                } catch (error) {
                    return fail(1, `base64: ${error.message}`);
                }
            }
            case 'md5sum':
            case 'sha1sum':
            case 'sha256sum': {
                const algorithm = name === 'md5sum' ? 'md5' : name === 'sha1sum' ? 'sha1' : 'sha256';
                const files = args.filter((arg) => arg !== '--' && !arg.startsWith('-'));
                const output = [];
                const inputs = files.length ? files : ['-'];
                for (const file of inputs) {
                    const content = file === '-'
                        ? Buffer.from(String(input || ''), 'utf8')
                        : fs.readFileSync(resolveEnvPath(activeShell, file, { mustExist: true }));
                    const digest = crypto.createHash(algorithm).update(content).digest('hex');
                    output.push(`${digest}  ${file}`);
                }
                return ok(formatPathList(output));
            }
            case 'date': {
                let utc = false;
                let inputDate = '';
                let iso = false;
                let format = '';
                for (let index = 0; index < args.length; index += 1) {
                    const arg = args[index];
                    if (arg === '-u' || arg === '--utc') utc = true;
                    else if (arg === '-d' && args[index + 1] !== undefined) inputDate = args[++index];
                    else if (arg === '-I' || arg.startsWith('-I')) iso = true;
                    else if (arg.startsWith('+')) format = arg.slice(1);
                }
                const date = inputDate ? new Date(inputDate) : new Date();
                if (Number.isNaN(date.getTime())) return fail(1, `date: 无效日期：${inputDate}`);
                const pad = (value, length = 2) => String(value).padStart(length, '0');
                const year = utc ? date.getUTCFullYear() : date.getFullYear();
                const month = (utc ? date.getUTCMonth() : date.getMonth()) + 1;
                const day = utc ? date.getUTCDate() : date.getDate();
                const hour = utc ? date.getUTCHours() : date.getHours();
                const minute = utc ? date.getUTCMinutes() : date.getMinutes();
                const second = utc ? date.getUTCSeconds() : date.getSeconds();
                if (iso) {
                    return ok(`${year}-${pad(month)}-${pad(day)}T${pad(hour)}:${pad(minute)}:${pad(second)}${utc ? 'Z' : ''}\n`);
                }
                if (!format) {
                    const weekdays = ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'];
                    const months = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];
                    const weekday = weekdays[utc ? date.getUTCDay() : date.getDay()];
                    const monthName = months[month - 1];
                    return ok(`${weekday} ${monthName} ${pad(day)} ${pad(hour)}:${pad(minute)}:${pad(second)} ${utc ? 'UTC' : ''} ${year}\n`);
                }
                const rendered = format
                    .replace(/%Y/g, String(year))
                    .replace(/%y/g, pad(year % 100))
                    .replace(/%m/g, pad(month))
                    .replace(/%d/g, pad(day))
                    .replace(/%H/g, pad(hour))
                    .replace(/%M/g, pad(minute))
                    .replace(/%S/g, pad(second))
                    .replace(/%F/g, `${year}-${pad(month)}-${pad(day)}`)
                    .replace(/%T/g, `${pad(hour)}:${pad(minute)}:${pad(second)}`)
                    .replace(/%s/g, String(Math.floor(date.getTime() / 1000)))
                    .replace(/%z/g, utc ? '+0000' : '+0800')
                    .replace(/%Z/g, utc ? 'UTC' : 'CST')
                    .replace(/%%/g, '%');
                return ok(`${rendered}\n`);
            }
            case 'sleep': {
                let milliseconds = 0;
                for (const arg of args) {
                    const match = String(arg).match(/^(\d+(?:\.\d+)?)([smhd]?)$/);
                    if (!match) return fail(1, `sleep: 无效时长：${arg}`);
                    const multipliers = { '': 1000, s: 1000, m: 60000, h: 3600000, d: 86400000 };
                    milliseconds += Number(match[1]) * multipliers[match[2]];
                }
                if (!milliseconds) return fail(1, 'sleep: 需要时长');
                await new Promise((resolve) => setTimeout(resolve, milliseconds));
                return ok();
            }
            case 'seq': {
                let separator = '\n';
                let equalWidth = false;
                const numbers = [];
                for (let index = 0; index < args.length; index += 1) {
                    const arg = args[index];
                    if (arg === '-s' && args[index + 1] !== undefined) separator = args[++index];
                    else if (arg === '-w') equalWidth = true;
                    else if (!arg.startsWith('-') || /^-\d/.test(arg)) numbers.push(arg);
                }
                if (numbers.length < 1) return fail(1, 'seq: 需要数字');
                const first = numbers.length === 1 ? 1 : Number(numbers[0]);
                const increment = numbers.length >= 3 ? Number(numbers[1]) : 1;
                const last = numbers.length === 1 ? Number(numbers[0]) : Number(numbers[numbers.length - 1]);
                if (!Number.isFinite(first) || !Number.isFinite(last) || !Number.isFinite(increment)
                    || increment === 0) {
                    return fail(1, 'seq: 无效数字');
                }
                const values = [];
                const decimals = Math.max(
                    (String(first).split('.')[1] || '').length,
                    (String(increment).split('.')[1] || '').length,
                    (String(last).split('.')[1] || '').length,
                );
                const limit = 200000;
                for (let value = first; increment > 0 ? value <= last + 1e-12 : value >= last - 1e-12;
                    value += increment) {
                    values.push(value.toFixed(decimals));
                    if (values.length >= limit) break;
                }
                if (equalWidth && values.length) {
                    const width = Math.max(...values.map((value) => value.length));
                    values.forEach((value, index) => { values[index] = value.padStart(width, '0'); });
                }
                return ok(values.length ? `${values.join(separator)}${separator}` : '');
            }
            case 'uname': {
                const flags = args.join('');
                const parts = [];
                if (!flags || flags.includes('s')) parts.push('Linux');
                if (flags.includes('n')) parts.push(os.hostname());
                if (flags.includes('r')) parts.push(process.version);
                if (flags.includes('m') || flags.includes('p')) parts.push(process.arch);
                if (flags.includes('a')) {
                    return ok(`Linux ${os.hostname()} ${process.version} ${process.arch}\n`);
                }
                return ok(`${parts.join(' ')}\n`);
            }
            case 'hostname':
                return ok(`${os.hostname()}\n`);
            case 'whoami':
                return ok(`${activeShell.env.USER || 'rhine'}\n`);
            case 'id':
                return ok(`uid=10000(${activeShell.env.USER || 'rhine'}) gid=10000(${activeShell.env.USER || 'rhine'})\n`);
            case 'test':
            case '[': {
                let expression = [...args];
                if (name === '[') {
                    if (expression[expression.length - 1] !== ']') return fail(2, '[: 缺少 ]');
                    expression = expression.slice(0, -1);
                }
                const resolveTestPath = (value) => {
                    try {
                        return resolveEnvPath(activeShell, value);
                    } catch {
                        return '';
                    }
                };
                const evaluate = (tokens) => {
                    if (!tokens.length) return false;
                    if (tokens[0] === '!') return !evaluate(tokens.slice(1));
                    const orIndex = tokens.indexOf('-o');
                    if (orIndex > 0) {
                        return evaluate(tokens.slice(0, orIndex)) || evaluate(tokens.slice(orIndex + 1));
                    }
                    const andIndex = tokens.indexOf('-a');
                    if (andIndex > 0) {
                        return evaluate(tokens.slice(0, andIndex)) && evaluate(tokens.slice(andIndex + 1));
                    }
                    if (tokens.length === 1) return tokens[0].length > 0;
                    if (tokens.length === 2) {
                        const [operator, operand] = tokens;
                        if (operator === '-n') return operand.length > 0;
                        if (operator === '-z') return operand.length === 0;
                        const target = resolveTestPath(operand);
                        if (!target) return false;
                        try {
                            const stat = fs.lstatSync(target);
                            if (operator === '-e') return true;
                            if (operator === '-f') return stat.isFile();
                            if (operator === '-d') return stat.isDirectory();
                            if (operator === '-L' || operator === '-h') return stat.isSymbolicLink();
                            if (operator === '-s') return stat.size > 0;
                            if (operator === '-r' || operator === '-w') return true;
                            if (operator === '-x') return true;
                        } catch {
                            return false;
                        }
                        return false;
                    }
                    if (tokens.length === 3) {
                        const [left, operator, right] = tokens;
                        if (operator === '=' || operator === '==') return left === right;
                        if (operator === '!=') return left !== right;
                        if (operator === '<') return left < right;
                        if (operator === '>') return left > right;
                        const a = Number(left);
                        const b = Number(right);
                        if (operator === '-eq') return a === b;
                        if (operator === '-ne') return a !== b;
                        if (operator === '-lt') return a < b;
                        if (operator === '-le') return a <= b;
                        if (operator === '-gt') return a > b;
                        if (operator === '-ge') return a >= b;
                    }
                    return false;
                };
                return evaluate(expression)
                    ? ok()
                    : { code: 1, stdout: '', stderr: '' };
            }
            case 'curl':
            case 'wget': {
                if (typeof fetchImpl !== 'function') return fail(1, `${name}: 当前运行时不支持 fetch`);
                let silent = false;
                let showError = false;
                let outputPath = name === 'wget' ? null : '-';
                let remoteName = false;
                let method = '';
                let headers = {};
                let body;
                let headOnly = false;
                let includeHeaders = false;
                let failOnHttp = false;
                let timeoutMs = 0;
                let userAgent = '';
                let basicAuth = '';
                const urls = [];
                for (let index = 0; index < args.length; index += 1) {
                    const arg = args[index];
                    if (arg === '-s' || arg === '--silent' || arg === '-q') silent = true;
                    else if (arg === '-S' || arg === '--show-error') showError = true;
                    else if (arg === '-L' || arg === '--location' || arg === '--compressed') continue;
                    else if ((arg === '-o' || arg === '--output') && args[index + 1] !== undefined) {
                        outputPath = args[++index];
                    } else if (arg === '-O') {
                        if (name === 'wget') {
                            outputPath = args[index + 1] !== undefined ? args[++index] : '-';
                        } else {
                            remoteName = true;
                        }
                    } else if (arg === '--remote-name') remoteName = true;
                    else if (arg === '-I' || arg === '--head') headOnly = true;
                    else if (arg === '-i' || arg === '--include') includeHeaders = true;
                    else if (arg === '-f' || arg === '--fail') failOnHttp = true;
                    else if ((arg === '-X' || arg === '--request') && args[index + 1] !== undefined) {
                        method = args[++index];
                    } else if ((arg === '-H' || arg === '--header') && args[index + 1] !== undefined) {
                        const header = args[++index];
                        const separator = header.indexOf(':');
                        if (separator > 0) headers[header.slice(0, separator).trim()] = header.slice(separator + 1).trim();
                    } else if (['-d', '--data', '--data-raw', '--data-binary', '--post-data'].includes(arg)
                        && args[index + 1] !== undefined) {
                        body = args[++index];
                        if (!method) method = 'POST';
                    } else if (arg === '--json' && args[index + 1] !== undefined) {
                        body = args[++index];
                        headers['content-type'] = 'application/json';
                        if (!method) method = 'POST';
                    } else if ((arg === '-A' || arg === '--user-agent') && args[index + 1] !== undefined) {
                        userAgent = args[++index];
                    } else if ((arg === '--max-time' || arg === '--timeout') && args[index + 1] !== undefined) {
                        timeoutMs = Math.round((Number(args[++index]) || 0) * 1000);
                    } else if ((arg === '-u' || arg === '--user') && args[index + 1] !== undefined) {
                        basicAuth = args[++index];
                    } else if (arg === '--url' && args[index + 1] !== undefined) {
                        urls.push(args[++index]);
                    } else if (!arg.startsWith('-')) {
                        urls.push(arg);
                    }
                }
                if (!urls.length) return fail(1, `${name}: 需要 URL`);
                if (userAgent) headers['user-agent'] = userAgent;
                if (basicAuth) headers.authorization = `Basic ${Buffer.from(basicAuth).toString('base64')}`;
                const output = [];
                const errors = [];
                let code = 0;
                for (const url of urls) {
                    let target = outputPath;
                    if (name === 'wget' && target === null) {
                        try {
                            target = path.basename(new URL(url).pathname) || 'index.html';
                        } catch {
                            target = 'index.html';
                        }
                    } else if (remoteName) {
                        try {
                            target = path.basename(new URL(url).pathname) || 'index.html';
                        } catch {
                            target = 'index.html';
                        }
                    }
                    const controller = timeoutMs && typeof AbortController === 'function'
                        ? new AbortController()
                        : null;
                    const timer = controller
                        ? setTimeout(() => controller.abort(), timeoutMs)
                        : null;
                    try {
                        const response = await fetchImpl(url, {
                            method: method || (headOnly ? 'HEAD' : 'GET'),
                            headers,
                            body: method === 'GET' || method === 'HEAD' ? undefined : body,
                            redirect: 'follow',
                            signal: controller ? controller.signal : undefined,
                        });
                        let bytes = Buffer.alloc(0);
                        if (!headOnly) {
                            if (typeof response.arrayBuffer === 'function') {
                                bytes = Buffer.from(await response.arrayBuffer());
                            } else if (typeof response.buffer === 'function') {
                                bytes = await response.buffer();
                            } else {
                                bytes = Buffer.from(await response.text(), 'utf8');
                            }
                        }
                        const text = bytes.toString('utf8');
                        if (includeHeaders || headOnly) {
                            const headerText = [...response.headers.entries()]
                                .map(([key, value]) => `${key}: ${value}`)
                                .join('\n');
                            output.push(`HTTP ${response.status}\n${headerText}\n`);
                        }
                        if (failOnHttp && !response.ok) {
                            code = 22;
                            errors.push(`${name}: HTTP ${response.status}`);
                        } else if (target && target !== '-') {
                            const resolved = resolveEnvPath(activeShell, target);
                            writePathContent(resolved, bytes);
                        } else {
                            output.push(text);
                        }
                    } catch (error) {
                        code = 1;
                        errors.push(`${name}: ${error && error.message ? error.message : error}`);
                    } finally {
                        if (timer) clearTimeout(timer);
                    }
                }
                const stderr = errors.length
                    ? `${errors.join('\n')}\n`
                    : '';
                return { code, stdout: output.join(''), stderr: silent && !showError ? '' : stderr };
            }
            default:
                return fail(127, `command not found: ${name}`);
        }
    }

    async function executeStage(activeShell, job, stage, input, {
        allowStreamStdout,
        emitCapturedStdout,
    }) {
        const argv = [];
        for (const word of stage.argv) {
            const value = expandWord(word, activeShell.env);
            if (hasUnquotedGlob(word) && /[*?\[]/.test(value)) {
                const matches = expandGlob(activeShell, value);
                if (matches.length && !(matches.length === 1 && matches[0] === value)) {
                    argv.push(...matches);
                    continue;
                }
            }
            argv.push(value);
        }
        if (!argv.length) return { code: 0, stdout: '', clear: false };
        let commandIndex = 0;
        let localEnv = null;
        while (commandIndex < argv.length
            && /^[A-Za-z_][A-Za-z0-9_]*=/.test(argv[commandIndex])) {
            const assignment = argv[commandIndex];
            const separator = assignment.indexOf('=');
            localEnv ||= {};
            localEnv[assignment.slice(0, separator)] = assignment.slice(separator + 1);
            commandIndex += 1;
        }
        if (commandIndex === argv.length) {
            if (localEnv) Object.assign(activeShell.env, localEnv);
            activeShell.env['?'] = '0';
            return { code: 0, stdout: '', clear: false };
        }
        const stageShell = localEnv
            ? { ...activeShell, env: { ...activeShell.env, ...localEnv } }
            : activeShell;
        let inputText = input;
        let stdoutRedirect = null;
        let stderrRedirect = null;
        let mergeStderr = false;
        let redirectedInput = false;
        for (const redirect of stage.redirects) {
            if (redirect.op === '2>&1') {
                mergeStderr = true;
                continue;
            }
            const rawTarget = expandWord(redirect.target, activeShell.env);
            const target = resolveEnvPath(activeShell, rawTarget);
            if (redirect.op === '<') {
                inputText = target === '/dev/null' ? '' : fs.readFileSync(target, 'utf8');
                redirectedInput = true;
            } else if (redirect.op === '&>' || redirect.op === '&>>') {
                stdoutRedirect = { path: target, append: redirect.op === '&>>' };
                stderrRedirect = stdoutRedirect;
                mergeStderr = true;
            } else if (redirect.op === '2>' || redirect.op === '2>>') {
                stderrRedirect = { path: target, append: redirect.op === '2>>' };
            } else if (redirect.op === '>' || redirect.op === '>>') {
                stdoutRedirect = { path: target, append: redirect.op === '>>' };
            }
        }
        const stream = !stdoutRedirect && allowStreamStdout;
        const streamStderr = !stderrRedirect && stream;
        const options = {
            streamStdout: stream,
            streamStderr,
            closeStdin: redirectedInput,
        };
        const result = await runCommand(
            stageShell,
            argv.slice(commandIndex),
            inputText,
            job,
            options,
        );
        activeShell.env['?'] = String(result.code);
        let captured = result.stdout || '';
        let stderr = result.stderr || '';
        if (mergeStderr && stderr) {
            captured += stderr;
            stderr = '';
        }
        if (stream) {
            if (captured) job.append(captured);
            captured = '';
        }
        if (stdoutRedirect) {
            writePathContent(stdoutRedirect.path, captured, stdoutRedirect.append);
            captured = '';
        } else if (!stream && emitCapturedStdout && captured) {
            job.append(captured);
            captured = '';
        }
        if (stderrRedirect && !(mergeStderr && stdoutRedirect)) {
            writePathContent(stderrRedirect.path, stderr, stderrRedirect.append);
        } else if (stderr) {
            job.append(stderr);
        }
        return {
            code: result.code,
            stdout: captured,
            clear: result.clear === true,
        };
    }

    async function executePipeline(activeShell, job, stages) {
        if (!stages.length) return 0;
        let input = '';
        let code = 0;
        for (let index = 0; index < stages.length; index += 1) {
            if (job.cancelled) return 130;
            const isLast = index === stages.length - 1;
            const stageShell = stages.length > 1
                ? { ...activeShell, env: { ...activeShell.env } }
                : activeShell;
            const result = await executeStage(
                stageShell,
                job,
                stages[index],
                input,
                {
                    allowStreamStdout: isLast,
                    emitCapturedStdout: isLast,
                },
            );
            if (result.clear) job.pendingClear = true;
            input = result.stdout || '';
            code = result.code;
            activeShell.env['?'] = String(code);
        }
        return code;
    }

    async function executeScript(script, job, activeShell = shell) {
        const tokens = tokenizeShell(script);
        if (!tokens.length) return 0;
        const chains = parseShell(tokens);
        let code = 0;
        for (let index = 0; index < chains.length; index += 1) {
            if (job.cancelled) return 130;
            if (index > 0) {
                const previousConnector = chains[index - 1].next;
                if (previousConnector === '&&' && code !== 0) continue;
                if (previousConnector === '||' && code === 0) continue;
            }
            code = await executePipeline(activeShell, job, chains[index].pipeline);
        }
        activeShell.env['?'] = String(code);
        return code;
    }

    function pruneJobs() {
        if (jobs.size <= 12) return;
        for (const [id, job] of jobs) {
            if (jobs.size <= 12) break;
            if (job.done) jobs.delete(id);
        }
    }

    function startTerminal(command) {
        const text = String(command || '').trim();
        if (!text) throw new Error('命令不能为空');
        const job = createJob();
        jobs.set(job.id, job);
        pruneJobs();
        Promise.resolve()
            .then(async () => {
                let code = 0;
                try {
                    code = await executeScript(text, job);
                } catch (error) {
                    job.append(`错误：${error && error.message ? error.message : error}\n`);
                    code = 1;
                } finally {
                    if (job.activeChild) {
                        job.activeChild.kill();
                        job.activeChild = null;
                    }
                    job.exitCode = job.cancelled ? 130 : code;
                    job.done = true;
                }
            });
        return { jobId: job.id };
    }

    function pollTerminal(jobId, offset = 0) {
        const job = jobs.get(jobId);
        if (!job) throw new Error('终端任务不存在或已结束');
        const start = Math.max(0, Number.isFinite(offset) ? offset : 0);
        const clear = job.pendingClear;
        job.pendingClear = false;
        return {
            output: job.output.slice(start),
            offset: job.output.length,
            done: job.done,
            exitCode: job.exitCode,
            cwd: shell.cwd,
            clear,
        };
    }

    function writeTerminal(jobId, data) {
        const job = jobs.get(jobId);
        if (!job) throw new Error('终端任务不存在或已结束');
        if (!job.activeChild || typeof job.activeChild.write !== 'function') {
            return { ok: false };
        }
        job.activeChild.write(String(data || ''));
        return { ok: true };
    }

    function cancelTerminal(jobId) {
        const job = jobs.get(jobId);
        if (!job) return { ok: false };
        job.cancelled = true;
        if (job.activeChild) {
            job.activeChild.kill();
        }
        return { ok: true };
    }

    async function dispatch(operation, args = []) {
        switch (operation) {
            case 'terminalStart':
                return startTerminal(String(args[0] ?? ''));
            case 'terminalPoll':
                return pollTerminal(String(args[0] ?? ''), Number(args[1]) || 0);
            case 'terminalWrite':
                return writeTerminal(String(args[0] ?? ''), String(args[1] ?? ''));
            case 'terminalCancel':
                return cancelTerminal(String(args[0] ?? ''));
            case 'backendInvoke':
                return backendInvoke(
                    String(args[0] ?? ''),
                    Array.isArray(args[1]) ? args[1] : [],
                );
            default:
                throw new Error(`终端环境未实现操作：${operation}`);
        }
    }

    return {
        dispatch,
        startTerminal,
        pollTerminal,
        writeTerminal,
        cancelTerminal,
        ensureNpmRuntime,
    };
}

module.exports = {
    NPM_RUNTIME_VERSION,
    NPM_RUNTIME_INTEGRITY,
    createDefaultRunner,
    createCliModule,
    createWorkerRunner,
    resolveHome,
    tokenizeShell,
    parseShell,
    extractTarGz,
};
