// 通用 Agent 终端环境离线测试：不触网、不使用真实凭证。
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const test = require('node:test');
const zlib = require('node:zlib');

const {
    createCliModule,
    createWorkerRunner,
    extractTarGz,
    resolveHome,
} = require('../MusicBridge/cli/module.cjs');

function tarHeader({ name, size, mode = 0o644, type = '0' }) {
    const header = Buffer.alloc(512);
    header.write(name, 0, 100, 'utf8');
    header.write(`${mode.toString(8).padStart(7, '0')}\0`, 100, 8, 'ascii');
    header.write('0000000\0', 108, 8, 'ascii');
    header.write('0000000\0', 116, 8, 'ascii');
    header.write(`${size.toString(8).padStart(11, '0')}\0`, 124, 12, 'ascii');
    header.write('00000000000\0', 136, 12, 'ascii');
    header.fill(0x20, 148, 156);
    header.write(type, 156, 1, 'ascii');
    header.write('ustar\0', 257, 6, 'ascii');
    header.write('00', 263, 2, 'ascii');
    let checksum = 0;
    for (const byte of header) {
        checksum += byte;
    }
    header.write(`${checksum.toString(8).padStart(6, '0')}\0 `, 148, 8, 'ascii');
    return header;
}

function makeTarGz(entries) {
    const blocks = [];
    for (const entry of entries) {
        const data = Buffer.from(entry.content || '');
        blocks.push(tarHeader({
            name: entry.name,
            size: data.length,
            mode: entry.mode,
            type: entry.type || '0',
        }));
        if (data.length) {
            blocks.push(data);
            const padding = (512 - (data.length % 512)) % 512;
            if (padding) {
                blocks.push(Buffer.alloc(padding));
            }
        }
    }
    blocks.push(Buffer.alloc(1024));
    return zlib.gzipSync(Buffer.concat(blocks));
}

async function runCommand(module, command, timeoutMs = 5000) {
    const { jobId } = module.startTerminal(command);
    let offset = 0;
    let output = '';
    const deadline = Date.now() + timeoutMs;
    while (Date.now() < deadline) {
        const chunk = module.pollTerminal(jobId, offset);
        output += chunk.output;
        offset = chunk.offset;
        if (chunk.done) {
            return {
                output,
                exitCode: chunk.exitCode,
                cwd: chunk.cwd,
                clear: chunk.clear,
            };
        }
        await new Promise((resolve) => setTimeout(resolve, 10));
    }
    module.cancelTerminal(jobId);
    throw new Error(`终端命令超时：${command}`);
}

function createTestEnvironment() {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-agent-env-'));
    const home = path.join(root, 'home');
    const tmpdir = path.join(root, 'tmp');
    fs.mkdirSync(home, { recursive: true });
    fs.mkdirSync(tmpdir, { recursive: true });
    const runner = createWorkerRunner({ home, tmpdir });
    return {
        root,
        home,
        tmpdir,
        runner,
        module: createCliModule({ runner }),
    };
}

test('resolves an app-private home on Android', () => {
    assert.equal(
        resolveHome('', { RHINE_CLI_HOME: '/private/agent' }, 'android'),
        '/private/agent',
    );
    assert.equal(
        resolveHome('', { TMPDIR: '/data/user/0/app/cache/rhine-node' }, 'android'),
        '/data/user/0/app/files/plugin-data/cli',
    );
});

test('extracts npm-style tar.gz with leading package directory stripped', () => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-tar-'));
    try {
        const archive = makeTarGz([
            { name: 'package/', type: '5', mode: 0o755 },
            { name: 'package/package.json', content: '{"name":"demo"}\n' },
            { name: 'package/bin/demo.js', content: '#!/usr/bin/env node\n', mode: 0o755 },
        ]);
        extractTarGz(archive, root, { stripComponents: 1 });
        assert.equal(fs.readFileSync(path.join(root, 'package.json'), 'utf8'), '{"name":"demo"}\n');
        assert.equal(fs.readFileSync(path.join(root, 'bin/demo.js'), 'utf8'), '#!/usr/bin/env node\n');
    } finally {
        fs.rmSync(root, { recursive: true, force: true });
    }
});

test('shell builtins persist cwd/env and support redirection and pipes', async () => {
    const env = createTestEnvironment();
    try {
        const pwd = await runCommand(env.module, 'pwd');
        assert.equal(pwd.output.trim(), path.resolve(env.home));

        const chained = await runCommand(
            env.module,
            'mkdir -p work/sub && cd work && echo hello > note.txt && cat note.txt',
        );
        assert.equal(chained.exitCode, 0);
        assert.equal(chained.output, 'hello\n');

        const moved = await runCommand(env.module, 'pwd');
        assert.equal(moved.output.trim(), path.join(path.resolve(env.home), 'work'));

        const piped = await runCommand(env.module, "echo 'one two' | grep two");
        assert.equal(piped.exitCode, 0);
        assert.equal(piped.output, 'one two\n');

        await runCommand(env.module, 'export FOO=bar');
        const expanded = await runCommand(env.module, 'echo $FOO');
        assert.equal(expanded.output, 'bar\n');

        const fallback = await runCommand(env.module, 'false || echo recovered');
        assert.equal(fallback.output, 'recovered\n');
        assert.equal(fallback.exitCode, 0);

        const denied = await runCommand(env.module, 'cat /etc/passwd');
        assert.equal(denied.exitCode, 1);
        assert.match(denied.output, /路径超出终端环境根目录/);
    } finally {
        fs.rmSync(env.root, { recursive: true, force: true });
    }
});

