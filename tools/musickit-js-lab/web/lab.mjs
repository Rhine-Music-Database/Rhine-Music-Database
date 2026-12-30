import {
    catalogId,
    checkToken,
    errorCode,
    errorText,
    fetchDeveloperToken,
    libraryPlaylists,
    loadSdk,
    playlistSongs,
    prepare,
    Progress,
    querySongs,
    seconds,
    tokenEndpoint,
} from './kit.mjs';

const $ = (id) => document.getElementById(id);
const text = (id, value) => {
    $(id).textContent = value;
};
const clock = (value) =>
    Math.floor(seconds(value) / 60) + ':' + String(Math.floor(seconds(value) % 60)).padStart(2, '0');
const progress = new Progress();
const log = [];
const stopRequested = Symbol('stopRequested');
const reading = () => ['catalog', 'library', 'playlists'].includes(busy);
const states = {
    none: '尚未播放',
    loading: '载入中',
    playing: '播放中',
    paused: '已暂停',
    stopped: '已停止',
    ended: '曲目结束',
    seeking: '定位中',
    waiting: '等待中',
    stalled: '缓冲中',
    completed: '队列结束',
};

let kit;
let music;
let busy = '';
let failed = false;
let songs = [];
let queue = [];
let seeking = false;
let request;
let authorized = false;
let storefront;
let state = 'none';
let host = '浏览器';
let previousRun = null;
let errorSerial = 0;
let edgeExpiresAt = 0;
let refreshPending = false;
let refreshing = false;
let lastError = '';

function record(label, code, ms) {
    const time = new Date().toTimeString().slice(0, 8);
    log.unshift({ time, code, ms });
    log.length = Math.min(log.length, 50);
    const li = document.createElement('li');
    const stamp = document.createElement('time');
    stamp.textContent = time;
    li.append(stamp, label);
    $('events').prepend(li);
    if ($('events').children.length > 6) {
        $('events').lastChild.remove();
    }
    $('report').hidden = true;
    text('copyStatus', '');
}

function notice(message, problem = false) {
    text('notice', message);
    $('notice').classList.toggle('problem', problem);
}

function reportError(error) {
    errorSerial++;
    const code = errorCode(error);
    lastError = code;
    notice(errorText(code) + ' (' + code + ')', true);
    record('操作失败', code);
}

// Record only a directive name. A blocked URI or a sample can contain credentials.
document.addEventListener('securitypolicyviolation', (event) => {
    const allowed = ['script-src', 'script-src-elem', 'connect-src', 'media-src', 'worker-src', 'frame-src'];
    if (!allowed.includes(event.effectiveDirective)) {
        return;
    }
    errorSerial++;
    notice(errorText('CSP') + ' (' + event.effectiveDirective + ')', true);
    record('拦截 ' + event.effectiveDirective, 'csp.' + event.effectiveDirective);
});

function update() {
    const locked = Boolean(busy) || failed || refreshing;
    const playing = Boolean(music?.isPlaying);
    const canPlay = !locked && authorized && queue.length > 0;
    $('compactCheck').disabled = $('check').disabled = locked || Boolean(kit);
    text('compactCheck', kit ? '官方 SDK 已加载' : '检查官方 SDK');
    $('help').hidden = Boolean(music);
    $('connect').disabled = locked || playing || Boolean(queue.length);
    text('connect', music ? '更新开发者令牌' : '重新连接');
    $('connect').title = playing || queue.length ? '停止并清空队列后可以更新令牌' : '';
    $('configure').disabled = $('token').disabled = locked;
    $('authorize').disabled = locked || !music || authorized;
    $('authorize').classList.toggle('primary', Boolean(music) && !authorized);
    $('disconnect').disabled = Boolean(busy) || !authorized;
    $('find').disabled = locked || !music;
    $('playlists').disabled = $('library').disabled = locked || !authorized;
    $('play').disabled = !canPlay;
    $('stop').disabled = !music || (!queue.length && !playing) || (Boolean(busy) && !reading());
    $('next').disabled = !canPlay || !music.queue?.nextPlayableItem;
    $('previous').disabled = !canPlay || !music.queue?.previousPlayableItem;
    $('seek').disabled = !canPlay || !seconds(music?.currentPlaybackDuration);
    $('volume').disabled = !music;
    $('playIcon').toggleAttribute('hidden', playing);
    $('pauseIcon').toggleAttribute('hidden', !playing);
    $('play').title = playing ? '暂停' : '播放';
    $('play').setAttribute('aria-label', $('play').title);
    const region = /^[a-z]{2}$/.test(storefront ?? '') ? ' · ' + storefront.toUpperCase() : '';
    text('account', !music ? '未初始化' : (authorized ? '已授权' : '未授权') + region);
    for (const button of $('results').querySelectorAll('button')) {
        button.disabled =
            locked ||
            !authorized ||
            (button.dataset.index !== undefined && !songs[button.dataset.index]?.catalogId);
    }
}

