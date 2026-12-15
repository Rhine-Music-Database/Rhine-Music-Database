// ncm 兼容层离线测试：不触网、不用真实凭证，二维码短链使用占位样例。
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { EventEmitter } = require('node:events');
const test = require('node:test');

const {
    createNcmModule,
    createWorkerRunner,
    parseLoginOutput,
    resolveHome,
} = require('../MusicBridge/ncm/module.cjs');

const LOGIN_OUTPUT = '请使用网易云音乐 App 扫码登录：\n'
    + '\n'
    + '或点击链接打开： https://163cn.tv/example\n'
    + '等待扫码中 ...（最长等待 5 分钟）\n';
const LOGIN_SUCCESS_OUTPUT = '{\n'
    + '  "success": true,\n'
    + '  "status": "success",\n'
    + '  "message": "登录成功，欢迎 示例用户！ ",\n'
    + '  "nickname": "示例用户"\n'
    + '}';

function fakeRunner(home, loginDelayMs = 5) {
    const commands = [];
    let child = null;
    return {
        home,
        commands,
        get child() {
            return child;
        },
        run: async (args) => {
            commands.push(args);
            if (args[0] === '--version') {
                return { code: 0, stdout: '0.1.7\n', stderr: '' };
            }
            return { code: 0, stdout: '{"success":true}\n', stderr: '' };
        },
        start: (args) => {
            commands.push(args);
            const created = new EventEmitter();
            created.stdout = new EventEmitter();
            created.stderr = new EventEmitter();
            let killed = false;
            created.kill = () => {
                killed = true;
                created.emit('close', 0);
            };
            created.killed = () => killed;
            child = created;
            setTimeout(() => created.stdout.emit('data', LOGIN_OUTPUT), loginDelayMs);
            return created;
        },
    };
}

function fakeNet() {
    const sent = [];
    const servers = [];
    const createServer = (handler) => {
        const server = new EventEmitter();
        server.handler = handler;
        server.listen = (socketPath) => {
            server.socketPath = socketPath;
            server.emit('listening');
        };
        server.close = (callback) => {
            if (callback) {
                callback();
            }
        };
        servers.push(server);
        return server;
    };
    return { createServer, sent, servers };
}

function fakeDaemonSocket(net) {
    const socket = new EventEmitter();
    socket.write = (data) => {
        net.sent.push(String(data));
        return true;
    };
    socket.end = () => socket.emit('close');
    socket.destroy = () => socket.emit('close');
    return socket;
}

test('parses ncm-cli login output', () => {
    const parsed = parseLoginOutput(LOGIN_OUTPUT + LOGIN_SUCCESS_OUTPUT);
    assert.equal(parsed.qrText, 'https://163cn.tv/example');
    assert.equal(parsed.confirmed, true);
    assert.equal(parsed.nickname, '示例用户');
});

test('resolves an app-private home on Android', () => {
    assert.equal(
        resolveHome('', { RHINE_NCM_CLI_HOME: '/private/ncm' }, 'android'),
        '/private/ncm',
    );
    assert.equal(
        resolveHome('', { TMPDIR: '/data/user/0/app/cache/rhine-node' }, 'android'),
        '/data/user/0/app/files/plugin-data/ncm',
    );
});

test('worker wrapper receives config over parentPort and pins home/tmpdir', async () => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'ncm-worker-'));
    const home = path.join(root, 'home');
    const tmpdir = path.join(root, 'tmp');
    const fakeCli = path.join(root, 'cli.cjs');
    fs.writeFileSync(
        fakeCli,
        "const os=require('node:os');"
            + "process.stdout.write(JSON.stringify({home:os.homedir(),tmp:os.tmpdir(),"
            + "envHome:process.env.HOME,xdg:process.env.XDG_CONFIG_HOME,argv:process.argv.slice(2)}));"
            + "process.exit(0);",
    );
    try {
        const runner = createWorkerRunner({ home, cliPath: fakeCli, tmpdir });
        const reply = await runner.run(['--version']);
        assert.equal(reply.code, 0);
        const result = JSON.parse(reply.stdout);
        assert.equal(result.home, home);
        assert.equal(result.tmp, tmpdir);
        assert.equal(result.envHome, home);
        assert.equal(result.xdg, path.join(home, '.config'));
        assert.deepEqual(result.argv, ['--version']);
        assert.equal(fs.existsSync(path.join(home, '.config', 'ncm-cli')), true);
    } finally {
        fs.rmSync(root, { recursive: true, force: true });
    }
});