test('global npm-style JS bin runs through the environment worker', async () => {
    const env = createTestEnvironment();
    try {
        const binDir = path.join(env.home, '.npm-global', 'bin');
        fs.mkdirSync(binDir, { recursive: true });
        fs.writeFileSync(
            path.join(binDir, 'hello'),
            '#!/usr/bin/env node\n'
                + "process.stdout.write(JSON.stringify({args:process.argv.slice(2),"
                + 'platform:process.platform,home:process.env.HOME})+\'\\n\');\n',
        );
        const result = await runCommand(env.module, 'hello one two');
        assert.equal(result.exitCode, 0);
        const parsed = JSON.parse(result.output);
        assert.deepEqual(parsed.args, ['one', 'two']);
        assert.equal(parsed.platform, 'linux');
        assert.equal(parsed.home, path.resolve(env.home));
    } finally {
        fs.rmSync(env.root, { recursive: true, force: true });
    }
});

test('discovers global package bins even when the npm bin shim is missing', async () => {
    const env = createTestEnvironment();
    try {
        const packageDir = path.join(
            env.home,
            '.npm-global',
            'lib',
            'node_modules',
            '@example',
            'demo-cli',
        );
        fs.mkdirSync(path.join(packageDir, 'bin'), { recursive: true });
        fs.writeFileSync(
            path.join(packageDir, 'package.json'),
            JSON.stringify({
                name: '@example/demo-cli',
                version: '1.0.0',
                bin: { 'demo-cli': 'bin/run.js' },
            }),
        );
        fs.writeFileSync(
            path.join(packageDir, 'bin', 'run.js'),
            '#!/usr/bin/env node\n'
                + "process.stdout.write(JSON.stringify({args:process.argv.slice(2),"
                + 'platform:process.platform,home:process.env.HOME})+\'\\n\');\n',
        );

        const which = await runCommand(env.module, 'which demo-cli');
        assert.equal(which.exitCode, 0);
        assert.match(which.output, /demo-cli/);

        const result = await runCommand(env.module, 'demo-cli alpha beta');
        assert.equal(result.exitCode, 0);
        const parsed = JSON.parse(result.output);
        assert.deepEqual(parsed.args, ['alpha', 'beta']);
        assert.equal(parsed.platform, 'linux');
        assert.equal(parsed.home, path.resolve(env.home));
    } finally {
        fs.rmSync(env.root, { recursive: true, force: true });
    }
});

test('npm global install exposes installed commands without a bin shim', async () => {
    const env = createTestEnvironment();
    try {
        const npmDir = path.join(env.home, '.rhine', 'npm-10.9.4');
        fs.mkdirSync(path.join(npmDir, 'bin'), { recursive: true });
        fs.writeFileSync(
            path.join(npmDir, 'bin', 'npm-cli.js'),
            [
                "const fs = require('node:fs');",
                "const path = require('node:path');",
                "const packageDir = path.join(process.env.npm_config_prefix, 'lib', 'node_modules', '@example', 'demo-cli');",
                "fs.mkdirSync(path.join(packageDir, 'bin'), { recursive: true });",
                "fs.writeFileSync(path.join(packageDir, 'package.json'), JSON.stringify({ name: '@example/demo-cli', version: '1.0.0', bin: { 'demo-cli': 'bin/run.js' } }));",
                "fs.writeFileSync(path.join(packageDir, 'bin', 'run.js'), '#!/usr/bin/env node\\nprocess.stdout.write(\"demo-cli ready\\\\n\");\\n');",
                'process.stdout.write(JSON.stringify({',
                '  argv: process.argv.slice(2),',
                '  prefix: process.env.npm_config_prefix,',
                '  ignoreScripts: process.env.npm_config_ignore_scripts,',
                "}) + '\\n');",
            ].join('\n'),
        );
        const install = await runCommand(env.module, 'npm install -g demo-cli');
        assert.equal(install.exitCode, 0);
        const parsed = JSON.parse(install.output);
        assert.deepEqual(parsed.argv, [
            'install',
            '-g',
            'demo-cli',
            '--ignore-scripts',
            '--prefix',
            path.join(path.resolve(env.home), '.npm-global'),
        ]);
        assert.equal(parsed.prefix, path.join(path.resolve(env.home), '.npm-global'));
        assert.equal(parsed.ignoreScripts, 'true');

        const command = await runCommand(env.module, 'demo-cli');
        assert.equal(command.exitCode, 0);
        assert.equal(command.output, 'demo-cli ready\n');
    } finally {
        fs.rmSync(env.root, { recursive: true, force: true });
    }
});