function displaySongs(rows, personal = false) {
    songs = rows;
    $('results').replaceChildren();
    $('empty').hidden = rows.length > 0;
    text('resultCount', (personal ? '资料库' : '目录') + ' · 首屏 ' + rows.length + ' 首');
    text('empty', '没有符合条件的歌曲。');
    rows.forEach((song, index) => {
        const li = document.createElement('li');
        li.className = 'row';
        const info = document.createElement('div');
        info.className = 'track';
        const title = document.createElement('strong');
        title.textContent = song.title;
        const artist = document.createElement('small');
        artist.textContent = song.artist;
        info.append(title, artist);
        const duration = document.createElement('small');
        duration.textContent = clock(song.duration);
        const play = document.createElement('button');
        play.textContent = song.catalogId ? '从此播放' : '无目录关联';
        play.dataset.index = index;
        play.setAttribute('aria-label', play.textContent + ' ' + song.title);
        play.onclick = () => start(index);
        li.append(info, duration, play);
        $('results').append(li);
    });
    update();
}

function displayPlaylists(rows) {
    songs = [];
    $('results').replaceChildren();
    $('empty').hidden = rows.length > 0;
    text('empty', '没有可读取的歌单。');
    text('resultCount', '我的歌单 · 首屏 ' + rows.length + ' 个');
    for (const row of rows) {
        const li = document.createElement('li');
        li.className = 'row spread';
        const title = document.createElement('strong');
        title.textContent = row.title;
        const open = document.createElement('button');
        open.textContent = '查看歌曲';
        open.onclick = () => query('', row.id);
        li.append(title, open);
        $('results').append(li);
    }
    update();
}

function endSample() {
    if (progress.id && progress.longest >= 1) {
        previousRun = progress.summary();
        record('上首推进 ' + previousRun.longestSeconds + ' 秒', 'progress.saved');
    }
    progress.reset();
}

function syncClock() {
    const item = music?.nowPlayingItem;
    const id = catalogId(item);
    const row = queue.find((song) => song.catalogId === id);
    const pos = seconds(music?.currentPlaybackTime);
    const duration = seconds(music?.currentPlaybackDuration);
    const active = Boolean(queue.length);
    if (!seeking) {
        $('seek').max = Math.max(1, duration);
        $('seek').value = active ? pos : 0;
        text('time', clock(active ? pos : 0));
    }
    text('duration', clock(active ? duration : 0));
    if (active) {
        text('title', row?.title ?? item?.attributes?.name ?? '等待播放器确认曲目');
        text('artist', row?.artist ?? item?.attributes?.artistName ?? '');
    } else {
        text('title', '未选择歌曲');
        text('artist', '授权后，选择下方的歌曲开始测试。');
    }
    if (progress.id && id && progress.id !== id) {
        endSample();
    }
    if (active && id) {
        progress.sample(
            id,
            pos,
            Boolean(music?.isPlaying) && !seeking,
            performance.now() / 1000,
            row?.duration,
            duration,
        );
    }
    let detail =
        '队列 ' +
        (active ? (music.queue?.items?.length ?? 0) : 0) +
        ' 首　·　最长连续推进 ' +
        Math.floor(progress.longest) +
        ' 秒';
    if (row?.duration) {
        detail += '　·　目录 ' + clock(row.duration);
        if (duration > 0 && duration + 10 < row.duration) {
            detail += '（偏短，可能为试听）';
        }
    }
    text('evidence', detail);
}

function onPlayerEvent() {
    const newState =
        Object.keys(states).find((name) => kit.PlaybackStates?.[name] === music.playbackState) ?? 'none';
    if (state !== newState) {
        state = newState;
        record(states[state], 'playback.' + state);
    }
    text('state', states[state]);
    syncClock();
    update();
}

