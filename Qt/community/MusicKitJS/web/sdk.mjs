// The adapter uses only public MusicKit JS v3 APIs. It never exports either token.
export const sdkUrl = 'https://js-cdn.music.apple.com/musickit/v3/musickit.js';
export const tokenEndpoint = 'https://musickit.mikequ.top/api/musickit/token';

export const errors = {
    SDK_LOAD: '无法加载 Apple 官方脚本，请检查网络后重试。',
    SDK_TIMEOUT: '没有收到 musickitloaded 事件，请检查网络后重置页面。',
    CSP: '页面的内容安全策略拦截了资源。请保留脱敏诊断，核对被拦截的资源类型。',
    TOKEN_FORMAT: '请使用 MusicKit 的 ES256 开发者令牌。不要粘贴私钥。',
    TOKEN_TIME: '令牌已过期、尚未生效或有效期过长。请核对本机时间并重新签发。',
    TOKEN_ORIGIN: '令牌的 origin 与本页不符，请按本页来源重新签发。',
    EDGE_NETWORK: '无法连接签发服务。请检查网络、HTTPS 证书和跨域配置，然后重试。',
    EDGE_DENIED: '签发服务拒绝了请求，请检查页面来源和站点访问规则。',
    EDGE_ROUTE: '没有找到签发接口，请检查 EdgeOne 部署路径。',
    EDGE_HTTPS: '云函数未确认外部 HTTPS。请检查 EdgeOne 的协议转发和云函数上下文。',
    EDGE_QUERY: '签发接口收到了查询参数，请检查 EdgeOne 地址重写规则。',
    EDGE_CONFIG: '签发服务暂不可用，请检查 EdgeOne 环境变量和部署状态。',
    EDGE_KEY: '签发服务无法导入密钥。请检查服务端的单行私钥是否完整、是否属于 Media Services。',
    EDGE_SIGNING: '签发服务未能生成签名。请检查部署版本及云函数运行环境。',
    EDGE_RESPONSE: '签发服务返回的格式或有效期不符合约定，请检查接口配置。',
    EDGE_TIMEOUT: '连接签发服务超时，请稍后重试。',
    UNAUTHORIZED_ERROR: '开发者令牌被拒绝，请检查团队、密钥、来源和有效期。',
    CONFIGURATION_ERROR: '初始化失败，请核对开发者令牌和网络。',
    TOKEN_EXPIRED: '用户授权已过期，请重新授权。',
    AUTHORIZATION_ERROR: '授权未完成，请重试或在浏览器中对照。',
    STOREFRONT_CHANGED: '商店地区已更新，请重新搜索或读取资料库。',
    ACCESS_DENIED: '没有权限。请分别检查账号授权、订阅和资料库访问。',
    SUBSCRIPTION_ERROR: '请确认 Apple Music 订阅有效。',
    USER_INTERACTION_REQUIRED: '需要在页面内操作，请点击播放。',
    NO_QUEUE: '播放器没有返回可播队列，请检查宿主能力和曲目可用性。',
    FILTERED: '所选歌曲被播放器过滤，已阻止自动改播其他歌曲。',
    DRM: '当前宿主无法播放受保护内容。请在同一台 Mac 的浏览器中对照。',
    MEDIA_PLAYBACK: '媒体播放失败，请检查授权、网络与输出设备。',
    CONTENT_UNAVAILABLE: '该曲目在当前商店地区不可用，请换一首。',
    CONTENT_EQUIVALENT: '当前地区有其他版本，请重新搜索并自行选择。',
    CONTENT_RESTRICTED: '该曲目受内容访问限制。',
    CONTENT_UNSUPPORTED: '当前播放器不支持此内容。',
    AGE_VERIFICATION: '当前内容要求 Apple 账号完成年龄验证。',
    UNSUPPORTED_ERROR: '宿主不支持此操作，请在浏览器中对照。',
    INVALID_ARGUMENTS: 'SDK 未接受请求参数，请核对当前操作。',
    MEDIA_DESCRIPTOR: '播放器拒绝了当前媒体描述，请重新选择歌曲。',
    NOT_FOUND: '没有找到对应资源。',
    DEVICE_LIMIT: '已达到设备限制，请在 Apple 账号中确认。',
    STREAM_UPSELL: '播放会话可能冲突，请检查其他正在播放的设备。',
    QUOTA_EXCEEDED: '请求过于频繁，请稍后重试。',
    NETWORK_ERROR: '网络请求失败，请检查连接后重试。',
    REQUEST_ERROR: '请求失败，请检查网络和访问权限。',
    SERVICE_UNAVAILABLE: '暂时无法连接 Apple Music 服务。',
    SERVER_ERROR: 'Apple Music 服务暂时出错，请稍后重试。',
    INTERNAL_ERROR: 'Apple Music 接口内部出错，请稍后重试。',
    PARSE_ERROR: '无法解析 Apple Music 响应。',
    INVALID_RESPONSE: 'Apple 返回的内容格式与预期不符，请查看诊断。',
    TIMEOUT: '操作超时。为防止迟到的结果影响下一轮，请重置会话。',
    UNKNOWN: '操作未成功。请检查连接并在浏览器中对照。',
};