test('android CLI worker presents a linux platform to ncm-cli', async () => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'ncm-platform-'));
    const home = path.join(root, 'home');
    const tmpdir = path.join(root, 'tmp');
    const fakeCli = path.join(root, 'cli.cjs');
    const wrapper = path.join(root, 'worker-wrapper.cjs');
    const workerScript = path.resolve(__dirname, '../MusicBridge/ncm/cli-worker.cjs');
    fs.writeFileSync(
        fakeCli,
        "const os=require('node:os');"
            + "process.stdout.write(JSON.stringify({platform:process.platform,"
            + "osPlatform:os.platform(),argv:process.argv.slice(2)}));"
            + "process.exit(0);",
    );
    fs.writeFileSync(
        wrapper,
        "Object.defineProperty(process,'platform',{value:'android',configurable:true});"
            + `require(${JSON.stringify(workerScript)});`,
    );
    const { Worker } = require('node:worker_threads');
    try {
        const result = await new Promise((resolve, reject) => {
            const worker = new Worker(wrapper, { stdout: true, stderr: true });
            let stdout = '';
            let stderr = '';
            worker.on('message', (message) => {
                if (message && message.type === 'ncm-cli-output') {
                    if (message.stream === 'stderr') {
                        stderr += String(message.data || '');
                    } else {
                        stdout += String(message.data || '');
                    }
                }
            });
            worker.on('error', reject);
            worker.on('exit', (code) => resolve({ code, stdout, stderr }));
            worker.postMessage({
                args: ['--version'],
                home,
                cliPath: fakeCli,
                tmpdir,
            });
        });
        assert.equal(result.code, 0);
        const parsed = JSON.parse(result.stdout);
        assert.equal(parsed.platform, 'linux');
        assert.equal(parsed.osPlatform, 'linux');
        assert.deepEqual(parsed.argv, ['--version']);
    } finally {
        fs.rmSync(root, { recursive: true, force: true });
    }
});

test('status reports config/runtime state without leaking values', async () => {
    const home = fs.mkdtempSync(path.join(os.tmpdir(), 'ncm-status-'));
    const configHome = path.join(home, '.config', 'ncm-cli');
    fs.mkdirSync(configHome, { recursive: true });
    const runner = fakeRunner(home);
    const module = createNcmModule({ runner });
    const before = await module.status();
    assert.equal(before.version, '0.1.7');
    assert.equal(before.runtimeReady, true);
    assert.equal(before.configured, false);
    assert.equal(before.loggedIn, false);

    fs.writeFileSync(path.join(configHome, 'credentials.enc.json'), '{}');
    fs.writeFileSync(path.join(configHome, 'tokens.enc.json'), '{}');
    const after = await module.status();
    assert.equal(after.configured, true);
    assert.equal(after.loggedIn, true);
    assert.equal(JSON.stringify(after).includes('privateKey'), false);
    fs.rmSync(home, { recursive: true, force: true });
});

test('configure writes credentials through ncm-cli config only', async () => {
    const runner = fakeRunner(os.tmpdir());
    const module = createNcmModule({ runner });
    await module.configure('example-id', 'example-key');
    assert.deepEqual(runner.commands, [
        ['config', 'set', 'appId', 'example-id'],
        ['config', 'set', 'privateKey', 'example-key'],
    ]);
});

test('configure reports non-zero exit codes without leaking stderr', async () => {
    const runner = fakeRunner(os.tmpdir());
    runner.run = async (args) => (args[0] === '--version'
        ? { code: 0, stdout: '0.1.7\n', stderr: '' }
        : { code: 1, stdout: '', stderr: 'privateKey=example-key' });
    const module = createNcmModule({ runner });
    await assert.rejects(
        () => module.configure('example-id', 'example-key'),
        (error) => {
            assert.match(error.message, /ncm-cli 配置 appId 失败（退出码 1）/);
            assert.equal(error.message.includes('example-key'), false);
            return true;
        },
    );
});

