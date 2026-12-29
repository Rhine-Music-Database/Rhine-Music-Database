'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawn } = require('node:child_process');

const worker = path.join(__dirname, '..', 'MusicBridge', 'worker.cjs');
const { errorBody } = require('../MusicBridge/core/errors.cjs');
const { pathToFileURL } = require('node:url');
const safeReason = /^[a-z.-]{1,80}$/;

const pluginEntry = `module.exports = {
  create(host) {
    return {
      async dispatchNative(operation, args) {
        const mode = args[0];
        if (mode === 'valid') {
          const error = new Error('rate limited');
          error.errorKey = 'rate.limited';
          error.retryable = true;
          error.retryAfterMs = 1200;
          error.upstreamHttpStatus = 429;
          throw error;
        }
        if (mode === 'auth') {
          const error = new Error('sign in again');
          error.errorKey = 'auth.expired';
          error.retryable = false;
          throw error;
        }
        if (mode === 'missing') {
          throw new Error('https://user:password@example.invalid/?token=secret-message');
        }
        if (mode === 'invalid') {
          const error = new Error('raw upstream response: secret-body');
          error.errorKey = 'Not Allowed!';
          throw error;
        }
        if (mode === 'timeout') {
          const error = new Error('connect ETIMEDOUT 203.0.113.9');
          error.code = 'ETIMEDOUT';
          throw error;
        }
        if (mode === 'dns') {
          const error = new Error('getaddrinfo ENOTFOUND private.invalid');
          error.code = 'ENOTFOUND';
          throw error;
        }
        if (mode === 'reset') {
          const error = new Error('socket hang up');
          error.code = 'ECONNRESET';
          throw error;
        }
        if (mode === 'explicit-nonretryable') {
          const error = new Error('connect ETIMEDOUT but this call must not retry');
          error.code = 'ETIMEDOUT';
          error.retryable = false;
          throw error;
        }
        if (mode === 'unknown-with-recovery') {
          const error = new Error('temporary transport failure with an unknown detailed cause');
          error.code = 'ETIMEDOUT';
          error.failureReason = 'unknown';
          throw error;
        }
        if (mode === 'invalid-result') return { url: 42, token: 'secret-result' };
        return { url: 'https://example.invalid/audio', expiresAt: 123 };
      },
    };
  },
};`;

async function startWorker(t) {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rhine-playback-diagnostics-'));
    const plugins = path.join(root, 'playback-diagnostics');
    fs.mkdirSync(plugins);
    fs.writeFileSync(path.join(plugins, 'manifest.json'), JSON.stringify({
        schemaVersion: 2,
        apiVersion: '2.0',
        id: 'playback-diagnostics',
        version: '1.0.0',
        entry: { file: 'entry.cjs' },
        operations: { playback: true },
    }));
    fs.writeFileSync(path.join(plugins, 'entry.cjs'), pluginEntry);
    const child = spawn(process.execPath, [worker], {
        cwd: path.join(__dirname, '..'),
        env: { ...process.env, RHINE_USER_PLUGINS: root },
        stdio: ['pipe', 'pipe', 'pipe'],
    });
    let buffer = '';
    let stderr = '';
    const pending = new Map();
    child.stdout.on('data', (chunk) => {
        buffer += chunk;
        let newline;
        while ((newline = buffer.indexOf('\n')) >= 0) {
            const line = buffer.slice(0, newline);
            buffer = buffer.slice(newline + 1);
            if (line) {
                const parsed = JSON.parse(line);
                pending.get(parsed.id)?.(parsed);
            }
        }
    });
    child.stderr.on('data', (chunk) => { stderr += chunk; });
    t.after(() => {
        child.kill();
        fs.rmSync(root, { recursive: true, force: true });
    });
    let sequence = 0;
    return async (mode) => {
        assert.equal(child.exitCode, null, `worker exited early: ${stderr}`);
        const id = `request-${++sequence}`;
        const response = await new Promise((resolve, reject) => {
            const timer = setTimeout(() => {
                pending.delete(id);
                reject(new Error(`worker timed out for ${mode}: ${stderr}`));
            }, 5000);
            pending.set(id, (value) => {
                clearTimeout(timer);
                pending.delete(id);
                resolve(value);
            });
            child.stdin.write(`${JSON.stringify({
                id,
                route: '/native/playback-diagnostics/playback',
                params: { args: [mode] },
                env: {},
            })}\n`);
        });
        assert.ok(response.body && typeof response.body === 'object', `missing body for ${mode}`);
        return response.body;
    };
}

