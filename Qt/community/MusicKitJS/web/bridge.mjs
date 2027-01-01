import { developerCredentials, fetchDeveloperToken, loadSdk } from './sdk.mjs';
import { query } from './catalog.mjs';
import { requestFailure, WebPlayer } from './player.mjs';
import { connectWebView2 } from './webview2.mjs';

const send = window.chrome?.webview
    ? connectWebView2(window.chrome.webview)
    : (message) => window.webkit.messageHandlers.rhineMusic.postMessage({ v: 1, ...message });
const button = document.querySelector('#confirm');
let sdk;
let session;
let player;
let prompt;
let pending = 0;
let refreshAt = 0;
let renewal;
let connected = false;
let loggingOut = false;
let cancelAuthorization;
let revokeTimer;
const developerKey = 'rhine.musickit.developer.v1';

function forgetDeveloperToken() {
    try {
        window.localStorage.removeItem(developerKey);
    } catch {
        // 网站存储不可用时，仍可从签发服务建立内存会话。
    }
}

function rejectDeveloperToken() {
    forgetDeveloperToken();
    refreshAt = Date.now();
}

// 仅在当前 WebKit 档案中复用签发结果。用户令牌由 MusicKit 自己保存与恢复。
async function credentials(signal) {
    try {
        const cached = window.localStorage.getItem(developerKey);
        if (cached) {
            return developerCredentials(cached, location.origin);
        }
    } catch {
        forgetDeveloperToken();
    }
    const fresh = await fetchDeveloperToken(location.origin, signal);
    if (loggingOut) return fresh;
    try {
        window.localStorage.setItem(developerKey, fresh.token);
    } catch {
        // 不要求网站存储可写。
    }
    return fresh;
}

// 连接按钮已由莱茵处理。保留 Apple 官方窗口与原始 opener，关闭窗口也能结束未决的 SDK 调用。
async function authorize(music) {
    if (cancelAuthorization || prompt) {
        throw new Error('CANCELLED');
    }
    const closed = new Promise((_, reject) => {
        cancelAuthorization = () => reject(new Error('CANCELLED'));
    });
    try {
        await Promise.race([music.authorize(), closed]);
        if (!music.isAuthorized) {
            throw new Error('CANCELLED');
        }
    } finally {
        cancelAuthorization = undefined;
    }
}

function finish(error) {
    if (!prompt) {
        return;
    }
    const active = prompt;
    prompt = undefined;
    button.disabled = true;
    button.onclick = null;
    void send({ event: 'hide' });
    if (error) {
        active.reject(error);
    } else {
        active.resolve();
    }
}

const interact = {
    requiresGesture(error) {
        // Chromium 的播放拒绝可能包在 SDK 的 MEDIA_PLAYBACK 中。
        return (
            window.chrome?.webview &&
            [error, error?.error, error?.cause, error?.error?.cause].some(
                (cause) => cause?.name === 'NotAllowedError',
            )
        );
    },
    cancel() {
        finish(new Error('CANCELLED'));
    },
    ask(kind, work) {
        if (kind !== 'play' || prompt || cancelAuthorization) {
            throw new Error('CANCELLED');
        }
        if (window.chrome?.webview) {
            document.querySelector('[role="status"]').textContent = '请确认一次，之后可以在莱茵控制播放。';
        }
        button.textContent = '继续播放';
        button.disabled = false;
        void send({ event: 'show' });
        return new Promise((resolve, reject) => {
            const current = { resolve, reject };
            prompt = current;
            button.onclick = async () => {
                if (button.disabled || prompt !== current) {
                    return;
                }
                button.disabled = true;
                button.textContent = '正在播放…';
                try {
                    // 仅在系统要求播放手势时使用真实点击。
                    await work();
                    if (prompt === current) {
                        finish();
                    }
                } catch (error) {
                    if (prompt === current) {
                        finish(error);
                    }
                }
            };
        });
    },
};

function canRenew() {
    return !loggingOut && !pending && !prompt && (!player?.active || player.paused);
}

function planRenewal() {
    clearTimeout(renewal);
    if (!refreshAt || !canRenew()) {
        return;
    }
    renewal = setTimeout(
        async () => {
            if (!canRenew()) {
                return;
            }
            // 暂停项由 Qt 按原进度重新装载。只传播放代次，切歌后旧通知自动失效。
            const event = { event: 'renew' };
            if (player?.paused) {
                event.generation = player.generation;
            }
            if (!(await send(event))) {
                planRenewal();
            }
        },
        Math.max(1000, refreshAt - Date.now()),
    );
}

function publish(event) {
    if (event.state?.error === 'DEVELOPER') {
        rejectDeveloperToken();
    }
    // 连续播放时下一首可能早于空闲定时器到达，在曲目结束这一帧通知宿主先排队。
    if (event.state?.ended && !pending && !prompt && refreshAt && Date.now() >= refreshAt) {
        event.renew = true;
    }
    void send(event);
    planRenewal();
}

