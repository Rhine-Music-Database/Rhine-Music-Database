import test from 'node:test';
import assert from 'node:assert/strict';
import { generateKeyPairSync, verify } from 'node:crypto';
import handle from '../edgeone/cloud-functions/api/musickit/token.js';
import { checkIngress } from '../check-ingress.mjs';
import { origin } from '../token.mjs';
import { checkToken, fetchDeveloperToken, tokenEndpoint } from '../web/kit.mjs';

const pair = generateKeyPairSync('ec', { namedCurve: 'prime256v1' });
const pem = pair.privateKey.export({ format: 'pem', type: 'pkcs8' });
const env = {
    MUSICKIT_TEAM_ID: 'TEAMID1234',
    MUSICKIT_KEY_ID: 'ABC123DE45',
    MUSICKIT_PRIVATE_KEY: pem,
    MUSICKIT_WEB_ORIGIN: origin,
};
const endpoint = tokenEndpoint;

function request(headers = {}, method = 'POST', body = undefined) {
    return new Request(endpoint, { method, headers: { Origin: origin, ...headers }, body });
}

test('desktop signer client makes one credential-free POST and accepts the EdgeOne response', async () => {
    const signal = new AbortController().signal;
    let calls = 0;
    const signed = await fetchDeveloperToken(origin, signal, (url, options) => {
        calls++;
        assert.equal(url, 'https://musickit.mikequ.top/api/musickit/token');
        assert.deepEqual(options, {
            method: 'POST',
            mode: 'cors',
            headers: { Accept: 'application/vnd.rhine.musickit.v6+json, application/json' },
            credentials: 'omit',
            referrerPolicy: 'no-referrer',
            redirect: 'error',
            cache: 'no-store',
            signal,
        });
        return handle({
            request: new Request(url, { ...options, headers: { ...options.headers, Origin: origin } }),
            env,
        });
    });
    assert.equal(calls, 1);
    const claims = checkToken(signed.token, origin);
    assert.equal(claims.exp, signed.expiresAt);
    assert.equal(claims.exp - claims.iat, 3 * 24 * 3600);
});

test('同一路径为新版签发三天，保留旧客户端的一小时限制', async () => {
    const v6 = await handle({
        request: request({ Accept: 'application/vnd.rhine.musickit.v6+json, application/json' }),
        env,
    });
    await validate(v6, origin, 3 * 24 * 3600);
    await validate(await handle({ request: request(), env }), origin, 3600);
});

test('no blind retries, raw server error, cookies or fallback to HTTP on signer failure', async () => {
    const signal = new AbortController().signal;
    for (const [status, code] of [
        [400, 'EDGE_RESPONSE'],
        [403, 'EDGE_DENIED'],
        [404, 'EDGE_ROUTE'],
        [405, 'EDGE_ROUTE'],
        [429, 'QUOTA_EXCEEDED'],
        [503, 'EDGE_CONFIG'],
        [200, 'EDGE_RESPONSE'],
    ]) {
        let attempts = 0;
        await assert.rejects(
            fetchDeveloperToken(origin, signal, async (url) => {
                attempts++;
                assert.equal(url, tokenEndpoint);
                return new Response('secret', { status });
            }),
            { message: code },
        );
        assert.equal(attempts, 1);
    }
    await assert.rejects(
        fetchDeveloperToken(origin, signal, () => {
            throw new Error('secret');
        }),
        { message: 'EDGE_NETWORK' },
    );
});

test('web adapter rejects mismatched expiry, missing or foreign Origin, stale and malformed payloads', async () => {
    const signal = new AbortController().signal;
    const ok = await (await handle({ request: request(), env })).json();
    const json = (payload) => () => Response.json(payload);
    const change = (fields) => {
        const [header, body, signature] = ok.developerToken.split('.');
        const claims = { ...JSON.parse(Buffer.from(body, 'base64url')), ...fields };
        const token = [header, Buffer.from(JSON.stringify(claims)).toString('base64url'), signature].join(
            '.',
        );
        return json({ developerToken: token, expiresAt: claims.exp });
    };
    for (const allowed of [undefined, [], ['https://another.invalid'], [origin, 'https://another.invalid']]) {
        await assert.rejects(
            fetchDeveloperToken(origin, signal, change({ origin: allowed })),
            /TOKEN_ORIGIN/,
        );
    }
    const now = Math.floor(Date.now() / 1000);
    for (const send of [
        json({ ...ok, expiresAt: ok.expiresAt + 1 }),
        json({}),
        change({ exp: now + 100 }),
        change({ exp: now + 3 * 24 * 3600 + 1 }),
        () => new Response('{', { headers: { 'Content-Type': 'application/json' } }),
    ]) {
        await assert.rejects(fetchDeveloperToken(origin, signal, send), /EDGE_RESPONSE/);
    }
});