function reportedReason(body) {
    for (const key of ['failureReason', 'errorKey', 'upstreamErrorKey']) {
        if (body[key] !== undefined) {
            assert.equal(typeof body[key], 'string', `${key} must be a string`);
            assert.match(body[key], safeReason, `${key} must survive the Qt diagnostic allowlist`);
            return body[key];
        }
    }
    assert.fail(`no reason reached the diagnostic fields: ${JSON.stringify(body)}`);
}

function assertExplicitUnknown(body, label) {
    assert.equal(body.failureReason, 'unknown', `${label}: an unclassified failure must stay unknown`);
    assert.ok(['plugin', 'bridge', 'host', 'provider'].includes(body.failureLayer),
        `${label}: unknown must name the boundary layer: ${JSON.stringify(body)}`);
    assert.equal(body.errorKey, undefined, `${label}: unknown must not masquerade as a known key`);
}

test('worker preserves playback failure diagnostics', async (t) => {
    const request = await startWorker(t);

    await t.test('structured reasons and recovery metadata survive unchanged', async () => {
        const rate = await request('valid');
        assert.equal(reportedReason(rate), 'rate.limited');
        assert.equal(rate.retryable, true);
        assert.equal(rate.retryAfterMs, 1200);
        assert.equal(rate.upstreamHttpStatus, 429);
        const auth = await request('auth');
        assert.equal(reportedReason(auth), 'auth.expired');
        assert.equal(auth.retryable, false);
    });

    await t.test('missing causes and malformed reasons are explicit layered unknowns', async () => {
        const missing = await request('missing');
        assertExplicitUnknown(missing, 'missing reason');
        const invalid = await request('invalid');
        assertExplicitUnknown(invalid, 'invalid reason');
    });

    await t.test('transport timeout, DNS failure and reset remain distinguishable', async () => {
        const timeout = await request('timeout');
        const dns = await request('dns');
        const reset = await request('reset');
        const codes = [timeout, dns, reset].map((body) => reportedReason(body));
        for (const code of codes) {
            assert.match(code, safeReason);
            assert.ok(!['unknown', 'provider_request_failed'].includes(code),
                `known transport failure collapsed to ${code}`);
        }
        assert.equal(new Set(codes).size, 3, `transport causes collided: ${codes.join(', ')}`);
        if (process.platform === 'win32') {
            assert.equal(timeout.retryable, true);
            assert.equal(dns.retryable, true);
        } else {
            assert.equal(timeout.retryable, undefined);
            assert.equal(dns.retryable, undefined);
        }
    });

    await t.test('recovery metadata explicitly supplied by a plugin is not overwritten', async () => {
        const body = await request('explicit-nonretryable');
        const code = reportedReason(body);
        assert.ok(!['unknown', 'provider_request_failed'].includes(code));
        assert.equal(body.retryable, false);
    });

    await t.test('explicit unknown does not discard the legacy recovery key synthesized for retry', async () => {
        const body = await request('unknown-with-recovery');
        assert.equal(body.failureReason, 'unknown');
        assert.equal(body.failureLayer, 'plugin');
        if (process.platform === 'win32') {
            assert.equal(body.errorKey, 'network.interrupted');
            assert.equal(body.retryable, true);
        } else {
            assert.equal(body.errorKey, undefined);
            assert.equal(body.retryable, undefined);
        }
    });

    await t.test('an invalid plugin result is classified separately from an unclassified throw', async () => {
        const invalidResult = await request('invalid-result');
        const code = reportedReason(invalidResult);
        assert.notEqual(code, 'unknown');
        assert.notEqual(code, 'provider_request_failed');
        assert.ok(['plugin', 'bridge', 'host', 'provider'].includes(invalidResult.failureLayer));
        assert.notEqual(invalidResult.retryable, true);
        const missing = await request('missing');
        assert.notEqual(code, reportedReason(missing));
    });
});

