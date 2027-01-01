const fs = require('node:fs');
const path = require('node:path');

// npm 每次重设自己管理的选项，避免上次裁剪配置污染默认包。默认值由 CMake 决定。
function distributionArgs(env = process.env) {
    return [
        'RHINE_DISTRIBUTION',
        'RHINE_ENABLE_DSP',
        'RHINE_ENABLE_UPDATER',
        'RHINE_ENABLE_SENTRY',
        'RHINE_ENABLE_SQL_CACHE',
        'RHINE_ENABLE_D3D12_BACKEND',
        'RHINE_ENABLE_FIDELITYFX',
        'RHINE_ENABLE_REHEARSAL',
        'RHINE_ENABLE_MUSICKIT_JS',
    ].map((key) => (env[key] === undefined ? `-U${key}` : `-D${key}=${env[key]}`));
}

function readDistribution(build) {
    const config = JSON.parse(fs.readFileSync(path.join(build, 'rhine-distribution.json'), 'utf8'));
    if (!config.profile || typeof config.updater !== 'boolean' || typeof config.sentry !== 'boolean') {
        throw new Error(`Invalid distribution configuration in ${build}`);
    }
    return config;
}

// 只按当前配置复制，避免同一构建目录中上次留下的宿主进入关闭功能的包。
function deployWindowsMusic(build, app) {
    const flag = fs.readFileSync(path.join(build, 'rhine-musickit-js.txt'), 'utf8').trim();
    if (flag === 'OFF') {
        return;
    }
    if (flag !== 'ON') {
        throw new Error('Invalid Windows MusicKit JS build setting');
    }
    const host = 'RhineMusicWebHost.exe';
    fs.copyFileSync(path.join(build, host), path.join(app, host));
    fs.mkdirSync(path.join(app, 'MusicKitJS'), { recursive: true });
    for (const file of ['player.html', 'LICENSE.txt', 'NOTICE.txt']) {
        fs.copyFileSync(path.join(build, 'MusicKitJS', file), path.join(app, 'MusicKitJS', file));
    }
}

module.exports = { distributionArgs, readDistribution, deployWindowsMusic };