test('late signer result is discarded after cancellation', async () => {
    const controller = new AbortController();
    const send = async () => {
        const response = await handle({ request: request(), env });
        controller.abort(new Error('EDGE_TIMEOUT'));
        return response;
    };
    await assert.rejects(fetchDeveloperToken(origin, controller.signal, send), /EDGE_TIMEOUT/);
});

async function validate(response, expectedOrigin = origin, lifetime = 3600) {
    assert.equal(response.status, 200);
    assert.equal(response.headers.get('X-Rhine-Signer'), 'node-v6');
    assert.equal(response.headers.get('Access-Control-Allow-Origin'), expectedOrigin);
    assert.equal(response.headers.get('Access-Control-Allow-Credentials'), null);
    assert.equal(response.headers.get('Vary'), 'Origin, Accept');
    assert.match(response.headers.get('Cache-Control'), /no-store/);
    const payload = await response.json();
    assert.deepEqual(Object.keys(payload).sort(), ['developerToken', 'expiresAt']);
    checkToken(payload.developerToken, expectedOrigin);
    const [header, claims, sig] = payload.developerToken.split('.');
    const decode = (part) => JSON.parse(Buffer.from(part, 'base64url'));
    assert.deepEqual(decode(header), { alg: 'ES256', kid: env.MUSICKIT_KEY_ID });
    const body = decode(claims);
    assert.deepEqual(body, {
        iss: env.MUSICKIT_TEAM_ID,
        iat: payload.expiresAt - lifetime,
        exp: payload.expiresAt,
        origin: [expectedOrigin],
    });
    const signature = Buffer.from(sig, 'base64url');
    assert.equal(signature.length, 64);
    assert.ok(
        verify(
            'sha256',
            Buffer.from(header + '.' + claims),
            {
                key: pair.publicKey,
                dsaEncoding: 'ieee-p1363',
            },
            signature,
        ),
    );
}

test('Node.js Cloud Functions accepts only server-chosen origins and short-lived ES256 with three Secret encodings', async () => {
    for (const secret of [
        pem,
        pem.replaceAll('\n', '\\n'),
        pair.privateKey
            .export({
                format: 'der',
                type: 'pkcs8',
            })
            .toString('base64'),
    ]) {
        await validate(await handle({ request: request(), env: { ...env, MUSICKIT_PRIVATE_KEY: secret } }));
    }
    const web = 'https://player.example.test';
    await validate(
        await handle({
            request: request({ Origin: web }, 'POST', ''),
            env: { ...env, MUSICKIT_WEB_ORIGIN: web },
        }),
        web,
    );
});

test('ingress verification checks both verbs without a body, Origin, credentials or following redirects', async () => {
    for (const status of [301, 302, 307, 308]) {
        const methods = [];
        await checkIngress(async (url, options) => {
            methods.push(options.method);
            assert.equal(url, 'http://musickit.mikequ.top/api/musickit/token');
            assert.equal(options.headers, undefined);
            assert.equal(options.credentials, 'omit');
            assert.equal(options.redirect, 'manual');
            assert.equal(options.cache, 'no-store');
            assert.equal(options.body, undefined);
            return new Response(null, { status, headers: { Location: endpoint } });
        });
        assert.deepEqual(methods, ['OPTIONS', 'POST']);
    }
});