function syncSession() {
    const lost = authorized && !music.isAuthorized;
    const currentStorefront = String(music.storefrontId ?? '').toLowerCase();
    const changed = storefront !== undefined && storefront !== currentStorefront;
    storefront = currentStorefront;
    authorized = Boolean(music.isAuthorized);
    if (lost || changed) {
        // Pre-authorization catalog results can refer to a different storefront.
        if (busy && !['disconnect', 'authorize', 'configure'].includes(busy)) {
            request.abort(new Error(lost ? 'AUTHORIZATION_ERROR' : 'STOREFRONT_CHANGED'));
        }
        const wasActive = queue.length || music.isPlaying;
        queue = [];
        seeking = false;
        displaySongs([]);
        if (lost) {
            $('term').value = '';
        }
        text('empty', lost ? '重新授权后可读取资料库。' : errorText('STOREFRONT_CHANGED'));
        progress.reset();
        previousRun = null;
        syncClock();
        if (busy !== 'disconnect') {
            if (lost) {
                reportError('AUTHORIZATION_ERROR');
            } else {
                record('商店地区变化', 'storefront.changed');
                notice(errorText('STOREFRONT_CHANGED'));
            }
            if (wasActive) {
                stopPlayback().catch(reportError);
            }
        }
    }
    update();
}

function listen() {
    for (const name of [
        'playbackStateDidChange',
        'nowPlayingItemDidChange',
        'playbackDurationDidChange',
        'queueItemsDidChange',
        'queuePositionDidChange',
    ]) {
        music.addEventListener(name, onPlayerEvent);
    }
    music.addEventListener('authorizationStatusDidChange', syncSession);
    music.addEventListener('storefrontIdentifierDidChange', syncSession);
    music.addEventListener('playbackTimeDidChange', syncClock);
    music.addEventListener('mediaPlaybackError', reportError);
    music.addEventListener('drmUnsupported', () => reportError('DRM'));
    music.addEventListener('nowPlayingItemDidChange', () => record('曲目变化', 'item.changed'));
    syncSession();
    onPlayerEvent();
}

async function run(name, description, action, limit = 25000) {
    if (busy || (failed && name !== 'disconnect' && name !== 'stop')) {
        return;
    }
    busy = name;
    const before = errorSerial;
    const start = performance.now();
    const controller = new AbortController();
    request = controller;
    update();
    notice(description + '…');
    let timer;
    const cancellation = new Promise((_, reject) => {
        controller.signal.addEventListener('abort', () => reject(controller.signal.reason), { once: true });
        timer = setTimeout(() => controller.abort(new Error('TIMEOUT')), limit);
    });
    try {
        const result = await Promise.race([action(controller.signal), cancellation]);
        if (before === errorSerial) {
            if (result) {
                notice(result);
            }
            record(description + '完成', name, Math.round(performance.now() - start));
        }
    } catch (error) {
        if (controller.signal.aborted) {
            error = controller.signal.reason;
        }
        if (errorCode(error) === 'TIMEOUT') {
            failed = true;
            if (music && ['queue', 'toggle', 'next', 'previous', 'seek'].includes(name)) {
                stopPlayback().catch(reportError);
            }
        }
        if (before === errorSerial && error !== stopRequested) {
            reportError(error);
        }
    } finally {
        clearTimeout(timer);
        busy = '';
        request = null;
        update();
        if (failed) {
            notice(errorText('TIMEOUT'), true);
        } else if (refreshPending && !queue.length && !music?.isPlaying) {
            renewSession();
        }
    }
    if (controller.signal.reason === stopRequested) {
        await requestStop();
    }
}

async function ensureSdk() {
    if (!kit) {
        text('sdk', '加载中');
        try {
            kit = await loadSdk();
            text('sdk', '已加载');
        } catch (error) {
            text('sdk', '加载失败');
            throw error;
        }
    }
}

function checkSdk() {
    return run('sdk', '加载 SDK', async () => {
        await ensureSdk();
        return '已加载官方 MusicKit JS v3。可重新连接签发服务或手动输入令牌。';
    });
}

$('compactCheck').onclick = $('check').onclick = checkSdk;

// MusicKit v3 is a document singleton. Reload in the same website data store
// instead of clearing the user's authorization or persisting either token.
function renewSession() {
    if (refreshing || failed || !music) {
        return;
    }
    if (busy || queue.length || music.isPlaying) {
        refreshPending = true;
        text(
            'tokenStatus',
            queue.length || music.isPlaying ? '停止并清空队列后自动更新' : '当前操作完成后自动更新',
        );
        return;
    }
    refreshing = true;
    update();
    location.reload();
}

