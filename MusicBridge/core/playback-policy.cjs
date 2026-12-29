'use strict';

const { PluginError } = require('./errors.cjs');
const { needsPlaybackMigration } = require('../plugins/sdk/compatibility.cjs');
const migration = require('../plugins/sdk/legacy-playback.json');

// 只改运行时目录，不回写用户安装的清单、摘要或插件数据。
function playbackManifest(manifest) {
    const legacy = needsPlaybackMigration(manifest);
    const view = structuredClone(manifest);
    delete view.capabilities?.alternativeSource;
    delete view.media?.alternativeHosts;
    if (legacy) {
        if (view.requiresHostFeatures?.capabilities) {
            view.requiresHostFeatures.capabilities = view.requiresHostFeatures.capabilities.filter(
                (feature) => feature !== 'alternativeSource',
            );
        }
        if (view.quality?.options) {
            view.quality.options = view.quality.options.filter(
                ({ id }) => !migration.retiredQualities.includes(id),
            );
        }
        // 旧详情缓存可能包含跨平台候选曲目。
        view.cache = { ...view.cache, version: (view.cache?.version || view.version) + '-direct' };
    }
    return view;
}

function checkRoute(route, params) {
    if ((route === '/song/url' || route === '/song/url/v1') && Object.hasOwn(params ?? {}, 'unblock')) {
        throw new PluginError(400, 'route.invalid', '插件路由无效');
    }
}

async function importedMetadata(adapter, operation, id, offset) {
    // 旧版详情和分页会主动搜索其他平台，仅调用原始元数据接口。
    const [track] = await adapter.dispatchNative('songs', [[id]]);
    if (!track) {
        throw new PluginError(404, 'track.missing', '未找到导入曲目');
    }
    if (operation === 'detail') {
        return [track, [track], [track.id]];
    }
    const items = offset > 0 ? [] : [track];
    return { items, total: 1, rawCount: items.length, more: false };
}

function directPlaybackArgs(args, legacy) {
    let [track, quality] = args;
    if (legacy) {
        if (isImportedSong(track) || track?.extensions?.platform === 'external') {
            throw new PluginError(403, 'playback.unavailable', '导入曲目仅提供资料，请在原平台播放');
        }
        if (track?.extensions?.preferredFor) {
            track = { ...track, extensions: { ...track.extensions } };
            delete track.extensions.preferredFor;
        }
        if (migration.retiredQualities.includes(quality)) {
            quality = 'hq';
        }
    }
    // 2.x 旧契约要求第三项为布尔值，与是否声明可选能力无关。
    return [track, quality, false];
}

function isImportedSong(track) {
    const id = String(track?.id || '').trim();
    return migration.importedSongPrefixes.some((prefix) => id.startsWith(prefix));
}

/** 在所有宿主入口共用的适配器边界限制旧参数，保留原插件的方法接收者。 */
function withPlaybackPolicy(adapter, manifest) {
    const legacy = needsPlaybackMigration(manifest);
    const runtime = {
        ...adapter,
        async dispatchNative(operation, args = []) {
            if (operation === 'request') {
                checkRoute(args[0], args[1]);
            }
            if (operation === 'playback' || operation === 'preview') {
                return adapter.dispatchNative(operation, directPlaybackArgs(args, legacy));
            }
            if (legacy && (operation === 'detail' || operation === 'trackPage') && isImportedSong(args[0])) {
                if (!manifest.operations?.songs) {
                    throw new PluginError(400, 'provider.unsupported', '插件不支持读取曲目资料');
                }
                return importedMetadata(adapter, operation, String(args[0].id).trim(), args[1]);
            }
            return adapter.dispatchNative(operation, args);
        },
        async dispatchRoute(route, params) {
            checkRoute(route, params);
            if (typeof adapter.dispatchRoute !== 'function') {
                throw new PluginError(400, 'route.invalid', '插件路由无效');
            }
            return adapter.dispatchRoute(route, params);
        },
    };
    for (const name of ['capabilities', 'dispose']) {
        if (typeof adapter[name] === 'function') {
            runtime[name] = adapter[name].bind(adapter);
        }
    }
    return runtime;
}

module.exports = { playbackManifest, withPlaybackPolicy };