test('a working site, a rejection or a redirect elsewhere does not establish HTTPS enforcement', async () => {
    for (const [status, location] of [
        [200, endpoint],
        [301, 'https://wrong.invalid/api/musickit/token'],
        [302, endpoint + '?x=1'],
        [301, endpoint.replace('https:', 'http:')],
        [302, 'https://musickit.mikequ.top/'],
        [404, endpoint],
    ]) {
        await assert.rejects(
            checkIngress(async (_, { method }) =>
                method === 'OPTIONS'
                    ? new Response(null, { status: 301, headers: { Location: endpoint } })
                    : new Response(null, { status, headers: { Location: location } }),
            ),
            /HTTPS_REDIRECT_REQUIRED/,
        );
    }
});

test('the internal Node URL can have a different Host and scheme and no provider request ID', async () => {
    const path = new URL(endpoint).pathname;
    for (const [url, extra] of [
        ['http://node.internal.invalid:9000' + path, { Host: 'node.internal.invalid:9000' }],
        ['http://function.invalid' + path, {}],
        [endpoint, { Host: 'upstream.invalid', 'X-Forwarded-Proto': 'http' }],
        ['http://node.internal.invalid' + path, { 'X-Forwarded-Host': 'other.invalid' }],
    ]) {
        const headers = { Origin: origin, ...extra };
        const preflight = await handle({
            env: { MUSICKIT_WEB_ORIGIN: origin },
            request: new Request(url, {
                method: 'OPTIONS',
                headers: { ...headers, 'Access-Control-Request-Method': 'POST' },
            }),
        });
        assert.equal(preflight.status, 204);
        assert.equal(preflight.headers.get('access-control-allow-origin'), origin);
        await validate(await handle({ env, request: new Request(url, { method: 'POST', headers }) }));
    }
});

test('proxy metadata cannot replace the allowed Origin or change the signing policy', async () => {
    const path = 'http://upstream.invalid/api/musickit/token';
    const proxy = {
        Host: 'musickit.mikequ.top',
        'X-Forwarded-Proto': 'https',
        'EO-LOG-UUID': 'untrusted',
        'X-Forwarded-Host': 'musickit.mikequ.top',
        'X-Forwarded-Origin': origin,
    };
    for (const [url, headers, status, error] of [
        [path, {}, 403, 'origin_denied'],
        [path, { Origin: 'https://other.invalid' }, 403, 'origin_denied'],
        [path, { Origin: origin, Cookie: 'private' }, 400, 'empty_request_required'],
        [path, { Origin: origin, 'Music-User-Token': 'private' }, 400, 'empty_request_required'],
        [path + '?private=secret', { Origin: origin }, 404, 'query_not_allowed'],
        [path + '/extra', { Origin: origin }, 404, 'route_mismatch'],
    ]) {
        const request = new Request(url, { method: 'POST', headers: { ...proxy, ...headers } });
        const response = await handle({ request, env });
        assert.equal(response.status, status);
        assert.equal(response.headers.get('Access-Control-Allow-Origin'), status === 403 ? null : origin);
        assert.deepEqual(await response.json(), { error });
    }
});

test('client distinguishes routing errors without exposing any platform response text', async () => {
    const signal = new AbortController().signal;
    for (const [error, code] of [
        ['https_required', 'EDGE_HTTPS'],
        ['untrusted_proxy', 'EDGE_HTTPS'],
        ['query_not_allowed', 'EDGE_QUERY'],
        ['route_mismatch', 'EDGE_ROUTE'],
        ['https://private.invalid/?key=private', 'EDGE_ROUTE'],
    ]) {
        await assert.rejects(
            fetchDeveloperToken(origin, signal, () => Response.json({ error }, { status: 404 })),
            { message: code },
        );
    }
});