test('shell supports multiline, assignments, globs and redirections', async () => {
    const env = createTestEnvironment();
    try {
        await runCommand(
            env.module,
            'mkdir -p work && cd work && echo one > a.txt && echo two > b.txt',
        );
        const glob = await runCommand(env.module, 'ls *.txt');
        assert.equal(glob.exitCode, 0);
        assert.equal(glob.output, 'a.txt\nb.txt\n');

        const assigned = await runCommand(
            env.module,
            "COUNT=3 node -e 'console.log(process.env.COUNT)'",
        );
        assert.equal(assigned.output, '3\n');

        const status = await runCommand(env.module, 'false; echo $?');
        assert.equal(status.output, '1\n');

        const multiline = await runCommand(
            env.module,
            'mkdir -p multi\ncd multi\necho ok > x\ntest -f x && cat x',
        );
        assert.equal(multiline.exitCode, 0);
        assert.equal(multiline.output, 'ok\n');

        const withComment = await runCommand(
            env.module,
            '# leading comment\necho after-comment',
        );
        assert.equal(withComment.output, 'after-comment\n');

        const redirected = await runCommand(
            env.module,
            "node -e 'console.error(\"err\");console.log(\"out\")' 2>err.log",
        );
        assert.equal(redirected.exitCode, 0);
        assert.equal(redirected.output, 'out\n');
        const err = await runCommand(env.module, 'cat err.log');
        assert.equal(err.output, 'err\n');

        const merged = await runCommand(
            env.module,
            "node -e 'console.error(\"e\");console.log(\"o\")' 2>&1",
        );
        assert.ok(merged.output.includes('e'));
        assert.ok(merged.output.includes('o'));

        const scripted = await runCommand(
            env.module,
            "printf 'echo scripted\\n' > run.sh && sh run.sh",
        );
        assert.equal(scripted.exitCode, 0);
        assert.equal(scripted.output, 'scripted\n');
    } finally {
        fs.rmSync(env.root, { recursive: true, force: true });
    }
});

test('swco creates readiness locks and removes all locks it owns', async () => {
    const env = createTestEnvironment();
    try {
        const manualLock = path.join(env.home, '1.lock');
        fs.writeFileSync(manualLock, 'manual\n');

        const firstDir = path.join(env.home, 'work', 'first');
        await runCommand(env.module, `mkdir -p ${shellQuoteTest(firstDir)}`);
        const created = await runCommand(
            env.module,
            `cd ${shellQuoteTest(firstDir)} && swco 1`,
        );
        assert.equal(created.exitCode, 0);
        assert.equal(created.output, '');
        assert.equal(fs.readFileSync(path.join(firstDir, '1.lock'), 'utf8'), '');

        const secondDir = path.join(env.home, 'work', 'second');
        await runCommand(env.module, `mkdir -p ${shellQuoteTest(secondDir)}`);
        const createdAgain = await runCommand(
            env.module,
            `cd ${shellQuoteTest(secondDir)} && swco 1`,
        );
        assert.equal(createdAgain.exitCode, 0);
        assert.ok(fs.existsSync(path.join(secondDir, '1.lock')));

        const which = await runCommand(env.module, 'which swco');
        assert.equal(which.exitCode, 0);
        assert.match(which.output, /swco/);

        for (const command of ['swco', 'swco 2', 'swco none extra']) {
            const invalid = await runCommand(env.module, command);
            assert.equal(invalid.exitCode, 1);
            assert.match(invalid.output, /用法：swco 1 \| swco none/);
        }
        assert.ok(fs.existsSync(path.join(firstDir, '1.lock')));
        assert.ok(fs.existsSync(path.join(secondDir, '1.lock')));

        const removed = await runCommand(env.module, 'swco none');
        assert.equal(removed.exitCode, 0);
        assert.equal(removed.output, '');
        assert.equal(fs.existsSync(path.join(firstDir, '1.lock')), false);
        assert.equal(fs.existsSync(path.join(secondDir, '1.lock')), false);
        assert.equal(fs.readFileSync(manualLock, 'utf8'), 'manual\n');

        const empty = await runCommand(env.module, 'swco none');
        assert.equal(empty.exitCode, 0);
    } finally {
        fs.rmSync(env.root, { recursive: true, force: true });
    }
});

