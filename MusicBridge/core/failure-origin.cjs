'use strict';

// 跨进程只传受控层名与匹配诊断格式的原因；原始异常只在本进程用于分类。
const LAYERS = Object.freeze(['upstream', 'plugin', 'provider', 'bridge', 'host', 'unknown']);
const LAYER_SET = new Set(LAYERS);
const REASON = /^[a-z.-]{1,80}$/;
// 通过全局 Symbol 共享 WeakMap，避免 esbuild 打包 worker 后与外部 SDK 模块各自持有独立 WeakMap。
const ORIGINS_SYMBOL = Symbol.for('rhine.failureOrigins');
const origins = globalThis[ORIGINS_SYMBOL] || (globalThis[ORIGINS_SYMBOL] = new WeakMap());

const TRANSPORT_REASONS = new Map([
    ['ETIMEDOUT', 'network.timeout'],
    ['ESOCKETTIMEDOUT', 'network.timeout'],
    ['UND_ERR_CONNECT_TIMEOUT', 'network.timeout'],
    ['UND_ERR_HEADERS_TIMEOUT', 'network.timeout'],
    ['UND_ERR_BODY_TIMEOUT', 'network.timeout'],
    ['ENOTFOUND', 'network.dns-failure'],
    ['EAI_AGAIN', 'network.dns-failure'],
    ['ECONNRESET', 'network.connection-reset'],
    ['ECONNREFUSED', 'network.connection-refused'],
    ['ECONNABORTED', 'network.aborted'],
    ['ENETDOWN', 'network.unavailable'],
    ['ENETUNREACH', 'network.unavailable'],
    ['EHOSTUNREACH', 'network.unavailable'],
    ['UND_ERR_SOCKET', 'network.socket-error'],
    ['ERR_NETWORK', 'network.interrupted'],
]);

function validLayer(layer) {
    return typeof layer === 'string' && LAYER_SET.has(layer);
}

const RESERVED_REASONS = new Set([
    'provider.error',
    'plugin.error',
    'bridge.error',
    'host.error',
    'upstream.error',
    'provider_request_failed',
    'provider_unknown',
]);

function validReason(reason) {
    return typeof reason === 'string' && REASON.test(reason) && !RESERVED_REASONS.has(reason);
}

/** 在产生错误的边界打标；同一异常只保留第一次（最靠近根因）的归因。 */
function markFailure(error, layer, reason) {
    if ((typeof error !== 'object' || error === null) && typeof error !== 'function') {
        return error;
    }
    if (validLayer(layer) && validReason(reason) && !origins.has(error)) {
        origins.set(error, Object.freeze({ layer, reason }));
    }
    return error;
}

function originOf(error) {
    if (!error || (typeof error !== 'object' && typeof error !== 'function')) {
        return null;
    }
    const entry = origins.get(error);
    if (!entry || !validLayer(entry.layer) || !validReason(entry.reason)) {
        return null;
    }
    return entry;
}

function transportReason(error) {
    if (!error || typeof error !== 'object') {
        return null;
    }
    if (error.name === 'AbortError' || error.name === 'TimeoutError') {
        return 'network.timeout';
    }
    for (const code of [error.code, error.cause?.code]) {
        if (TRANSPORT_REASONS.has(code)) {
            return TRANSPORT_REASONS.get(code);
        }
    }
    return null;
}

module.exports = { LAYERS, validLayer, validReason, markFailure, originOf, transportReason };
