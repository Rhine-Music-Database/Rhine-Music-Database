import { catalogId, errorCode, seconds } from './sdk.mjs';

const ms = (value) => Math.round(seconds(value) * 1000);
const clamp = (value) => Math.min(1, Math.max(0, Number.isFinite(value) ? value : 1));

export function problem(error) {
    const known = [
        'AUTH',
        'SIZE',
        'CANCELLED',
        'UNSUPPORTED',
        'NO_CATALOG',
        'UNAVAILABLE',
        'PLAYBACK',
        'INVALID_RESPONSE',
    ];
    if (known.includes(error?.message)) {
        return error.message;
    }
    const code = errorCode(error);
    // Developer Token 失效和用户撤销授权需要不同处理，前者不能清除用户记录。
    if (code === 'AUTHORIZATION_ERROR' || code === 'TOKEN_EXPIRED') {
        return 'AUTH';
    }
    if (code === 'UNAUTHORIZED_ERROR') {
        return 'DEVELOPER';
    }
    if (code === 'ACCESS_DENIED') {
        return 'DENIED';
    }
    if (code === 'SUBSCRIPTION_ERROR') {
        return 'SUBSCRIPTION';
    }
    if (code === 'QUOTA_EXCEEDED') {
        return 'RATE';
    }
    if (code === 'TIMEOUT' || error?.name === 'TimeoutError') {
        return 'TIMEOUT';
    }
    if (
        code.includes('DRM') ||
        code.includes('KEY_SYSTEM') ||
        code.startsWith('MEDIA_KEY') ||
        code === 'MEDIA_LICENSE' ||
        code === 'MEDIA_SESSION' ||
        code === 'MEDIA_CERTIFICATE' ||
        code === 'WIDEVINE_CDM_EXPIRED' ||
        code === 'PLAYREADY_CBC_ENCRYPTION_ERROR' ||
        code === 'OUTPUT_RESTRICTED'
    ) {
        return 'DRM';
    }
    if (code.startsWith('CONTENT_') || code === 'NO_QUEUE' || code === 'FILTERED') {
        return 'UNAVAILABLE';
    }
    return code === 'MEDIA_PLAYBACK' ? 'PLAYBACK' : 'NETWORK';
}

// MusicKit 可能同时返回 REQUEST_ERROR 和 HTTP 状态；检查 SDK 包装及 Error.cause。
// 只传递白名单中的数值，绝不把异常对象或响应正文送到宿主。
export function requestFailure(operation, error) {
    // 只对幂等的喜爱状态核验透传可退避错误。歌单和详情仍只需认证和权限状态。
    const importing = operation === 'importTracks';
    const causes = new Set([error]);
    let code = 'NETWORK';
    let status;
    for (const cause of causes) {
        const detail = problem(cause);
        if (code === 'NETWORK' || detail === 'AUTH') {
            code = detail;
        }
        const raw = cause?.response?.status ?? cause?.status ?? cause?.statusCode;
        const http = typeof raw === 'string' ? Number(raw) : raw;
        // 包装层可能给出可重试的状态。明确的凭证错误或权限拒绝优先，禁止重发写入。
        const importStatus = importing && [400, 404, 422, 429, 500, 502, 503].includes(http);
        const retryStatus = operation === 'likedState' && [429, 500, 502, 503].includes(http);
        if (http === 401 || http === 403 || (!status && (importStatus || retryStatus || http === 429))) {
            status = http;
        }
        if (cause?.error) {
            causes.add(cause.error);
        }
        if (cause?.cause) {
            causes.add(cause.cause);
        }
    }
    if (status === 401 && code !== 'AUTH') {
        code = 'DEVELOPER';
    } else if (status === 403 && code !== 'AUTH' && code !== 'SUBSCRIPTION') {
        code = 'DENIED';
    } else if (status === 429 && code === 'NETWORK') {
        code = 'RATE';
    }
    return status ? { error: code, status } : { error: code };
}

// 一次只安装一首。Qt 持有完整队列，WebKit 只报告当前代的播放状态和一次自然结束。
export class WebPlayer {
    constructor(music, states, publish, interact) {
        this.music = music;
        this.states = states;
        this.publish = publish;
        this.interact = interact;
        this.generation = 0;
        this.serial = Promise.resolve();
        this.current = null;
        this.hasQueue = false;
        for (const name of [
            'playbackStateDidChange',
            'playbackDurationDidChange',
            'nowPlayingItemDidChange',
        ]) {
            music.addEventListener(name, () => this.sample());
        }
        music.addEventListener('playbackTimeDidChange', () => this.sample(true));
        music.addEventListener('drmUnsupported', () => this.fail('DRM'));
        music.addEventListener('mediaPlaybackError', (event) =>
            this.fail(requestFailure('playback', event).error),
        );
    }

    get active() {
        return this.current !== null;
    }

    get paused() {
        return this.active && !this.current.requested && this.music.isPlaying !== true;
    }

