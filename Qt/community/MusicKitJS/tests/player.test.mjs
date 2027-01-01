import assert from 'node:assert/strict';
import test from 'node:test';
import { WebPlayer, problem } from '../web/player.mjs';

const states = { playing: 1, paused: 2, loading: 3, ended: 4, completed: 5 };
const play = (generation = 1, id = '42', position = 0, paused = false, volume = 0.75) => ({
    op: 'playback',
    generation,
    args: [id, position, paused, volume],
});
const control = (generation, name, value = 0) => ({ op: 'control', generation, args: [name, value] });

test('定位悬挂时停止和切歌不等待旧 Promise', async () => {
    for (const next of [control(2, 'stop'), play(2, '31')]) {
        const { player, music, calls } = fixture();
        await player.run(play());
        let started;
        const ready = new Promise((resolve) => {
            started = resolve;
        });
        music.seekToTime = () => {
            started();
            return new Promise(() => {});
        };
        const stale = player.run(control(1, 'seek', 3500)).catch((e) => e.message);
        await ready;
        const command = player.run(next);
        await new Promise((resolve) => setImmediate(resolve));
        assert(calls.includes('stop'));
        assert.equal(music.isPlaying, next.op === 'playback');
        await command;
        assert.equal(await stale, 'CANCELLED');
    }
});

test('SDK 拒绝停止时让宿主退出，覆盖停止、切歌和失败后的清理', async () => {
    for (const command of [control(2, 'stop'), play(2, '31'), control(1, 'resume')]) {
        const { player, music, events } = fixture();
        await player.run(play());
        music.stop = music.play = async () => {
            throw new Error('PLAYBACK');
        };
        await assert.rejects(player.run(command), /PLAYBACK/);
        await player.serial;
        assert.equal(events.filter((e) => e.event === 'fatal').length, 1);
    }
});

test('SDK 停止超时也回收旧宿主', async (t) => {
    const { player, music, events } = fixture();
    await player.run(play());
    t.mock.timers.enable({ apis: ['setTimeout'] });
    music.stop = () => new Promise(() => {});
    const pending = player.run(play(2, '31')).catch((error) => error.message);
    await new Promise((resolve) => setImmediate(resolve));
    t.mock.timers.tick(2000);
    await new Promise((resolve) => setImmediate(resolve));
    assert.equal(events.at(-1).event, 'fatal');
    assert.equal(events.at(-1).error, 'STOP_TIMEOUT');
    assert.equal(await pending, 'TIMEOUT');
});

function fixture() {
    const calls = [];
    const events = [];
    const listeners = {};
    const music = {
        isAuthorized: true,
        isPlaying: false,
        currentPlaybackTime: 0,
        currentPlaybackDuration: 123.45,
        addEventListener(name, handler) {
            listeners[name] = handler;
        },
        async setQueue(options) {
            calls.push(['queue', options]);
            this.nowPlayingItem = { id: options.songs[0] };
            this.playbackState = states.paused;
            return { items: [this.nowPlayingItem] };
        },
        async stop() {
            this.isPlaying = false;
            calls.push('stop');
        },
        async clearQueue() {
            this.nowPlayingItem = null;
            calls.push('clear');
        },
        async play() {
            this.isPlaying = true;
            this.playbackState = states.playing;
            calls.push('play');
        },
        async pause() {
            this.isPlaying = false;
            this.playbackState = states.paused;
            calls.push('pause');
        },
        async seekToTime(time) {
            this.currentPlaybackTime = time;
            calls.push(['seek', time]);
        },
    };
    const interact = {
        cancel(onlyPlayback) {
            assert.equal(onlyPlayback, true);
        },
        ask: (type, work) => {
            calls.push(type + '-prompt');
            return work();
        },
    };
    const player = new WebPlayer(music, states, (message) => events.push(message), interact);
    return { player, music, calls, events, interact, listeners };
}

test('MusicKit 的目标码率和曲目支持列表不能作为当前音质上报', async () => {
    const { player, music, events, listeners } = fixture();
    music.bitrate = 256000;
    await player.run(play());
    music.nowPlayingItem.attributes = { audioVariants: ['lossless', 'hi-res-lossless'] };
    const initial = events.at(-1).state;
    assert.equal(initial.playing, true);
    assert(!Object.hasOwn(initial, 'audioVariant'));
    assert(!Object.hasOwn(initial, 'bitrate'));
    music.bitrate = 64000;
    listeners.playbackBitrateDidChange?.();
    listeners.playbackStateDidChange();
    assert.deepEqual(events.at(-1).state, initial);
});