function installFakeBackend(env) {
    const packageDir = path.join(
        env.home,
        '.npm-global',
        'lib',
        'node_modules',
        '@music163',
        'ncm-cli',
    );
    fs.mkdirSync(path.join(packageDir, 'dist'), { recursive: true });
    fs.writeFileSync(
        path.join(packageDir, 'package.json'),
        JSON.stringify({
            name: '@music163/ncm-cli',
            version: '0.1.7',
            bin: { 'ncm-cli': 'dist/index.js' },
        }),
    );
    fs.writeFileSync(
        path.join(packageDir, 'dist', 'index.js'),
        [
            '#!/usr/bin/env node',
            'const fs = require("node:fs");',
            'const net = require("node:net");',
            'const os = require("node:os");',
            'const path = require("node:path");',
            'const { spawn } = require("node:child_process");',
            'const args = process.argv.slice(2);',
            'const group = args[0] || "";',
            'const action = args[1] || "";',
            'const option = (name) => { const i = args.indexOf(name); return i >= 0 ? args[i + 1] || "" : ""; };',
            'const configDir = path.join(os.homedir(), ".config", "ncm-cli");',
            'const cacheDir = path.join(configDir, "cache");',
            'const daemonSocket = path.join(configDir, "player-daemon.sock");',
            'const songs = [',
            '  { id: "song-1", originalId: 11, name: "First", duration: 123000, artists: [{ id: "artist-1", name: "A" }], album: { id: "album-1", name: "Album" }, coverImgUrl: "https://cover.test/1.jpg", liked: true },',
            '  { id: "song-2", originalId: 12, name: "Second", duration: 456000, artists: [{ id: "artist-2", name: "B" }], album: { id: "album-1", name: "Album" }, coverImgUrl: "https://cover.test/2.jpg", liked: true },',
            '];',
            'const hasManifest = () => {',
            '  try {',
            '    const parsed = JSON.parse(fs.readFileSync(path.join(cacheDir, "manifest.json"), "utf8"));',
            '    const manifests = parsed && parsed.manifests ? parsed.manifests : {};',
            '    return Object.values(manifests).some((item) => item && Array.isArray(item.methods) && item.methods.length > 0);',
            '  } catch { return false; }',
            '};',
            'const writeManifest = () => {',
            '  fs.mkdirSync(cacheDir, { recursive: true });',
            '  fs.writeFileSync(path.join(cacheDir, "manifest.json"), JSON.stringify({',
            '    cachedAt: Date.now(),',
            '    manifests: {',
            '      user: { version: "1.0.0", methods: [{ name: "info" }, { name: "favorite" }] },',
            '      playlist: { version: "1.0.9", methods: [{ name: "tracks" }, { name: "created" }, { name: "collected" }, { name: "create" }, { name: "updateName" }, { name: "add" }, { name: "remove" }] },',
            '      album: { version: "1.0.0", methods: [{ name: "collected" }, { name: "tracks" }] },',
            '      search: { version: "1.0.5", methods: [{ name: "all" }, { name: "song" }] },',
            '      artist: { version: "1.0.0", methods: [{ name: "songs" }] },',
            '      song: { version: "1.0.4", methods: [{ name: "lyric" }, { name: "like" }, { name: "dislike" }] },',
            '    },',
            '  }));',
            '};',
            'if (process.env.NCM_DAEMON === "1") {',
            '  fs.mkdirSync(configDir, { recursive: true });',
            '  try { fs.rmSync(daemonSocket, { force: true }); } catch {}',
            '  const server = net.createServer((socket) => {',
            '    let buffer = "";',
            '    socket.on("data", (chunk) => {',
            '      buffer += chunk.toString("utf8");',
            '      while (buffer.includes("\\n")) {',
            '        const index = buffer.indexOf("\\n");',
            '        const line = buffer.slice(0, index).trim();',
            '        buffer = buffer.slice(index + 1);',
            '        if (!line) continue;',
            '        let request = {};',
            '        try { request = JSON.parse(line); } catch {}',
            '        socket.write(JSON.stringify({ ok: true }) + "\\n");',
            '        if (request.action !== "play") continue;',
            '        const ipcPath = path.join(configDir, "mpv.sock");',
            '        try { fs.rmSync(ipcPath, { force: true }); } catch {}',
            '        const mpv = spawn("mpv", ["--no-video", "--input-ipc-server=" + ipcPath, "--idle"], { stdio: "ignore" });',
            '        let attempts = 0;',
            '        const connect = () => {',
            '          const client = net.createConnection({ path: ipcPath });',
            '          client.once("error", () => {',
            '            client.destroy();',
            '            if (++attempts < 40) setTimeout(connect, 25);',
            '          });',
            '          client.once("connect", () => {',
            '            client.write(JSON.stringify({ command: ["observe_property", 1, "time-pos"] }) + "\\n");',
            '            const mediaUrl = fs.existsSync(path.join(os.homedir(), ".invalid-playback-url"))',
            '              ? "file:///restricted/audio.mp3"',
            '              : "https://audio.test/" + request.songId + ".mp3";',
            '            client.write(JSON.stringify({ command: ["loadfile", mediaUrl, "replace"] }) + "\\n");',
            '            client.end();',
            '            setTimeout(() => { try { mpv.kill(); } catch {} }, 100);',
            '          });',
            '        };',
            '        connect();',
            '      }',
            '    });',
            '  });',
            '  server.listen(daemonSocket);',
            '  setTimeout(() => {}, 1 << 30);',
            '} else if (group === "commands") {',
            '  writeManifest();',
            '  process.stdout.write(JSON.stringify({ code: 200, message: null, data: { commands: [] } }));',
            '  process.exit(0);',
            '} else if (group === "login" && action === "--check") {',
            '  const loggedOut = fs.existsSync(path.join(os.homedir(), ".logged-out"));',
            '  process.stdout.write(JSON.stringify(loggedOut ? { success: false, message: "未登录，请执行 ncm-cli login 完成登录" } : { success: true, message: "登录状态有效" }));',
            '  process.exit(0);',
            '} else if (group === "play" && action === "--song") {',
            '  const encryptedId = option("--encrypted-id");',
            '  if (process.env.NETEASE_BG_WORKER !== "1") {',
            '    const args = [process.argv[1], "play", "--song", "--encrypted-id", encryptedId, "--original-id", option("--original-id"), "--player", "mpv"];',
            '    const child = spawn(process.execPath, args, { detached: true, env: { ...process.env, NETEASE_BG_WORKER: "1" }, stdio: "ignore" });',
            '    child.unref();',
            '    process.stdout.write(JSON.stringify({ success: true, message: "歌曲已发送到播放服务" }));',
            '    process.exit(0);',
            '  }',
            '  if (fs.existsSync(path.join(os.homedir(), ".playback-upstream-error"))) {',
            '    process.stderr.write("ERROR: 当前歌曲暂无可用音源\\n");',
            '    process.exit(1);',
            '  }',
            '  const client = net.createConnection({ path: daemonSocket });',
            '  client.once("connect", () => {',
            '    client.write(JSON.stringify({ action: "play", songId: encryptedId }) + "\\n");',
            '    process.stdout.write(JSON.stringify({ success: true, message: "歌曲已发送到播放服务" }));',
            '    client.end();',
            '    setTimeout(() => process.exit(0), 50);',
            '  });',
            '  client.once("error", (error) => { process.stderr.write(String(error && error.message || error)); process.exit(1); });',
            '  setTimeout(() => process.exit(1), 3000);',
            '} else {',
            '  if (!hasManifest()) { process.stderr.write("error: unknown command \'" + group + "\'\\n"); process.exit(1); }',
            '  let data;',
            '  if (group === "user" && action === "info") data = { id: "user-1", nickname: "Tester", vipDetail: [] };',
            '  else if (group === "user" && action === "favorite") data = { id: "fav-1", trackCount: 2 };',
            '  else if (group === "playlist" && action === "tracks") data = Number(option("--offset") || 0) === 0 ? songs : [];',
            '  else if (group === "playlist" && action === "created") data = { recordCount: 1, records: [{ id: "pl-own", name: "Owned", coverImgUrl: "https://cover.test/own.jpg", trackCount: 3 }] };',
            '  else if (group === "playlist" && action === "collected") data = { recordCount: 1, records: [{ id: "pl-saved", name: "Saved", coverImgUrl: "https://cover.test/saved.jpg", trackCount: 2 }] };',
            '  else if (group === "playlist" && ["create", "updateName", "add", "remove"].includes(action)) data = true;',
            '  else if (group === "album" && action === "collected") data = { recordCount: 1, records: [{ id: "album-1", name: "Album", coverImgUrl: "https://cover.test/album.jpg", artists: [{ id: "artist-1", name: "A" }] }] };',
            '  else if (group === "album" && action === "tracks") data = songs;',
            '  else if (group === "artist" && action === "songs" && option("--startTime") !== "0") data = songs;',
            '  else if (group === "artist" && action === "songs") { process.stderr.write("发布开始时间格式错误\\n"); process.exit(1); }',
            '  else if (group === "search" && action === "all") data = { artists: [{ id: "artist-1", name: "A", coverImgUrl: "https://cover.test/artist.jpg", musicSize: 2 }] };',
            '  else if (group === "search") data = { recordCount: 2, records: songs };',
            '  else if (group === "song" && action === "lyric") data = { songId: "song-1", lyric: "[00:00.00]Hello\\n[00:03.50]World", transLyric: "[00:00.00]你好\\n[00:03.50]世界", noLyric: false };',
            '  else if (group === "song" && (action === "like" || action === "dislike")) data = true;',
            '  else { process.stderr.write("unsupported mock command\\n"); process.exit(1); }',
            '  process.stdout.write(JSON.stringify({ code: 200, message: null, data }));',
            '}',
        ].join('\n'),
    );
}