const protection = [
    'MEDIA_KEY',
    'MEDIA_LICENSE',
    'MEDIA_SESSION',
    'MEDIA_CERTIFICATE',
    'OUTPUT_RESTRICTED',
    'PLAYREADY_CBC_ENCRYPTION_ERROR',
    'WIDEVINE_CDM_EXPIRED',
];

export function errorCode(error) {
    // Never print an exception, request URL, response body, JWT or account data.
    const cause = error?.error ?? error;
    for (const code of [cause?.errorCode, cause?.code, cause?.name, cause?.message, cause]) {
        if (typeof code === 'string' && (Object.hasOwn(errors, code) || protection.includes(code))) {
            return code;
        }
    }
    const status = Number(cause?.response?.status ?? cause?.status ?? cause?.statusCode);
    if (status === 401) {
        return 'UNAUTHORIZED_ERROR';
    }
    if (status === 403) {
        return 'ACCESS_DENIED';
    }
    if (status === 429) {
        return 'QUOTA_EXCEEDED';
    }
    if (cause?.name === 'NotAllowedError') {
        return 'USER_INTERACTION_REQUIRED';
    }
    return 'UNKNOWN';
}

export function errorText(code) {
    return protection.includes(code) ? errors.DRM : (errors[code] ?? errors.UNKNOWN);
}

// Local typo and time checks only. MusicKit validates the signature.
export function checkToken(raw, origin, now = Date.now() / 1000) {
    const parts = raw.trim().split('.');
    const decode = (part) => JSON.parse(atob(part.replaceAll('-', '+').replaceAll('_', '/')));
    let header;
    let claims;
    try {
        if (parts.length !== 3 || !parts.every((part) => /^[\w-]+$/.test(part))) {
            throw new Error();
        }
        header = decode(parts[0]);
        claims = decode(parts[1]);
    } catch {
        throw new Error('TOKEN_FORMAT');
    }
    if (
        header?.alg !== 'ES256' ||
        !header.kid ||
        !claims?.iss ||
        !Number.isFinite(claims.exp) ||
        !Number.isFinite(claims.iat)
    ) {
        throw new Error('TOKEN_FORMAT');
    }
    if (
        claims.exp <= now ||
        claims.iat > now + 60 ||
        claims.exp <= claims.iat ||
        claims.exp > now + 15777000
    ) {
        throw new Error('TOKEN_TIME');
    }
    if (claims.origin !== undefined && (!Array.isArray(claims.origin) || !claims.origin.includes(origin))) {
        throw new Error('TOKEN_ORIGIN');
    }
    return claims;
}