async function connect(restore) {
    const signal = AbortSignal.timeout(18000);
    const [kit, issued] = await Promise.all([loadSdk(), credentials(signal)]);
    const configured = await kit.configure({
        developerToken: issued.token,
        app: { name: 'Rhine Community', build: '1' },
    });
    const music = configured ?? kit.getInstance();
    if (!music) {
        throw new Error('CONFIGURATION_ERROR');
    }
    refreshAt = issued.expiresAt * 1000 - 300000;
    // 只等待已保存的档案初始化。恢复过程不能主动打开登录窗口。
    if (restore && !music.isAuthorized) {
        await new Promise((resolve) => setTimeout(resolve, 1200));
    }
    connected = Boolean(music.isAuthorized);
    player = new WebPlayer(music, kit.PlaybackStates, publish, interact);
    music.addEventListener('authorizationStatusDidChange', () => {
        clearTimeout(revokeTimer);
        if (connected && !music.isAuthorized) {
            // 状态切换和开发者令牌换新可能同时到达，稳定失去用户授权后才通知 Qt。
            revokeTimer = setTimeout(() => {
                if (!connected || music.isAuthorized || loggingOut) {
                    return;
                }
                connected = false;
                if (Date.now() >= refreshAt) {
                    // 唤醒时旧定时器可能还没触发。先在原档案换签，禁止误删用户授权。
                    planRenewal();
                } else {
                    player.fail('AUTH');
                    publish({ event: 'revoked' });
                }
            }, 1200);
        }
    });
    return music;
}

async function account(music, signal) {
    if (!music.isAuthorized) {
        throw new Error('AUTH');
    }
    const response = await music.api.music('/v1/me/storefront', {}, { fetchOptions: { signal } });
    const region = response?.data?.data?.[0];
    if (!music.isAuthorized) {
        throw new Error('AUTH');
    }
    if (region?.type !== 'storefronts' || typeof region.id !== 'string' || !region.id.trim()) {
        throw new Error('INVALID_RESPONSE');
    }
    connected = true;
    return { authorized: true };
}

async function dispatch(command) {
    if (command.op === 'logout') {
        loggingOut = true;
        connected = false;
        forgetDeveloperToken();
        clearTimeout(revokeTimer);
        clearTimeout(renewal);
        interact.cancel();
        cancelAuthorization?.();
        // stop 可能刚启动配置。只等同一次初始化，在宿主的五秒限时内留出清理网站数据的时间。
        let deadline;
        const disconnect = async () => {
            const music = sdk ?? (await session);
            if (music?.isAuthorized) await music.unauthorize();
        };
        try {
            await Promise.race([
                disconnect(),
                new Promise((resolve) => {
                    deadline = setTimeout(resolve, 3000);
                }),
            ]);
        } finally {
            clearTimeout(deadline);
            connected = false;
        }
        return true;
    }
    if (loggingOut) {
        throw new Error('CANCELLED');
    }
    session ??= connect(command.restore).catch((error) => {
        // 网络或脚本加载失败时允许重试，只有开发者令牌被拒绝才提前淘汰它。
        session = undefined;
        throw error;
    });
    sdk = await session;
    if (loggingOut && !(command.op === 'control' && command.args[0] === 'stop')) {
        throw new Error('CANCELLED');
    }
    switch (command.op) {
        case 'loginBegin':
            if (!sdk.isAuthorized) {
                await authorize(sdk);
            }
            // 仅确认授权。随后由莱茵独立核验账号，输入验证码的耗时不计入个人接口超时。
            return { authorized: true };
        case 'account':
            return account(sdk, AbortSignal.timeout(25000));
        case 'playback':
        case 'control':
            return player.run(command);
        default:
            return query(sdk, command.op, command.args, AbortSignal.timeout(25000));
    }
}

window.rhineMusic = Object.freeze({
    async execute(command) {
        pending++;
        try {
            return { value: await dispatch(command) };
        } catch (error) {
            const failure = requestFailure(command.op, error);
            const code = failure.error;
            if (code === 'DEVELOPER') {
                // 不重发当前请求，特别是写操作。空闲后重新配置，再接受下次请求。
                rejectDeveloperToken();
            }
            if (code === 'AUTH' && command.op === 'loginBegin') {
                return { error: 'CANCELLED' };
            }
            if (command.restore && error?.message === 'AUTH' && !sdk?.isAuthorized) {
                // 本地权限尚未恢复，不能当作 Apple 已明确拒绝用户令牌。
                if (!connected && command.op === 'account') {
                    // 某些初始化失败需要重新配置 SDK。仅在空闲时重载同一档案，保留有效签发结果。
                    refreshAt = Date.now();
                }
                return { error: 'SESSION' };
            }
            if (code === 'AUTH' && connected) {
                connected = false;
                player?.fail('AUTH');
                publish({ event: 'revoked' });
            }
            return failure;
        } finally {
            pending--;
            planRenewal();
        }
    },
    cancel() {
        interact.cancel();
    },
    popupClosed() {
        const cancel = cancelAuthorization;
        // Apple 可能先关闭窗口，稍后才通过 opener 提交结果。旧计时器不能取消下一轮登录。
        setTimeout(() => {
            if (cancel && cancel === cancelAuthorization && !sdk?.isAuthorized) {
                cancel();
            }
        }, 1500);
    },
});
document.querySelector('#cancel').onclick = () => window.rhineMusic.cancel();
document.onkeydown = (event) => {
    if (event.key === 'Escape') {
        event.preventDefault();
        window.rhineMusic.cancel();
    }
};
void send({ event: 'ready' });