test('swco enables the CLI compatibility backend for account and library data', async () => {
    const env = createTestEnvironment();
    try {
        installFakeBackend(env);
        const invoke = (action, args = []) => env.module.dispatch(
            'backendInvoke',
            [action, args],
        );

        assert.deepEqual(await invoke('status'), { ready: false });
        assert.equal((await invoke('account')).id, '');
        await assert.rejects(
            () => invoke('search', ['test', 'song', 0]),
            /CLI 后端尚未配置/,
        );

        const ready = await runCommand(env.module, 'swco 1');
        assert.equal(ready.exitCode, 0);
        assert.deepEqual(await invoke('status'), { ready: true });

        const loggedOutFile = path.join(env.home, '.logged-out');
        fs.writeFileSync(loggedOutFile, '');
        await assert.rejects(
            () => invoke('account'),
            /CLI 未登录，请在终端完成登录/,
        );
        fs.rmSync(loggedOutFile, { force: true });

        const account = await invoke('account');
        assert.equal(account.id, 'user-1');
        assert.equal(account.nickname, 'Tester');

        const liked = await invoke('likedIDs', ['user-1']);
        assert.deepEqual(liked.items, ['song-1', 'song-2']);

        const songs = await invoke('songs', [['song-1', 'song-2']]);
        assert.deepEqual(
            songs.items.map((item) => ({
                id: item.id,
                title: item.title,
                artist: item.artist,
                album: item.album,
                albumID: item.albumID,
                duration: item.duration,
            })),
            [
                {
                    id: 'song-1',
                    title: 'First',
                    artist: 'A',
                    album: 'Album',
                    albumID: 'album-1',
                    duration: 123000,
                },
                {
                    id: 'song-2',
                    title: 'Second',
                    artist: 'B',
                    album: 'Album',
                    albumID: 'album-1',
                    duration: 456000,
                },
            ],
        );

        const playlists = await invoke('userPlaylists', ['user-1']);
        assert.deepEqual(
            playlists.items.map((item) => ({
                id: item.id,
                title: item.title,
                creatorID: item.creatorID,
            })),
            [
                { id: 'pl-own', title: 'Owned', creatorID: 'user-1' },
                { id: 'pl-saved', title: 'Saved', creatorID: '' },
            ],
        );

        const albums = await invoke('likedAlbums', [0, 100]);
        assert.equal(albums.items.length, 1);
        assert.equal(albums.items[0].title, 'Album');
        assert.equal(albums.items[0].artist, 'A');

        const searched = await invoke('search', ['First', 'song', 0]);
        assert.equal(searched.items[0].id, 'song-1');
        assert.equal(searched.items[0].artist, 'A');

        const artistSearch = await invoke('search', ['A', 'artist', 0]);
        assert.equal(artistSearch.items[0].kind, 'artist');
        assert.equal(artistSearch.items[0].title, 'A');

        const artistDetail = await invoke('detail', [{ kind: 'artist', id: 'artist-1' }]);
        assert.deepEqual(artistDetail.items.map((item) => item.id), ['song-1', 'song-2']);

        const detail = await invoke('detail', [{ kind: 'playlist', id: 'pl-own' }]);
        assert.deepEqual(detail.items.map((item) => item.id), ['song-1', 'song-2']);

        const lyrics = await invoke('lyrics', [{
            id: 'song-1',
            title: 'First',
            artist: 'A',
        }]);
        assert.equal(lyrics.timing, 'line');
        assert.deepEqual(lyrics.lines.map((line) => line.text), ['Hello', 'World']);
        assert.equal(lyrics.lines[1].translation, '世界');

        const playback = await invoke('playback', ['song-1']);
        assert.equal(playback.url, 'https://audio.test/song-1.mp3');
        assert.equal(
            fs.existsSync(path.join(env.home, '.config', 'ncm-cli', 'player-daemon.sock')),
            false,
        );

        fs.writeFileSync(path.join(env.home, '.invalid-playback-url'), '');
        await assert.rejects(
            () => invoke('playback', ['song-1']),
            /CLI 播放未返回有效地址：播放器收到的地址协议不受支持（file）/,
        );
        fs.rmSync(path.join(env.home, '.invalid-playback-url'), { force: true });

        fs.writeFileSync(path.join(env.home, '.playback-upstream-error'), '');
        await assert.rejects(
            () => invoke('playback', ['song-1']),
            /CLI 播放失败：当前曲目在 CLI 侧没有可用音源/,
        );
        fs.rmSync(path.join(env.home, '.playback-upstream-error'), { force: true });

        fs.rmSync(
            path.join(env.home, '.config', 'ncm-cli', 'cache', 'manifest.json'),
            { force: true },
        );
        assert.deepEqual((await invoke('likedIDs', ['user-1'])).items, [
            'song-1',
            'song-2',
        ]);

        assert.deepEqual(
            await invoke('mutate', ['/like', { id: 'song-1', like: true }]),
            { state: 'subscribed' },
        );
        assert.equal(
            (await invoke('mutate', ['/playlist/create', { name: 'Mine' }])).ok,
            true,
        );
        assert.equal(
            (await invoke('mutate', [
                '/playlist/tracks',
                { pid: 'pl-own', tracks: 'song-1,song-2', op: 'add' },
            ])).ok,
            true,
        );

        const disabled = await runCommand(env.module, 'swco none');
        assert.equal(disabled.exitCode, 0);
        assert.deepEqual(await invoke('status'), { ready: false });
        assert.equal((await invoke('account')).id, '');
        await assert.rejects(
            () => invoke('search', ['test', 'song', 0]),
            /CLI 后端尚未配置/,
        );
    } finally {
        fs.rmSync(env.root, { recursive: true, force: true });
    }
});

