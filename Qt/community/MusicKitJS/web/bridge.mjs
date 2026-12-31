import { fetchDeveloperToken, loadSdk } from './sdk.mjs';
import { query } from './catalog.mjs';
import { problem, WebPlayer } from './player.mjs';

const send = (message) => window.webkit.messageHandlers.rhineMusic.postMessage({ v: 1, ...message });
const button = document.querySelector('#confirm');
let sdk;
let session;
let player;
let prompt;
let pending = 0;
let refreshAt = 0;
let renewal;
let connected = false;
let cancelAuthorization;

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
    cancel() {
        finish(new Error('CANCELLED'));
    },
    ask(kind, work) {
        if (kind !== 'play' || prompt || cancelAuthorization) {
            throw new Error('CANCELLED');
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

function planRenewal() {
    clearTimeout(renewal);
    if (!refreshAt || pending || prompt || player?.active) {
        return;
    }
    renewal = setTimeout(
        async () => {
            if (pending || player?.active || prompt) {
                return;
            }
            // 宿主重新装入同一份包内 HTML，不向回环端口发送导航或播放请求。
            if (!(await send({ event: 'renew' }))) {
                planRenewal();
            }
        },
        Math.max(1000, refreshAt - Date.now()),
    );
}

function publish(event) {
    // 连续播放时下一首可能早于空闲定时器到达，在曲目结束这一帧通知宿主先排队。
    if (event.state?.ended && !pending && !prompt && refreshAt && Date.now() >= refreshAt) {
        event.renew = true;
    }
    void send(event);
    planRenewal();
}

async function connect() {
    const signal = AbortSignal.timeout(18000);
    const [kit, credentials] = await Promise.all([loadSdk(), fetchDeveloperToken(location.origin, signal)]);
    const configured = await kit.configure({
        developerToken: credentials.token,
        app: { name: 'Rhine Community', build: '1' },
    });
    const music = configured ?? kit.getInstance();
    if (!music) {
        throw new Error('CONFIGURATION_ERROR');
    }
    refreshAt = credentials.expiresAt * 1000 - 300000;
    connected = Boolean(music.isAuthorized);
    player = new WebPlayer(music, kit.PlaybackStates, publish, interact);
    music.addEventListener('authorizationStatusDidChange', () => {
        if (connected && !music.isAuthorized) {
            connected = false;
            player.fail('AUTH');
            publish({ event: 'revoked' });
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
    if (!music.isAuthorized || region?.type !== 'storefronts' || !region.id) {
        throw new Error('AUTH');
    }
    connected = true;
    return { authorized: true };
}

async function dispatch(command) {
    session ??= connect().catch((error) => {
        session = undefined;
        throw error;
    });
    sdk = await session;
    switch (command.op) {
        case 'loginBegin':
            if (!sdk.isAuthorized) {
                await authorize(sdk);
            }
            // 仅确认授权。随后由莱茵独立核验账号，输入验证码的耗时不计入个人接口超时。
            return { authorized: true };
        case 'account':
            return account(sdk, AbortSignal.timeout(25000));
        case 'logout':
            connected = false;
            interact.cancel();
            await sdk.unauthorize();
            return true;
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
            const code = problem(error);
            if (code === 'DEVELOPER') {
                // 不重发当前请求，特别是写操作。空闲后重新配置，再接受下次请求。
                refreshAt = Date.now();
            }
            if (code === 'AUTH' && connected) {
                connected = false;
                player?.fail('AUTH');
                publish({ event: 'revoked' });
            }
            return { error: code };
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