async function configure(manualToken) {
    if (busy || failed || music) {
        return;
    }
    const automatic = manualToken === undefined;
    lastError = '';
    edgeExpiresAt = 0;
    text('tokenStatus', automatic ? '正在获取开发者令牌…' : '正在检查手动令牌…');
    await run(
        'configure',
        '连接 Apple Music',
        async (signal) => {
            let token = manualToken;
            if (automatic) {
                const pending = request;
                const timeout = setTimeout(() => pending.abort(new Error('EDGE_TIMEOUT')), 12000);
                try {
                    const response = await fetchDeveloperToken(location.origin, signal);
                    signal.throwIfAborted();
                    token = response.token;
                    edgeExpiresAt = response.expiresAt;
                    record('已获取开发者令牌', 'edge.ready');
                } finally {
                    clearTimeout(timeout);
                }
            } else {
                checkToken(token, location.origin);
            }
            text('tokenStatus', '正在初始化 MusicKit JS…');
            await ensureSdk();
            signal.throwIfAborted();
            const configured = await kit.configure({
                developerToken: token,
                app: { name: 'Rhine Music Lab', build: '1' },
            });
            signal.throwIfAborted();
            music = configured ?? kit.getInstance();
            if (!music) {
                throw new Error('CONFIGURATION_ERROR');
            }
            $('token').value = '';
            if (edgeExpiresAt) {
                const expiry = new Date(edgeExpiresAt * 1000);
                const time = expiry.toLocaleTimeString('zh-CN', {
                    hour: '2-digit',
                    minute: '2-digit',
                    hour12: false,
                });
                text('tokenStatus', '开发者令牌 · ' + time + ' 到期 · 空闲时自动更新');
                setTimeout(renewSession, Math.max(0, expiry.getTime() - Date.now() - 300000));
            } else {
                text('tokenStatus', '正在使用手动令牌');
            }
            listen();
            music.volume = Number($('volume').value) / 100;
            return authorized
                ? '已恢复网页授权，可以查询资料库和播放。'
                : '已连接。可以搜索曲库，登录 Apple Music 后可读取资料库和测试播放。';
        },
        45000,
    );
    if (!music) {
        text('tokenStatus', edgeExpiresAt ? '已取得令牌，初始化未完成' : '未连接');
    }
}

$('connect').onclick = () => (music ? renewSession() : configure());
$('config').onsubmit = (event) => {
    event.preventDefault();
    const token = $('token').value.trim();
    $('token').value = '';
    configure(token);
};
$('authorize').onclick = () =>
    run(
        'authorize',
        '等待授权',
        async (signal) => {
            await music.authorize();
            signal.throwIfAborted();
            syncSession();
            if (!authorized) {
                throw new Error('AUTHORIZATION_ERROR');
            }
            return '授权成功。请单独验证资料库访问和整曲播放。';
        },
        180000,
    );
window.addEventListener('authorization-window-closed', () => {
    const pending = request;
    if (busy !== 'authorize') {
        return;
    }
    setTimeout(() => {
        if (pending === request && !music.isAuthorized) {
            pending.abort(new Error('AUTHORIZATION_ERROR'));
        }
    }, 2000);
});

async function stopPlayback() {
    queue = [];
    seeking = false;
    endSample();
    try {
        await music.stop();
    } finally {
        onPlayerEvent();
        await music.clearQueue();
    }
}
$('disconnect').onclick = () =>
    run('disconnect', '断开授权', async () => {
        // Revoking access must still be attempted if playback cleanup fails or hangs.
        const cleanup = queue.length || music.isPlaying ? stopPlayback().catch(reportError) : null;
        await music.unauthorize();
        syncSession();
        if (authorized) {
            throw new Error('ACCESS_DENIED');
        }
        await cleanup;
        return '已断开本页授权。';
    });
$('reset').onclick = () => location.reload();

function query(term, playlistId) {
    run(term ? 'catalog' : 'library', term ? '目录查询' : '资料库歌曲查询', async (signal) => {
        const rows = playlistId
            ? await playlistSongs(music, playlistId, signal)
            : await querySongs(music, term, signal);
        signal.throwIfAborted();
        if (!term && !music.isAuthorized) {
            throw new Error('AUTHORIZATION_ERROR');
        }
        displaySongs(rows, !term);
        return !authorized
            ? '目录查询已完成。授权后才能播放。'
            : '点击“从此播放”测试所选歌曲及其后最多三首目录歌曲。';
    });
}
$('search').onsubmit = (event) => {
    event.preventDefault();
    const term = $('term').value.trim();
    if (term) {
        query(term);
    }
};
$('library').onclick = () => query('');
$('playlists').onclick = () =>
    run('playlists', '歌单查询', async (signal) => {
        const rows = await libraryPlaylists(music, signal);
        signal.throwIfAborted();
        if (!music.isAuthorized) {
            throw new Error('AUTHORIZATION_ERROR');
        }
        displayPlaylists(rows);
        return '只读预览前 12 个歌单，每个歌单最多读取前 12 项。';
    });