function shellQuoteTest(value) {
    return `'${String(value).replace(/'/g, "'\\''")}'`;
}

test('common Unix commands work through the in-process shell', async () => {
    const env = createTestEnvironment();
    try {
        await runCommand(
            env.module,
            "mkdir -p text && printf 'b\\na\\nb\\n' > text/in.txt",
        );
        const sorted = await runCommand(env.module, 'sort text/in.txt | uniq');
        assert.equal(sorted.exitCode, 0);
        assert.equal(sorted.output, 'a\nb\n');

        const grepped = await runCommand(env.module, 'grep -n b text/in.txt');
        assert.equal(grepped.exitCode, 0);
        assert.equal(grepped.output, '1:b\n3:b\n');

        const replaced = await runCommand(env.module, "sed 's/b/B/g' text/in.txt");
        assert.equal(replaced.output, 'B\na\nB\n');

        const cut = await runCommand(
            env.module,
            "printf 'a:b:c\\n' | cut -d : -f 2",
        );
        assert.equal(cut.output, 'b\n');

        const upper = await runCommand(
            env.module,
            "printf 'abc\\n' | tr a-z A-Z",
        );
        assert.equal(upper.output, 'ABC\n');

        const counted = await runCommand(env.module, 'wc -l text/in.txt');
        assert.equal(counted.output.trim(), '3 text/in.txt');

        const found = await runCommand(
            env.module,
            "find text -type f -name '*.txt'",
        );
        assert.equal(found.exitCode, 0);
        assert.equal(found.output, 'text/in.txt\n');

        const encoded = await runCommand(env.module, "printf 'hello' | base64");
        assert.equal(encoded.output, 'aGVsbG8=\n');
        const decoded = await runCommand(env.module, "printf 'aGVsbG8=' | base64 -d");
        assert.equal(decoded.output, 'hello');

        const batched = await runCommand(
            env.module,
            "printf 'a b c\\n' | xargs -n 2 echo",
        );
        assert.equal(batched.exitCode, 0);
        assert.equal(batched.output, 'a b\nc\n');

        const stat = await runCommand(env.module, 'stat -c %s text/in.txt');
        assert.equal(stat.output.trim(), '6');
    } finally {
        fs.rmSync(env.root, { recursive: true, force: true });
    }
});