    // 先作废旧代，再串行触发 SDK 的异步调用。清队只影响未来项，须单独停止当前音频。
    run(command) {
        const change = command.op === 'playback' || command.args[0] === 'stop';
        if (change) {
            if (command.generation < this.generation) {
                return Promise.reject(new Error('CANCELLED'));
            }
            // 旧 SDK 调用可能永不返回。停止和换曲必须立即抢占，普通控制仍按代串行。
            this.interrupt?.();
            this.serial = Promise.resolve();
            this.generation = command.generation;
            this.current = null;
            this.interact.cancel(true);
        }
        let mayStart = command.args[0] === 'resume';
        const execute = async () => {
            this.check(command.generation);
            if (change && this.hasQueue) {
                const failure = await this.stop(command.generation);
                this.check(command.generation);
                if (failure) throw failure;
                await this.music.clearQueue();
                this.check(command.generation);
                this.hasQueue = false;
            }
            if (command.op === 'playback') {
                mayStart = true;
                return this.load(command);
            }
            return this.control(command);
        };
        const pending = this.serial.then(() => {
            this.check(command.generation);
            const cancelled = new Promise((_, reject) => {
                this.interrupt = () => reject(new Error('CANCELLED'));
            });
            return Promise.race([execute(), cancelled]);
        });
        this.serial = pending.catch(async (error) => {
            if (mayStart && command.generation === this.generation && this.hasQueue) {
                this.current = null;
                await this.stop(command.generation, requestFailure(command.op, error).error);
            }
        });
        return pending;
    }

    // 清空界面状态无法证明旧音频已经停止。拒绝或超时均让原生宿主退出。
    async stop(generation, reason) {
        let timer;
        try {
            const timeout = new Promise((_, reject) => {
                timer = setTimeout(() => reject(new Error('TIMEOUT')), 1500);
            });
            await Promise.race([this.music.stop(), timeout]);
        } catch (error) {
            if (generation === this.generation) {
                const failure = error?.message === 'TIMEOUT' ? 'STOP_TIMEOUT' : 'STOP_FAILED';
                this.publish({ event: 'fatal', error: reason || failure });
            }
            return error || new Error('PLAYBACK');
        } finally {
            clearTimeout(timer);
        }
    }

    check(generation) {
        if (generation !== this.generation) {
            throw new Error('CANCELLED');
        }
    }

    async load({ generation, args }) {
        const [id, position, paused, volume] = args;
        if (!this.music.isAuthorized) {
            throw new Error('AUTH');
        }
        if (typeof id !== 'string' || !/^\d{1,24}$/.test(id)) {
            throw new Error('NO_CATALOG');
        }
        this.hasQueue = true;
        const queue = await this.music.setQueue({ songs: [id], startPlaying: false });
        this.check(generation);
        if (queue?.items?.length !== 1 || catalogId(queue.items[0]) !== id) {
            throw new Error('UNAVAILABLE');
        }
        if (!this.music.isAuthorized) {
            throw new Error('AUTH');
        }
        this.music.volume = clamp(volume);
        this.current = { id, generation, seq: 0, requested: !paused, started: false, last: 0 };
        if (!paused) {
            await this.play(generation);
        }
        if (position > 0 && Number.isFinite(position)) {
            await this.music.seekToTime(position / 1000);
            this.check(generation);
        }
        this.sample();
        return true;
    }

    async play(generation) {
        if (!this.music.isAuthorized) {
            throw new Error('AUTH');
        }
        try {
            await this.music.play();
        } catch (error) {
            this.check(generation);
            if (errorCode(error) !== 'USER_INTERACTION_REQUIRED' && !this.interact.requiresGesture?.(error)) {
                throw error;
            }
            await this.interact.ask('play', () => {
                this.check(generation);
                if (!this.music.isAuthorized) {
                    throw new Error('AUTH');
                }
                return this.music.play();
            });
        }
        this.check(generation);
    }

    async control({ generation, args }) {
        const [name, value] = args;
        if (name === 'volume') {
            this.music.volume = clamp(value);
        } else if (name === 'stop' || !this.active) {
            return true;
        } else if (name === 'pause') {
            this.current.requested = false;
            await this.music.pause();
        } else if (name === 'resume') {
            this.current.requested = true;
            await this.play(generation);
        } else if (name === 'seek' && Number.isFinite(value)) {
            await this.music.seekToTime(Math.max(0, value) / 1000);
        } else {
            throw new Error('UNSUPPORTED');
        }
        this.check(generation);
        this.sample();
        return true;
    }

    sample(tick = false, error = '') {
        const current = this.current;
        if (!current || (tick && Date.now() - current.last < 240)) {
            return;
        }
        const music = this.music;
        const is = (name) => this.states[name] !== undefined && music.playbackState === this.states[name];
        const actual = catalogId(music.nowPlayingItem);
        if (actual && actual !== current.id && !error) {
            this.fail('UNAVAILABLE');
            return;
        }
        current.last = Date.now();
        const playing = !error && music.isPlaying === true;
        current.started ||= playing;
        const ended = current.started && !error && (is('ended') || is('completed'));
        const duration = ms(music.currentPlaybackDuration);
        const state = {
            playing: !ended && playing,
            requested: !ended && !error && current.requested,
            buffering: !ended && !error && ['loading', 'seeking', 'waiting', 'stalled'].some(is),
            seekable: !error && !ended && duration > 0,
            position: ms(music.currentPlaybackTime),
            duration,
            volume: clamp(music.volume),
            ended,
            error,
        };
        if (ended || error) {
            this.current = null;
        }
        this.publish({ event: 'state', generation: current.generation, seq: ++current.seq, state });
    }

    fail(code) {
        if (this.active) {
            this.sample(false, code);
            void this.stop(this.generation, code);
        }
    }
}