// No user data, cookies, custom headers or redirect to another host. WebKit
// supplies the actual Origin. Only Apple validates the JWT signature.
export async function fetchDeveloperToken(origin, signal, send = fetch) {
    let response;
    try {
        response = await send(tokenEndpoint, {
            method: 'POST',
            mode: 'cors',
            // 旧签发服务忽略 Accept，新服务据此选择三天策略。空 POST 不包含任何账号信息。
            headers: { Accept: 'application/vnd.rhine.musickit.v6+json, application/json' },
            credentials: 'omit',
            referrerPolicy: 'no-referrer',
            redirect: 'error',
            cache: 'no-store',
            signal,
        });
    } catch {
        signal.throwIfAborted();
        throw new Error('EDGE_NETWORK');
    }
    signal.throwIfAborted();
    if (response.status === 401 || response.status === 403) {
        throw new Error('EDGE_DENIED');
    }
    if (response.status === 404) {
        const detail = await response.json().catch(() => null);
        signal.throwIfAborted();
        if (detail?.error === 'https_required' || detail?.error === 'untrusted_proxy') {
            throw new Error('EDGE_HTTPS');
        }
        if (detail?.error === 'query_not_allowed') {
            throw new Error('EDGE_QUERY');
        }
        throw new Error('EDGE_ROUTE');
    }
    if (response.status === 405) {
        throw new Error('EDGE_ROUTE');
    }
    if (response.status === 429) {
        throw new Error('QUOTA_EXCEEDED');
    }
    if (response.status >= 500) {
        // Match only known server codes. Never include arbitrary upstream text in diagnostics.
        const detail = await response.json().catch(() => null);
        signal.throwIfAborted();
        if (detail?.error === 'key_import') {
            throw new Error('EDGE_KEY');
        }
        if (detail?.error === 'signing_unavailable') {
            throw new Error('EDGE_SIGNING');
        }
        throw new Error('EDGE_CONFIG');
    }
    if (response.status !== 200 || !/^application\/json(?:;|$)/i.test(response.headers.get('content-type'))) {
        throw new Error('EDGE_RESPONSE');
    }
    let payload;
    try {
        payload = await response.json();
    } catch {
        signal.throwIfAborted();
        throw new Error('EDGE_RESPONSE');
    }
    signal.throwIfAborted();
    const credentials = developerCredentials(payload?.developerToken, origin);
    if (payload?.expiresAt !== credentials.expiresAt) {
        throw new Error('EDGE_RESPONSE');
    }
    return credentials;
}

export function developerCredentials(token, origin) {
    if (typeof token !== 'string' || token.length > 4096) {
        throw new Error('EDGE_RESPONSE');
    }
    const claims = checkToken(token, origin);
    if (claims.origin?.length !== 1) {
        throw new Error('TOKEN_ORIGIN');
    }
    if (
        !Number.isSafeInteger(claims.exp) ||
        !Number.isSafeInteger(claims.iat) ||
        claims.exp - claims.iat > 3 * 24 * 3600 ||
        claims.exp <= Date.now() / 1000 + 300
    ) {
        throw new Error('EDGE_RESPONSE');
    }
    return { token, expiresAt: claims.exp };
}

export function loadSdk() {
    if (window.MusicKit?.configure) {
        return Promise.resolve(window.MusicKit);
    }
    return new Promise((resolve, reject) => {
        const script = document.createElement('script');
        const finish = (code) => {
            clearTimeout(timer);
            document.removeEventListener('musickitloaded', loaded);
            script.onerror = null;
            if (code) {
                script.remove();
                reject(new Error(code));
            } else {
                resolve(window.MusicKit);
            }
        };
        const loaded = () => finish(window.MusicKit?.configure ? '' : 'SDK_LOAD');
        const timer = setTimeout(() => finish('SDK_TIMEOUT'), 20000);
        document.addEventListener('musickitloaded', loaded);
        script.onerror = () => finish('SDK_LOAD');
        script.async = true;
        script.src = sdkUrl;
        document.head.append(script);
    });
}

export function catalogId(item) {
    const params = item?.attributes?.playParams;
    const id =
        item?.relationships?.catalog?.data?.[0]?.id ||
        params?.catalogId ||
        (item?.type === 'library-songs' ? '' : (item?.id ?? params?.id));
    return /^\d{1,24}$/.test(String(id)) ? String(id) : '';
}

export function seconds(value) {
    return typeof value === 'number' && Number.isFinite(value) ? Math.max(0, value) : 0;
}