function start(index) {
    run('queue', '创建播放队列', async (signal) => {
        endSample();
        queue = [];
        const count = await prepare(music, songs, index);
        signal.throwIfAborted();
        queue = songs;
        onPlayerEvent();
        await music.play();
        return '播放器接受了 ' + count + ' 首歌。请核对声音、时长和自然切歌。';
    });
}
for (const [key, action, label] of [
    ['previous', 'skipToPreviousItem', '上一首'],
    ['next', 'skipToNextItem', '下一首'],
]) {
    $(key).onclick = () =>
        run(key, label, async () => {
            await music[action]();
            return label + '请求已发送。';
        });
}
$('play').onclick = () =>
    run('toggle', '播放控制', async () => {
        if (music.isPlaying) {
            music.pause();
        } else {
            await music.play();
        }
        return '已请求切换播放状态。';
    });
async function requestStop() {
    if (reading()) {
        request.abort(stopRequested);
        return;
    }
    return run('stop', '停止', async () => {
        await stopPlayback();
        return '已停止并清空队列。';
    });
}
$('stop').onclick = requestStop;
$('seek').oninput = () => {
    seeking = true;
    text('time', clock(Number($('seek').value)));
};
$('seek').onchange = () => {
    const position = Number($('seek').value);
    seeking = false;
    progress.sample(progress.id, position, false);
    run('seek', '定位', async () => {
        await music.seekToTime(position);
        return '已请求定位到 ' + clock(position) + '。';
    });
};
$('volume').oninput = () => {
    music.volume = Number($('volume').value) / 100;
};

$('copy').onclick = async () => {
    const report = JSON.stringify(
        {
            host,
            secure: isSecureContext,
            eme: Boolean(navigator.requestMediaKeySystemAccess),
            sdk: Boolean(kit),
            edge: Boolean(edgeExpiresAt),
            configured: Boolean(music),
            authorized,
            state,
            current: progress.summary(),
            previous: previousRun,
            events: log,
        },
        null,
        2,
    );
    try {
        await navigator.clipboard.writeText(report);
        text('copyStatus', '已复制，不含令牌或曲目信息。');
    } catch {
        $('report').hidden = false;
        $('report').value = report;
        $('report').select();
        text('copyStatus', '请手动复制选中的内容。');
    }
};

const ready = (async () => {
    const bridge = window.webkit?.messageHandlers?.rhineLab;
    let testing = false;
    if (bridge) {
        try {
            const answer = await bridge.postMessage('ping');
            testing = answer === 'WKWebView-test';
            if (answer === 'WKWebView' || testing) {
                host = 'WKWebView';
            }
        } catch {
            host = '通信失败';
        }
    }
    text('host', host);
    text('endpoint', new URL(tokenEndpoint).hostname);
    text('origin', location.origin);
    text('secure', isSecureContext ? '已开启' : '不可用');
    text('eme', navigator.requestMediaKeySystemAccess ? '已提供' : '未提供');
    record('本机页面就绪', 'document.ready');
    update();
    if (testing || (bridge && host !== 'WKWebView')) {
        text('tokenStatus', '未连接');
        notice(testing ? '自检模式，未自动请求开发者令牌。' : '本机消息桥不可用，请重置页面。');
        return;
    }
    await configure();
})();

// Only --probe-edge uses the deployed signer. It requests one public
// storefront record via the SDK, never authorization, user data or media.
window.labCheck = async (probe, edge = false) => {
    await ready;
    let appleApi = false;
    if (edge) {
        await configure();
        if (music && !authorized) {
            await run('storefront', '验证 Apple API', async (signal) => {
                const response = await music.api.music(
                    '/v1/storefronts/{{storefrontId}}',
                    {},
                    {
                        fetchOptions: { signal },
                    },
                );
                signal.throwIfAborted();
                const item = response?.data?.data?.[0];
                if (item?.type !== 'storefronts' || !item.id) {
                    throw new Error('INVALID_RESPONSE');
                }
                appleApi = true;
                return '签发服务和 Apple API 已验证，未登录或请求媒体。';
            });
        }
    } else if (probe) {
        await checkSdk();
    }
    const bridge = host === 'WKWebView';
    const layout = document.documentElement.scrollWidth <= innerWidth && $('connect').offsetWidth > 60;
    const passed = edge
        ? Boolean(edgeExpiresAt && music && appleApi && !lastError)
        : (!probe || Boolean(kit)) && !music;
    return {
        bridge,
        layout,
        secure: isSecureContext,
        eme: Boolean(navigator.requestMediaKeySystemAccess),
        sdk: Boolean(kit),
        edge: Boolean(edgeExpiresAt),
        configured: Boolean(music),
        appleApi,
        lastError,
        ok: bridge && layout && isSecureContext && passed && !authorized,
    };
};
