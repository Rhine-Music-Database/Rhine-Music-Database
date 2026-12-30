'use strict';

const {
    validLayer,
    validReason,
    originOf,
    transportReason,
} = require('./failure-origin.cjs');

// 插件边界的结构化错误；errorKey 只允许小写字母、点和短横线，可安全进入 Qt 诊断。
const ERROR_KEY = /^[a-z.-]{1,80}$/;
const TRANSIENT_NETWORK_ERRORS = new Set([
    'ECONNREFUSED',
    'ECONNRESET',
    'EAI_AGAIN',
    'ENETDOWN',
    'ENETUNREACH',
    'ENOTFOUND',
    'EHOSTUNREACH',
    'ETIMEDOUT',
    'ECONNABORTED',
    'UND_ERR_CONNECT_TIMEOUT',
    'UND_ERR_SOCKET',
]);

class PluginError extends Error {
    constructor(code, errorKey, message) {
        super(message);
        this.name = 'PluginError';
        this.code = code;
        this.errorKey = errorKey;
    }
}

/** 只复制插件 Error 上可直接展示的诊断字段，避免认证记录或原始响应外泄。 */
function safeDetails(source) {
    const result = {};
    if (!source || typeof source !== 'object') {
        return result;
    }
    for (const key of ['failureStage', 'failureReason', 'errorKey', 'upstreamErrorKey']) {
        if (typeof source[key] === 'string' && ERROR_KEY.test(source[key])) {
            result[key] = source[key];
        }
    }
    if (validLayer(source.failureLayer)) {
        result.failureLayer = source.failureLayer;
    }
    for (const key of [
        'retryAfterMs',
        'upstreamHttpStatus',
        'upstreamCode',
        'upstreamGlobalCode',
        'upstreamSubCode',
    ]) {
        if (typeof source[key] === 'number' && Number.isFinite(source[key])) {
            result[key] = source[key];
        }
    }
    for (const key of ['authExpired', 'retryable', 'writeAttempted']) {
        if (typeof source[key] === 'boolean') {
            result[key] = source[key];
        }
    }
    if (source.verification === 'unconfirmed') {
        result.verification = 'unconfirmed';
    }
    for (const key of ['lastFailure', 'primaryFailure']) {
        if (source[key] && typeof source[key] === 'object') {
            const nested = safeDetails(source[key]);
            if (Object.keys(nested).length) {
                result[key] = nested;
            }
        }
    }
    return result;
}

function errorBody(error, fallbackMessage = '插件请求失败', fallbackLayer = 'plugin') {
    const failure = error?.body && typeof error.body === 'object' ? error.body : {};
    const safeFailure = safeDetails(failure);
    const safe = safeDetails(error);
    let code = 503;
    if (typeof failure.code === 'number') {
        code = failure.code;
    } else if (typeof error?.code === 'number') {
        code = error.code;
    }
    const body = {
        ...failure,
        ...safe,
        code,
        message: failure.message || error?.message || fallbackMessage,
    };
    for (const key of ['failureReason', 'errorKey', 'upstreamErrorKey']) {
        if (body[key] !== undefined && (typeof body[key] !== 'string' || !ERROR_KEY.test(body[key]))) {
            delete body[key];
        }
    }
    // errorKey 保留旧恢复逻辑（含 Win 合成值）；failureReason 单独保留更具体的原因。
    if (error?.code === 'ECONNRESET' || error?.cause?.code === 'ECONNRESET') {
        body.errorKey ||= 'network.connection-reset';
    }
    if (
        process.platform === 'win32' &&
        body.retryable === undefined &&
        (TRANSIENT_NETWORK_ERRORS.has(error?.code) || TRANSIENT_NETWORK_ERRORS.has(error?.cause?.code))
    ) {
        body.retryable = true;
        body.errorKey ||= 'network.interrupted';
    }
    const origin = originOf(error);
    const suppliedReason = [
        safe.failureReason,
        safe.errorKey,
        safe.upstreamErrorKey,
        safeFailure.failureReason,
        safeFailure.errorKey,
        safeFailure.upstreamErrorKey,
    ].find((value) => validReason(value));
    const reason = origin?.reason || suppliedReason || transportReason(error) || 'unknown';
    const layer = origin?.layer || (validLayer(fallbackLayer) ? fallbackLayer : 'unknown');
    body.failureLayer = layer;
    body.failureReason = reason;
    // errorKey 与 retryable 独立保留，供旧恢复逻辑使用；最终原因由 failureReason 决定。
    return body;
}

function pluginMissing() {
    return errorBody(new PluginError(404, 'plugin.missing', '插件不可用'));
}

function routeUnknown() {
    return errorBody(new PluginError(404, 'route.unknown', '未知音乐路由'));
}

function routeInvalid() {
    return errorBody(new PluginError(400, 'route.invalid', '插件路由无效'));
}

function providerUnsupported(operation) {
    return errorBody(
        new PluginError(400, 'provider.unsupported', '插件不支持该接口：' + String(operation || '')),
    );
}

module.exports = {
    PluginError,
    errorBody,
    pluginMissing,
    providerUnsupported,
    routeInvalid,
    routeUnknown,
};