test('installed local/global CLIs receive all arguments and expose a TTY', async () => {
    const env = createTestEnvironment();
    try {
        const binDir = path.join(env.home, '.npm-global', 'bin');
        fs.mkdirSync(binDir, { recursive: true });
        fs.writeFileSync(
            path.join(binDir, 'needs-value'),
            [
                '#!/usr/bin/env node',
                "const args = process.argv.slice(2);",
                "const index = args.indexOf('--value');",
                "const inline = args.find((arg) => arg.startsWith('--value='));",
                "const value = index >= 0 ? args[index + 1] : (inline ? inline.slice(8) : undefined);",
                'if (!value) {',
                "  process.stderr.write(\"error: missing required argument 'value'\\n\");",
                '  process.exit(1);',
                '}',
                'process.stdout.write(JSON.stringify({',
                '  value,',
                "  flag: args.includes('--flag'),",
                '  tty: process.stdout.isTTY === true,',
                '  columns: process.stdout.columns || 0,',
                "}) + '\\n');",
            ].join('\n'),
        );

        const spaced = await runCommand(
            env.module,
            "needs-value --value 'hello world' --flag",
        );
        assert.equal(spaced.exitCode, 0);
        const parsedSpaced = JSON.parse(spaced.output);
        assert.equal(parsedSpaced.value, 'hello world');
        assert.equal(parsedSpaced.flag, true);
        assert.equal(parsedSpaced.tty, true);
        assert.equal(parsedSpaced.columns, 100);

        const inline = await runCommand(
            env.module,
            'needs-value --value=inline',
        );
        assert.equal(inline.exitCode, 0);
        assert.equal(JSON.parse(inline.output).value, 'inline');

        const project = path.join(env.home, 'project');
        const localPackage = path.join(
            project,
            'node_modules',
            '@example',
            'local-cli',
        );
        fs.mkdirSync(path.join(localPackage, 'bin'), { recursive: true });
        fs.mkdirSync(project, { recursive: true });
        fs.writeFileSync(
            path.join(project, 'package.json'),
            JSON.stringify({
                name: 'demo-project',
                version: '1.0.0',
                scripts: { greet: 'echo hi' },
            }),
        );
        fs.writeFileSync(
            path.join(localPackage, 'package.json'),
            JSON.stringify({
                name: '@example/local-cli',
                version: '1.0.0',
                bin: { 'local-cli': 'bin/run.js' },
            }),
        );
        fs.writeFileSync(
            path.join(localPackage, 'bin', 'run.js'),
            "#!/usr/bin/env node\nprocess.stdout.write(JSON.stringify(process.argv.slice(2)) + '\\n');\n",
        );

        const npmRun = await runCommand(
            env.module,
            "cd project && npm run greet -- 'world test'",
        );
        assert.equal(npmRun.exitCode, 0);
        assert.equal(npmRun.output, 'hi world test\n');

        const local = await runCommand(env.module, 'npx local-cli --value local');
        assert.equal(local.exitCode, 0);
        assert.deepEqual(JSON.parse(local.output), ['--value', 'local']);
    } finally {
        fs.rmSync(env.root, { recursive: true, force: true });
    }
});

