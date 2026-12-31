// Appended only to a temporary copy of lab.mjs for an offline WKWebView test.
// The fake SDK is installed before any button is used. No network or audio.
const checkPage = window.labCheck;
window.labCheck = async () => {
    const baseline = await checkPage(false);
    const expect = (ok, name) => {
        if (!ok) {
            throw new Error('UI check failed at ' + name);
        }
    };
    const listeners = new Map();
    const emit = (name, data) => (listeners.get(name) ?? []).forEach((callback) => callback(data));
    const mock = {
        isAuthorized: false,
        isPlaying: false,
        storefrontId: 'us',
        playbackState: 0,
        addEventListener(name, callback) {
            if (!listeners.has(name)) {
                listeners.set(name, []);
            }
            listeners.get(name).push(callback);
        },
        authorize() {
            return undefined;
        },
        unauthorize() {
            this.isAuthorized = false;
            emit('authorizationStatusDidChange');
        },
        api: {
            music: async (path) => ({
                data: {
                    results: {
                        songs: {
                            data: [{ type: 'songs', id: '9999', attributes: { name: '<i>搜索结果</i>' } }],
                        },
                    },
                    data:
                        path === '/v1/me/library/playlists'
                            ? [
                                  {
                                      type: 'library-playlists',
                                      id: 'p.private',
                                      attributes: { name: '测试歌单' },
                                  },
                              ]
                            : [
                                  {
                                      id: 'i.secret',
                                      type: 'library-songs',
                                      attributes: {
                                          name: '测试歌曲',
                                          artistName: '测试歌手',
                                          durationInMillis: 193000,
                                          playParams: { catalogId: '1234' },
                                      },
                                  },
                                  {
                                      id: 'i.unknown',
                                      type: 'library-songs',
                                      attributes: { name: '仅资料库' },
                                  },
                                  {
                                      id: '5678',
                                      type: 'songs',
                                      attributes: { name: '后继歌曲', durationInMillis: 210000 },
                                  },
                              ],
                },
            }),
        },
        setQueue({ songs: ids }) {
            this.queue = { items: ids.map((id) => ({ id })) };
            this.queue.nextPlayableItem = this.queue.items[1];
            this.nowPlayingItem = this.queue.items[0];
            this.currentPlaybackDuration = 193;
            emit('queueItemsDidChange');
            return this.queue;
        },
        play() {
            this.isPlaying = true;
            this.playbackState = 1;
            emit('playbackStateDidChange');
        },
        pause() {
            this.isPlaying = false;
            this.playbackState = 2;
            emit('playbackStateDidChange');
        },
        stop() {
            this.isPlaying = false;
            this.playbackState = 0;
            emit('playbackStateDidChange');
        },
        clearQueue() {
            this.queue = {};
            this.nowPlayingItem = null;
        },
        skipToNextItem() {
            this.queue.previousPlayableItem = this.nowPlayingItem;
            this.nowPlayingItem = this.queue.nextPlayableItem;
            this.queue.nextPlayableItem = null;
            this.currentPlaybackDuration = 210;
            this.currentPlaybackTime = 0;
            emit('nowPlayingItemDidChange');
        },
        skipToPreviousItem() {
            this.queue.nextPlayableItem = this.nowPlayingItem;
            this.nowPlayingItem = this.queue.previousPlayableItem;
            this.queue.previousPlayableItem = null;
            this.currentPlaybackDuration = 193;
            emit('nowPlayingItemDidChange');
        },
        seekToTime(time) {
            this.currentPlaybackTime = time;
            emit('playbackTimeDidChange');
        },
    };
    window.MusicKit = {
        configure: () => mock,
        PlaybackStates: { none: 0, playing: 1, paused: 2 },
    };
    async function click(element) {
        expect(!element.disabled, element.id + ' enabled');
        element.click();
        for (let i = 0; i < 50 && busy; i++) {
            await new Promise((done) => setTimeout(done, 10));
        }
        expect(!busy, element.id + ' completed');
    }
    expect($('play').disabled && $('find').disabled && $('authorize').disabled, 'initial');
    expect(!$('help').open && $('endpoint').textContent === 'musickit.mikequ.top', 'edge endpoint');
    $('help').open = true;
    $('token').value = 'invalid';
    await click($('configure'));
    expect($('notice').textContent.includes('TOKEN_FORMAT') && !$('token').value, 'token redaction');
    const now = Math.floor(Date.now() / 1000);
    const sample = (obj) => btoa(JSON.stringify(obj)).replaceAll('=', '');
    const exp = now + 3600;
    const edgeToken =
        sample({ alg: 'ES256', kid: 'TEST' }) +
        '.' +
        sample({ iss: 'TEST', iat: now, exp, origin: [location.origin] }) +
        '.fake';
    let fetchCount = 0;
    window.fetch = async (url, options) => {
        fetchCount++;
        expect(
            url === tokenEndpoint && options.credentials === 'omit' && options.method === 'POST',
            'edge POST',
        );
        if (fetchCount === 1) {
            throw new Error('i.secret');
        }
        return new Response(JSON.stringify({ developerToken: edgeToken, expiresAt: exp }), {
            headers: { 'Content-Type': 'application/json; charset=utf-8' },
        });
    };
    await click($('connect'));
    expect($('notice').textContent.includes('EDGE_NETWORK') && !$('connect').disabled, 'retry failed HTTPS');
    const oldReader = mock.api.music;
    mock.api.music = async (path) => {
        expect(path === '/v1/storefronts/{{storefrontId}}', 'only public resource');
        return { data: { data: [{ type: 'storefronts', id: 'us' }] } };
    };
    const probe = await checkPage(false, true);
    mock.api.music = oldReader;
    expect(probe.ok && probe.appleApi && !authorized && fetchCount === 2, 'edge probe');
    expect(
        !document.body.innerText.includes(edgeToken) && !JSON.stringify(log).includes(edgeToken),
        'jwt hidden',
    );
    expect(!$('find').disabled && $('library').disabled, 'catalog before authorization');
    $('term').value = '搜索';
    await click($('find'));
    expect(
        $('results').textContent.includes('<i>搜索结果</i>') &&
            !$('results').querySelector('i') &&
            $('results').querySelector('button').disabled,
        'text-only catalog, no preview',
    );
    await click($('authorize'));
    expect($('notice').textContent.includes('AUTHORIZATION_ERROR'), 'cancel');
    mock.authorize = () => {
        mock.isAuthorized = true;
        mock.storefrontId = 'cn';
        emit('storefrontIdentifierDidChange');
        emit('authorizationStatusDidChange');
    };
    await click($('authorize'));
    expect(
        !$('results').children.length &&
            $('account').textContent.includes('CN') &&
            $('term').value === '搜索',
        'old storefront results discarded',
    );
    await click($('library'));
    expect($('results').children.length === 3, 'library songs');
    await click($('playlists'));
    expect($('results').textContent.includes('测试歌单'), 'library playlists');
    await click($('results').querySelector('button'));
    const buttons = $('results').querySelectorAll('button');
    expect(buttons.length === 3 && buttons[1].disabled, 'library-only song');
    await click(buttons[0]);
    expect($('title').textContent === '测试歌曲' && $('state').textContent === '播放中', 'now playing');
    renewSession();
    expect(
        refreshPending && !refreshing && $('connect').disabled && authorized,
        'hold renewal while playing',
    );
    refreshPending = false;
    expect($('playIcon').hasAttribute('hidden') && !$('pauseIcon').hasAttribute('hidden'), 'pause icon');
    progress.reset();
    for (let t = 0; t <= 10; t++) {
        progress.sample('1234', t, true, t, 193, 193);
    }
    await click($('next'));
    expect(
        $('title').textContent === '后继歌曲' &&
            previousRun?.longestSeconds === 10 &&
            previousRun.catalogSeconds === 193 &&
            $('next').disabled,
        'saved previous time',
    );
    await click($('previous'));
    expect($('title').textContent === '测试歌曲' && $('previous').disabled, 'previous item');
    await click($('play'));
    expect(!mock.isPlaying && $('state').textContent === '已暂停', 'pause');
    $('seek').value = 80;
    $('seek').dispatchEvent(new Event('input'));
    $('seek').dispatchEvent(new Event('change'));
    await new Promise((done) => setTimeout(done, 0));
    expect(mock.currentPlaybackTime === 80 && $('time').textContent === '1:20', 'seek');
    await click($('play'));
    const fetch = mock.api.music;
    let resolveRead;
    mock.api.music = () =>
        new Promise((done) => {
            resolveRead = done;
        });
    $('library').click();
    await click($('stop'));
    expect(!mock.isPlaying && !queue.length, 'stop during read');
    resolveRead({ data: { data: [] } });
    await click(buttons[0]);
    $('library').click();
    mock.unauthorize();
    await new Promise((done) => setTimeout(done, 0));
    expect(!busy && !mock.isPlaying && !$('results').children.length, 'permission loss');
    await click($('authorize'));
    resolveRead(await fetch('songs'));
    await new Promise((done) => setTimeout(done, 0));
    expect(!$('results').children.length, 'old response rejected after reauthorization');
    mock.api.music = fetch;
    await click($('library'));
    await click($('results').querySelector('button'));
    mock.clearQueue = () => {
        throw new Error('i.secret');
    };
    await click($('disconnect'));
    expect(!mock.isPlaying && !$('results').children.length && $('library').disabled, 'disconnect');
    document.dispatchEvent(
        new SecurityPolicyViolationEvent('securitypolicyviolation', {
            effectiveDirective: 'media-src',
            blockedURI: 'https://example.invalid/i.secret',
        }),
    );
    expect(log[0].code === 'csp.media-src' && !document.body.innerText.includes('i.secret'), 'CSP redaction');
    expect(
        !document.body.innerText.includes('测试歌曲') &&
            !JSON.stringify(log).includes('i.secret') &&
            !JSON.stringify(log).includes('p.private') &&
            !previousRun,
        'privacy',
    );
    return baseline;
};
