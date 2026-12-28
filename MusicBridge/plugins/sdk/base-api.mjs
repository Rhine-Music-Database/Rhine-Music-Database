import { safeLoginDetails } from './failure.mjs';

const VALID_REASON = /^[a-z.-]{1,80}$/;
const RESERVED_REASONS = new Set([
    'provider.error',
    'plugin.error',
    'bridge.error',
    'host.error',
    'upstream.error',
    'provider_request_failed',
    'provider_unknown',
]);
const ORIGINS_SYMBOL = Symbol.for('rhine.failureOrigins');

function validReason(reason) {
    return typeof reason === 'string' && VALID_REASON.test(reason) && !RESERVED_REASONS.has(reason);
}

function canonicalUpstreamReason(body) {
    if (body.authExpired || body.code === 401 || body.code === 403) {
        return 'auth.expired';
    }
    if ([405, 429, 509].includes(body.code)) {
        return 'rate.limited';
    }
    if (body.code >= 500) {
        return 'upstream.server-error';
    }
    return 'upstream.http-error';
}

function markUpstreamFailure(error, reason) {
    if (!validReason(reason)) {
        return error;
    }
    error.failureReason = reason;
    const origins = globalThis[ORIGINS_SYMBOL] || (globalThis[ORIGINS_SYMBOL] = new WeakMap());
    if (!origins.has(error)) {
        origins.set(error, Object.freeze({ layer: 'upstream', reason }));
    }
    return error;
}

/**
 * 插件共用的 Host 请求适配。
 *
 * P1 先复用现有 callback 风格 Host API：request(route, params, callback)
 * 返回 JSON 字符串 {body, cookies, _epoch, _credentialKey}。
 * P3 的 credential v2 会替换这一层的凭据切片。
 */
export class BaseAPI {
    constructor(host, provider, label = provider) {
        this.host = host;
        this.provider = provider;
        this.label = label;
    }

    delay(milliseconds) {
        return new Promise((resolve) => this.host.delay(milliseconds, resolve));
    }

    request(route, values = {}, allow = [200], valid = () => true) {
        return new Promise((resolve, reject) =>
            this.host.request(route, values, (raw, error) => {
                if (error) {
                    reject(new Error(error));
                    return;
                }
                if (!valid()) {
                    reject(new Error('Stale operation'));
                    return;
                }
                let response;
                try {
                    response = JSON.parse(raw);
                } catch {
                    reject(new Error('元数据格式无效'));
                    return;
                }
                const body = response.body;
                if (!body || typeof body !== 'object') {
                    reject(new Error('元数据格式无效'));
                    return;
                }
                if (body.code !== undefined && !allow.includes(body.code)) {
                    const failure = new Error(
                        this.label + '返回 ' + body.code + '：' + (body.message ?? body.msg ?? '请稍后重试'),
                    );
                    failure.code = body.code;
                    const details = safeLoginDetails(body);
                    Object.assign(failure, details);
                    const supplied = [details.failureReason, details.errorKey, details.upstreamErrorKey].find(
                        (value) => validReason(value),
                    );
                    reject(markUpstreamFailure(failure, supplied || canonicalUpstreamReason(body)));
                    return;
                }
                this.host.acceptCookies(
                    JSON.stringify(response.cookies || []),
                    response._epoch,
                    response._credentialKey || '',
                );
                resolve(body);
            }),
        );
    }
}