test('node builtin evaluates code inside the environment', async () => {
    const env = createTestEnvironment();
    try {
        const version = await runCommand(env.module, 'node -v');
        assert.equal(version.exitCode, 0);
        assert.match(version.output, /^v\d+\./);

        const result = await runCommand(
            env.module,
            "node -e 'console.log(process.env.HOME)'",
        );
        assert.equal(result.exitCode, 0);
        assert.equal(result.output.trim(), path.resolve(env.home));
    } finally {
        fs.rmSync(env.root, { recursive: true, force: true });
    }
});

test('interactive CLIs stay alive while waiting for stdin', async () => {
    const env = createTestEnvironment();
    try {
        const binDir = path.join(env.home, '.npm-global', 'bin');
        fs.mkdirSync(binDir, { recursive: true });
        fs.writeFileSync(
            path.join(binDir, 'ask'),
            [
                '#!/usr/bin/env node',
                "process.stdout.write('prompt>');",
                "process.stdin.setEncoding('utf8');",
                "process.stdin.once('data', (data) => {",
                "  process.stdout.write('got:' + data.trim() + '\\n');",
                '  process.exit(0);',
                '});',
            ].join('\n'),
        );
        fs.writeFileSync(
            path.join(binDir, 'prompt'),
            [
                '#!/usr/bin/env node',
                "const readline = require('node:readline');",
                "const rl = readline.createInterface({ input: process.stdin, output: process.stdout });",
                "rl.question('value? ', (answer) => {",
                "  process.stdout.write('answered:' + answer + '\\n');",
                '  rl.close();',
                '});',
            ].join('\n'),
        );
        fs.writeFileSync(
            path.join(binDir, 'raw-prompt'),
            [
                '#!/usr/bin/env node',
                "const readline = require('node:readline');",
                'readline.emitKeypressEvents(process.stdin);',
                'process.stdin.setRawMode(true);',
                "process.stdout.write('raw? ');",
                "let value = '';",
                "process.stdin.on('keypress', (text, key) => {",
                "  if (key && key.name === 'return') {",
                '    process.stdin.setRawMode(false);',
                "    process.stdout.write('\\nraw:' + value + '\\n');",
                '    process.exit(0);',
                '  }',
                "  if (key && key.name === 'backspace') {",
                '    value = value.slice(0, -1);',
                '    return;',
                '  }',
                '  if (text && key && !key.ctrl && !key.meta) value += text;',
                '});',
            ].join('\n'),
        );

        const interact = async (command, marker, reply) => {
            const { jobId } = env.module.startTerminal(command);
            let offset = 0;
            let output = '';
            let replied = false;
            let finalChunk = null;
            const deadline = Date.now() + 5000;
            while (Date.now() < deadline) {
                const chunk = env.module.pollTerminal(jobId, offset);
                output += chunk.output;
                offset = chunk.offset;
                if (!replied && output.includes(marker)) {
                    replied = true;
                    env.module.writeTerminal(jobId, `${reply}\r`);
                }
                if (chunk.done) {
                    finalChunk = chunk;
                    break;
                }
                await new Promise((resolve) => setTimeout(resolve, 10));
            }
            if (!finalChunk) {
                env.module.cancelTerminal(jobId);
            }
            assert.ok(replied);
            assert.ok(finalChunk);
            assert.equal(finalChunk.exitCode, 0);
            return output;
        };

        const raw = await interact('ask', 'prompt>', 'hello');
        assert.match(raw, /prompt>got:hello/);

        const readline = await interact('prompt', 'value?', 'world');
        assert.match(readline, /answered:world/);

        const rawPrompt = await interact('raw-prompt', 'raw?', 'secret');
        assert.match(rawPrompt, /raw:secret/);
    } finally {
        fs.rmSync(env.root, { recursive: true, force: true });
    }
});

test('long-running terminal jobs stream output and can be cancelled', async () => {
    const env = createTestEnvironment();
    try {
        const binDir = path.join(env.home, '.npm-global', 'bin');
        fs.mkdirSync(binDir, { recursive: true });
        fs.writeFileSync(
            path.join(binDir, 'slow'),
            "#!/usr/bin/env node\nprocess.stdout.write('tick\\n');\nsetInterval(() => {}, 1000);\n",
        );
        const { jobId } = env.module.startTerminal('slow');
        let offset = 0;
        let output = '';
        const deadline = Date.now() + 5000;
        while (!output.includes('tick') && Date.now() < deadline) {
            const chunk = env.module.pollTerminal(jobId, offset);
            output += chunk.output;
            offset = chunk.offset;
            await new Promise((resolve) => setTimeout(resolve, 10));
        }
        assert.match(output, /tick/);
        assert.equal(env.module.cancelTerminal(jobId).ok, true);

        let final = null;
        const cancelDeadline = Date.now() + 5000;
        while (Date.now() < cancelDeadline) {
            const chunk = env.module.pollTerminal(jobId, offset);
            offset = chunk.offset;
            if (chunk.done) {
                final = chunk;
                break;
            }
            await new Promise((resolve) => setTimeout(resolve, 10));
        }
        assert.ok(final);
        assert.equal(final.done, true);
        assert.equal(final.exitCode, 130);
    } finally {
        fs.rmSync(env.root, { recursive: true, force: true });
    }
});