test('login begin waits for a delayed qr response', async () => {
    const runner = fakeRunner(os.tmpdir(), 650);
    const module = createNcmModule({ runner });
    const ticket = await module.loginBegin();
    assert.match(ticket.qrText, /^https:\/\/163cn\.tv\//);
});

test('login begin/poll/cancel manage the ncm-cli login session', async () => {
    const runner = fakeRunner(os.tmpdir());
    const module = createNcmModule({ runner });
    const ticket = await module.loginBegin();
    assert.match(ticket.qrText, /^https:\/\/163cn\.tv\//);

    assert.equal(module.loginPoll(ticket.token).status, 'waiting');

    runner.child.stdout.emit('data', LOGIN_SUCCESS_OUTPUT);
    const poll = module.loginPoll(ticket.token);
    assert.equal(poll.status, 'confirmed');
    assert.equal(poll.nickname, '示例用户');

    const second = await module.loginBegin();
    await module.loginCancel(second.token);
    assert.throws(() => module.loginPoll(second.token), /登录会话不存在/);
});

test('expired login session stays expired instead of disappearing', async () => {
    const runner = fakeRunner(os.tmpdir());
    const module = createNcmModule({ runner });
    const ticket = await module.loginBegin();
    runner.child.emit('close', 0);

    const first = module.loginPoll(ticket.token);
    assert.equal(first.status, 'expired');
    assert.match(first.message, /重新生成二维码/);
    const second = module.loginPoll(ticket.token);
    assert.equal(second.status, 'expired');
    assert.match(second.message, /重新生成二维码/);
});

test('console executes ncm-cli subcommands while reusing current daemon', async () => {
    const net = fakeNet();
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'ncm-console-'));
    const home = path.join(root, 'data');
    const runner = fakeRunner(home);
    const commands = [];
    runner.run = async (args) => {
        commands.push(args);
        if (args.length === 1 && args[0] === 'config') {
            return { code: 1, stdout: 'Usage: ncm-cli config\n', stderr: '' };
        }
        if (args[0] === 'config' && args[1] === 'list') {
            return { code: 0, stdout: 'appId: 123456\nprivateKey: example-***\n', stderr: '' };
        }
        return { code: 0, stdout: `ok:${args.join(' ')}\n`, stderr: '' };
    };
    const module = createNcmModule({ runner, netImpl: net });
    try {
        const config = await module.console('config');
        assert.equal(config.text, 'Usage: ncm-cli config');
        assert.deepEqual(commands.at(-1), ['config']);
        assert.equal(net.servers.length, 1);
        assert.equal(net.servers[0].socketPath, path.join(home, '.config', 'ncm-cli', 'player-daemon.sock'));

        const list = await module.console('config list');
        assert.equal(list.text, 'appId: 123456\nprivateKey: example-***');
        assert.deepEqual(commands.at(-1), ['config', 'list']);

        const quoted = await module.console('config set appId "abc def"');
        assert.equal(quoted.text, 'ok:config set appId abc def');
        assert.deepEqual(commands.at(-1), ['config', 'set', 'appId', 'abc def']);
        assert.equal(net.servers.length, 1);

        await assert.rejects(() => module.console(''), /命令不能为空/);
        await assert.rejects(() => module.console('config "unterminated'), /命令引号未闭合/);
        await assert.rejects(() => module.console('tui'), /交互式命令请在账号页操作/);
    } finally {
        fs.rmSync(root, { recursive: true, force: true });
    }
});

test('playbackState mirrors the host player into daemon state', async () => {
    const net = fakeNet();
    const runner = fakeRunner(os.tmpdir());
    const module = createNcmModule({ runner, netImpl: net });
    const reply = await module.dispatch('playbackState', [{
        isPlaying: true,
        isPaused: false,
        timePosMs: 1500,
        durationMs: 229000,
        title: '示例曲目',
        encryptedId: 'EXAMPLE0F2FE521567E08683ECCCF0143',
    }]);
    assert.deepEqual(reply, { ok: true });

    await module.ensureDaemon();
    const socket = fakeDaemonSocket(net);
    net.servers[0].handler(socket);
    socket.emit('data', '{"command":"getState"}\n');
    const response = JSON.parse(net.sent[0]);
    assert.equal(response.ok, true);
    assert.equal(response.state.isPlaying, true);
    assert.equal(response.state.timePos, 1.5);
});