test('upstream failures keep normalized protocol and transport categories', async (t) => {
    const { SirenAPI } = await import(pathToFileURL(
        path.join(__dirname, '..', 'MusicBridge', 'client', 'siren.mjs')).href);
    const originalFetch = globalThis.fetch;
    t.after(() => { globalThis.fetch = originalFetch; });
    const api = new SirenAPI({ host: { delay() {} } });
    async function classify(mock) {
        globalThis.fetch = mock;
        try {
            await api.request('/playback-diagnostics-probe');
            assert.fail('the mocked upstream failure did not reach the provider boundary');
        } catch (error) {
            if (error?.code === 'ERR_ASSERTION') {
                throw error;
            }
            return { error, body: errorBody(error, '上游请求失败', 'upstream') };
        }
    }
    const check = (diagnostic, reason, layer = 'upstream', legacyKey = undefined) => {
        assert.equal(diagnostic.body.failureReason, reason);
        assert.equal(diagnostic.body.failureLayer, layer);
        assert.equal(diagnostic.body.errorKey, legacyKey);
        assert.equal(diagnostic.body.upstreamErrorKey, undefined);
    };

    const unauthorized = await classify(async () => new Response('denied', { status: 401 }));
    check(unauthorized, 'auth.expired');
    assert.equal(unauthorized.body.upstreamHttpStatus, 401);
    const throttled = await classify(async () => new Response('slow down', { status: 429 }));
    check(throttled, 'rate.limited');
    assert.equal(throttled.body.upstreamHttpStatus, 429);
    const unavailable = await classify(async () => new Response('down', { status: 503 }));
    check(unavailable, 'upstream.server-error');
    assert.equal(unavailable.body.upstreamHttpStatus, 503);
    const businessLimit = await classify(async () => new Response(
        JSON.stringify({ code: 405, msg: 'raw upstream body secret' }), { status: 200 }));
    check(businessLimit, 'rate.limited');
    assert.equal(businessLimit.body.upstreamCode, 405);
    const malformed = await classify(async () => new Response('{raw-secret-diagnostics', { status: 200 }));
    check(malformed, 'upstream.invalid-response');
    const dns = await classify(async () => {
        throw Object.assign(new TypeError('getaddrinfo ENOTFOUND private.invalid'), {
            cause: { code: 'ENOTFOUND' },
        });
    });
    check(dns, 'network.dns-failure', 'upstream',
        process.platform === 'win32' ? 'network.interrupted' : undefined);
    const timeout = await classify(async () => {
        throw new DOMException('upstream timed out', 'AbortError');
    });
    check(timeout, 'network.timeout');
    for (const diagnostic of [unauthorized, throttled, unavailable, businessLimit, malformed, dns, timeout]) {
        assert.doesNotMatch(JSON.stringify({
            failureReason: diagnostic.body.failureReason,
            failureLayer: diagnostic.body.failureLayer,
            upstreamHttpStatus: diagnostic.body.upstreamHttpStatus,
            upstreamCode: diagnostic.body.upstreamCode,
        }), /secret|private\.invalid/i);
    }
});

test('BaseAPI stays self-contained and error.body reasons survive errorBody', async () => {
    const { BaseAPI } = await import(pathToFileURL(
        path.join(__dirname, '..', 'MusicBridge', 'plugins', 'sdk', 'base-api.mjs')).href);
    const api = new BaseAPI(
        {
            request(_route, _values, callback) {
                callback(JSON.stringify({ body: { code: 429, message: 'too many requests' } }), '');
            },
            acceptCookies() {},
        },
        'demo',
        'Demo',
    );
    let rejected;
    try {
        await api.request('/probe');
    } catch (error) {
        rejected = error;
    }
    assert.ok(rejected instanceof Error);
    const wrapped = errorBody(rejected, '插件请求失败', 'plugin');
    assert.equal(wrapped.failureLayer, 'upstream');
    assert.equal(wrapped.failureReason, 'rate.limited');

    const bodyCarrier = Object.assign(new Error('wrapped upstream error'), {
        body: { code: 429, errorKey: 'rate.limited', message: 'rate limited' },
    });
    const extracted = errorBody(bodyCarrier, '插件请求失败', 'plugin');
    assert.equal(extracted.failureLayer, 'plugin');
    assert.equal(extracted.failureReason, 'rate.limited');
    assert.equal(extracted.errorKey, 'rate.limited');
});
