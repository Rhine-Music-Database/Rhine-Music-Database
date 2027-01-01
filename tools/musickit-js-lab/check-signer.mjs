// Explicit live check. Runs alongside an authorized Mac window without touching its session.
import { setTimeout as delay } from 'node:timers/promises';
import { checkIngress } from './check-ingress.mjs';
import { origin } from './token.mjs';
import { checkToken, fetchDeveloperToken, tokenEndpoint } from './web/kit.mjs';

const requestOptions = { credentials: 'omit', cache: 'no-store', redirect: 'error' };
const timeout = () => AbortSignal.timeout(15000);
let stage = '公网 HTTPS 跳转';

function verifyHeaders(response, status) {
    const headers = response.headers;
    if (
        response.status !== status ||
        headers.get('X-Rhine-Signer') !== 'node-v6' ||
        headers.get('Access-Control-Allow-Origin') !== origin ||
        headers.has('Access-Control-Allow-Credentials') ||
        !headers.get('Cache-Control')?.includes('no-store')
    ) {
        throw new Error('SIGNER_RESPONSE');
    }
}

async function issueAndVerify(round) {
    stage = '第 ' + round + ' 次签发';
    const { token, expiresAt } = await fetchDeveloperToken(origin, timeout(), async (url, options) => {
        const response = await fetch(url, { ...options, headers: { ...options.headers, Origin: origin } });
        verifyHeaders(response, 200);
        return response;
    });
    const claims = checkToken(token, origin);
    if (expiresAt - claims.iat !== 3 * 24 * 3600) {
        throw new Error('TOKEN_LIFETIME');
    }
    stage = '第 ' + round + ' 次 Apple 验签';
    const response = await fetch('https://api.music.apple.com/v1/test', {
        ...requestOptions,
        headers: { Origin: origin, Authorization: 'Bearer ' + token },
        signal: timeout(),
    });
    await response.body?.cancel();
    if (response.status !== 200) {
        throw new Error('APPLE_RESPONSE');
    }
    console.log('第 ' + round + ' 次签发与 Apple 验签通过，有效期 72 小时。');
    return { token, expiresAt, issuer: claims.iss };
}

try {
    await checkIngress();
    stage = '跨域预检';
    const preflight = await fetch(tokenEndpoint, {
        ...requestOptions,
        method: 'OPTIONS',
        headers: { Origin: origin, 'Access-Control-Request-Method': 'POST' },
        signal: timeout(),
    });
    verifyHeaders(preflight, 204);
    if (preflight.headers.get('Access-Control-Allow-Methods') !== 'POST') {
        throw new Error('PREFLIGHT_METHOD');
    }
    console.log('HTTPS 强制跳转、node-v6 版本及跨域预检通过。');
    const first = await issueAndVerify(1);
    await delay(1100); // The signer uses whole Unix seconds.
    const second = await issueAndVerify(2);
    stage = '两次签发结果比对';
    if (
        first.token === second.token ||
        first.issuer !== second.issuer ||
        first.expiresAt >= second.expiresAt
    ) {
        throw new Error('ROTATION');
    }
    console.log('同一签发方已签发不同的令牌，到期时间已延后。未使用用户授权。');
} catch {
    // Never print an exception, request headers or server response.
    console.error(stage + '未通过。请按 EDGEONE.md 排查。');
    process.exitCode = 1;
}
