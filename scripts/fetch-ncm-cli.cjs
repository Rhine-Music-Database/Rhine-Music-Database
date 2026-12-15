// 构建期拉取 ncm-cli 0.1.7（不内置源码、不进仓库、不带任何凭证）。
//
// 产物：output/ncm-cli/0.1.7/{package.json, dist/, node_modules/, LICENSE, README.md}
// 幂等：目录已存在且 manifest 校验通过时直接返回，不再联网。
const crypto = require('node:crypto');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawnSync } = require('node:child_process');

const NCM_CLI_VERSION = '0.1.7';
const NCM_CLI_TARBALL_URL =
    process.env.RHINE_NCM_CLI_TARBALL
    || 'https://registry.npmjs.org/@music163/ncm-cli/-/ncm-cli-0.1.7.tgz';
// dist.integrity（npm registry 官方值），构建期强校验，防止包被替换。
const NCM_CLI_INTEGRITY =
    process.env.RHINE_NCM_CLI_INTEGRITY
    || 'sha512-2J1FKl8BxdNDjC9aAJ8WiTypWsfhyKUcS7UErYbNDNOhqD7eXCyGSOfUeMZYWhHy+CcxNllNFDhdFLqq5zS3tw==';
const OUTPUT_ROOT = path.resolve(__dirname, '..', 'output', 'ncm-cli');

function run(command, args, options = {}) {
    const result = spawnSync(command, args, { stdio: 'inherit', ...options });
    if (result.status !== 0) {
        throw new Error(`命令失败：${command} ${args.join(' ')}`);
    }
}

async function download(url, targetFile) {
    const response = await fetch(url);
    if (!response.ok) {
        throw new Error(`下载 ncm-cli 失败：${response.status} ${url}`);
    }
    const buffer = Buffer.from(await response.arrayBuffer());
    fs.writeFileSync(targetFile, buffer);
    return buffer;
}

function verifyIntegrity(buffer) {
    const digest = `sha512-${crypto.createHash('sha512').update(buffer).digest('base64')}`;
    if (digest !== NCM_CLI_INTEGRITY) {
        throw new Error(`ncm-cli tarball 校验失败：${digest}`);
    }
}

async function ensureNcmCli({ force = false } = {}) {
    const target = path.join(OUTPUT_ROOT, NCM_CLI_VERSION);
    const manifestPath = path.join(target, '.rhine-manifest.json');
    if (!force && fs.existsSync(manifestPath)) {
        try {
            const manifest = JSON.parse(fs.readFileSync(manifestPath, 'utf8'));
            if (manifest.version === NCM_CLI_VERSION && manifest.integrity === NCM_CLI_INTEGRITY) {
                return Promise.resolve(target);
            }
        } catch {
            // manifest 损坏就走重取。
        }
    }
    fs.rmSync(target, { recursive: true, force: true });
    const staging = fs.mkdtempSync(path.join(os.tmpdir(), 'ncm-cli-'));
    const tarball = path.join(staging, 'ncm-cli.tgz');
    try {
            const buffer = await download(NCM_CLI_TARBALL_URL, tarball);
            verifyIntegrity(buffer);
            run('tar', ['-xzf', tarball, '-C', staging]);
            const packageDir = path.join(staging, 'package');
            if (!fs.existsSync(path.join(packageDir, 'dist', 'index.js'))) {
                throw new Error('ncm-cli tarball 结构异常：缺少 dist/index.js');
            }
            fs.mkdirSync(target, { recursive: true });
            for (const name of ['package.json', 'dist', 'README.md', 'LICENSE']) {
                const source = path.join(packageDir, name);
                if (!fs.existsSync(source)) {
                    continue;
                }
                fs.cpSync(source, path.join(target, name), { recursive: true });
            }
            run('npm', [
                'install',
                '--omit=dev',
                '--ignore-scripts',
                '--no-audit',
                '--no-fund',
            ], { cwd: target });
            // ffprobe-static 会带上三套桌面平台的二进制（约 300MB+），APK 不需要；
            // 保留模块文件本身，运行时缺 bin 时由兼容层自行处理。
            fs.rmSync(path.join(target, 'node_modules', 'ffprobe-static', 'bin'), {
                recursive: true,
                force: true,
            });
            fs.writeFileSync(manifestPath, JSON.stringify({
                version: NCM_CLI_VERSION,
                integrity: NCM_CLI_INTEGRITY,
                fetchedAt: new Date().toISOString(),
            }, null, 2));
            return target;
        } finally {
            fs.rmSync(staging, { recursive: true, force: true });
        }
}

if (require.main === module) {
    const force = process.argv.includes('--force');
    ensureNcmCli({ force }).then((dir) => {
        console.log(`ncm-cli ${NCM_CLI_VERSION} 已就绪：${dir}`);
    }).catch((error) => {
        console.error(error instanceof Error ? error.message : error);
        process.exitCode = 1;
    });
}

module.exports = { NCM_CLI_VERSION, NCM_CLI_INTEGRITY, ensureNcmCli };
