// Validate the public TLS boundary separately from Node's internal forwarding URL.
// Never send credentials, an Origin header or a developer token over HTTP.
import { pathToFileURL } from 'node:url';
import { tokenEndpoint } from './web/kit.mjs';

export async function checkIngress(send = fetch) {
    const url = new URL(tokenEndpoint);
    if (url.protocol !== 'https:') {
        throw new Error('INVALID_SIGNER_URL');
    }
    url.protocol = 'http:';
    for (const method of ['OPTIONS', 'POST']) {
        const response = await send(url.href, {
            method,
            credentials: 'omit',
            redirect: 'manual',
            cache: 'no-store',
            signal: AbortSignal.timeout(10000),
        });
        await response.body?.cancel();
        if (
            ![301, 302, 307, 308].includes(response.status) ||
            response.headers.get('location') !== tokenEndpoint
        ) {
            throw new Error('HTTPS_REDIRECT_REQUIRED');
        }
    }
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
    try {
        await checkIngress();
        console.log('EdgeOne 已将签发路径的 HTTP 预检和 POST 重定向至原域名的 HTTPS 地址。');
    } catch (error) {
        console.error(
            error.message === 'HTTPS_REDIRECT_REQUIRED'
                ? '签发路径尚未强制 HTTPS，请在 EdgeOne 域名设置中开启并等待配置生效。'
                : '无法核对签发路径，请检查网络和服务域名。',
        );
        process.exitCode = 1;
    }
}