test('只提交指定单曲，暂停恢复、定位和音量均沿用 Qt 单位与意图', async () => {
    const { player, music, calls, events } = fixture();
    await player.run(play(1, '32', 2350, true, 2));
    assert.deepEqual(calls, [
        ['queue', { songs: ['32'], startPlaying: false }],
        ['seek', 2.35],
    ]);
    assert.deepEqual(events.at(-1).state, {
        playing: false,
        requested: false,
        buffering: false,
        seekable: true,
        position: 2350,
        duration: 123450,
        volume: 1,
        ended: false,
        error: '',
    });
    await player.run(control(1, 'resume'));
    assert.equal(events.at(-1).state.playing, true);
    await player.run(control(1, 'pause'));
    assert.equal(events.at(-1).state.requested, false);
    await player.run(control(1, 'volume', -2));
    assert.equal(music.volume, 0);
    await player.run(control(1, 'seek', 5005));
    assert.equal(music.currentPlaybackTime, 5.005);
    await player.run(control(2, 'stop'));
    assert.equal(player.active, false);
    assert.deepEqual(calls.slice(-2), ['stop', 'clear']);
    await assert.rejects(player.run(control(1, 'resume')), /CANCELLED/);
});

test('未授权、无目录映射、被替换或插入曲目时不播放', async () => {
    const { player, music, calls } = fixture();
    music.isAuthorized = false;
    await assert.rejects(player.run(play()), /AUTH/);
    music.isAuthorized = true;
    await assert.rejects(player.run(play(2, 'library-i.3')), /NO_CATALOG/);
    for (const [index, items] of [[], [{ id: '99' }], [{ id: '42' }, { id: '99' }]].entries()) {
        music.setQueue = async () => ({ items });
        await assert.rejects(player.run(play(index + 3)), /UNAVAILABLE/);
    }
    assert.equal(calls.includes('play'), false);
    assert.equal(player.active, false);
});

test('切歌时舍弃迟到的 setQueue，停止后不接受旧代指令', async () => {
    const { player, music, calls, events } = fixture();
    const deferred = () => {
        let resolve;
        const promise = new Promise((done) => {
            resolve = done;
        });
        return { promise, resolve };
    };
    const started = deferred();
    const pending = deferred();
    const setQueue = music.setQueue;
    music.setQueue = (options) => {
        music.setQueue = setQueue;
        started.resolve();
        return pending.promise;
    };
    const old = player.run(play(1));
    await started.promise;
    const current = player.run(play(2, '31'));
    pending.resolve({ items: [{ id: '42' }] });
    await assert.rejects(old, /CANCELLED/);
    await current;
    assert.deepEqual(
        events.map((e) => e.generation),
        [2],
    );
    assert.equal(calls.filter((v) => v === 'play').length, 1);
    await assert.rejects(player.run(play(1)), /CANCELLED/);
    await player.run(control(3, 'stop'));
    assert.equal(player.active, false);
});

test('手势重试有明确入口，授权被撤销时不再尝试播放', async () => {
    const { player, music, calls, interact } = fixture();
    const original = music.play;
    const deny = async () => {
        music.play = original;
        throw Object.assign(new Error('requires interaction'), { name: 'NotAllowedError' });
    };
    music.play = deny;
    await player.run(play());
    assert.deepEqual(calls.slice(-2), ['play-prompt', 'play']);
    music.play = deny;
    interact.ask = async (_, work) => {
        music.isAuthorized = false;
        await work();
    };
    await assert.rejects(player.run(play(2)), /AUTH/);
    assert.equal(calls.filter((v) => v === 'play').length, 1);
});

test('结束事件只触发一次，暂停载入不触发结束，状态只包含允许的字段', async () => {
    const { player, music, listeners, events } = fixture();
    await player.run(play());
    music.playbackState = states.ended;
    music.isPlaying = false;
    listeners.playbackStateDidChange();
    music.playbackState = states.completed;
    listeners.playbackStateDidChange();
    listeners.playbackTimeDidChange();
    assert.equal(events.filter((e) => e.state.ended).length, 1);
    assert.equal(player.active, false);
    await player.run(play(2, '42', 0, true));
    music.playbackState = states.ended;
    listeners.playbackStateDidChange();
    assert.equal(events.at(-1).state.ended, false);
    listeners.mediaPlaybackError({ error: { errorCode: 'MEDIA_KEY', token: 'sensitive' } });
    assert.equal(events.at(-1).state.error, 'DRM');
    assert.doesNotMatch(JSON.stringify(events), /sensitive/);
});

test('开发者凭证错误、授权过期、拒绝访问和订阅错误分别上报', () => {
    assert.equal(problem({ status: 401 }), 'DEVELOPER');
    assert.equal(problem({ status: 403 }), 'DENIED');
    assert.equal(problem({ status: 429 }), 'RATE');
    assert.equal(problem({ name: 'TimeoutError' }), 'TIMEOUT');
    assert.equal(problem({ errorCode: 'TOKEN_EXPIRED' }), 'AUTH');
    assert.equal(problem({ errorCode: 'SUBSCRIPTION_ERROR' }), 'SUBSCRIPTION');
    assert.equal(problem(new Error('sensitive')), 'NETWORK');
});