test('Node.js signer and client report only fixed failure categories', async () => {
    const signal = new AbortController().signal;
    for (const [override, reason, code] of [
        [{ MUSICKIT_TEAM_ID: '' }, 'configuration', 'EDGE_CONFIG'],
        [{ MUSICKIT_PRIVATE_KEY: '' }, 'configuration', 'EDGE_CONFIG'],
        [{ MUSICKIT_PRIVATE_KEY: 'not a key!' }, 'key_import', 'EDGE_KEY'],
        [{ MUSICKIT_PRIVATE_KEY: 'YWJj' }, 'key_import', 'EDGE_KEY'],
    ]) {
        const response = await handle({ request: request(), env: { ...env, ...override } });
        assert.equal(response.status, 503);
        assert.equal(response.headers.get('X-Rhine-Signer'), 'node-v6');
        assert.equal(response.headers.get('Access-Control-Allow-Origin'), origin);
        assert.match(response.headers.get('Cache-Control'), /no-store/);
        assert.deepEqual(await response.clone().json(), { error: reason });
        await assert.rejects(
            fetchDeveloperToken(origin, signal, () => response),
            { message: code },
        );
    }
    for (const [reason, code] of [
        ['signing_unavailable', 'EDGE_SIGNING'],
        ['unexpected body', 'EDGE_CONFIG'],
    ]) {
        await assert.rejects(
            fetchDeveloperToken(origin, signal, () => Response.json({ error: reason }, { status: 503 })),
            { message: code },
        );
    }
});

test('invalid route, method, origin, user headers and payloads do not return tokens', async () => {
    const missing = request();
    missing.headers.delete('Origin');
    for (const [req, status] of [
        [new Request(endpoint + '?token=test'), 404],
        [new Request(endpoint + '/extra'), 404],
        [request({}, 'GET'), 405],
        [request({}, 'DELETE'), 405],
        [missing, 403],
        [request({ Origin: 'null' }), 403],
        [request({ Origin: 'http://127.0.0.1:18760' }), 403],
        [request({ Origin: 'https://example.test' }), 403],
        [request({ 'Music-User-Token': 'private' }), 400],
        [request({ Authorization: 'private' }), 400],
        [request({ Cookie: 'private' }), 400],
        [request({ 'Content-Length': '1' }), 400],
        [request({}, 'POST', 'private'), 400],
    ]) {
        const result = await handle({ request: req, env });
        assert.equal(result.status, status);
        assert.equal(result.headers.get('X-Rhine-Signer'), 'node-v6');
        if (status === 403) {
            assert.equal(result.headers.has('Access-Control-Allow-Origin'), false);
        }
        assert.doesNotMatch(await result.text(), /developerToken|private|BEGIN|TEAMID/);
    }
});

test('preflight checks the allowed origin and method without signing', async () => {
    const preflight = (method) =>
        handle({
            request: request({ 'Access-Control-Request-Method': method }, 'OPTIONS'),
            env: { MUSICKIT_WEB_ORIGIN: origin },
        });
    const response = await preflight('POST');
    assert.equal(response.status, 204);
    assert.equal(response.headers.get('X-Rhine-Signer'), 'node-v6');
    assert.equal(response.headers.get('Access-Control-Allow-Methods'), 'POST');
    assert.equal(await response.text(), '');
    assert.equal((await preflight('GET')).status, 403);
    const badHeaders = await handle({
        request: request(
            {
                'Access-Control-Request-Method': 'POST',
                'Access-Control-Request-Headers': 'Authorization',
            },
            'OPTIONS',
        ),
        env,
    });
    assert.equal(badHeaders.status, 403);
});

test('missing configuration and wrong curves fail closed without leaking values', async () => {
    const wrongCurve = generateKeyPairSync('ec', { namedCurve: 'secp384r1' }).privateKey.export({
        type: 'pkcs8',
        format: 'pem',
    });
    for (const override of [
        { MUSICKIT_TEAM_ID: 'short' },
        { MUSICKIT_KEY_ID: undefined },
        { MUSICKIT_WEB_ORIGIN: '*' },
        { MUSICKIT_WEB_ORIGIN: 'http://example.test' },
        { MUSICKIT_WEB_ORIGIN: origin + '/' },
        { MUSICKIT_PRIVATE_KEY: '' },
        { MUSICKIT_PRIVATE_KEY: 'private' },
        { MUSICKIT_PRIVATE_KEY: wrongCurve },
    ]) {
        const response = await handle({ request: request(), env: { ...env, ...override } });
        assert.equal(response.status, 503);
        assert.doesNotMatch(await response.text(), /developerToken|private|BEGIN|TEAMID/);
    }
});
