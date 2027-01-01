// EdgeOne Makers Cloud Functions. Only the server's configuration is used to sign.
import { Buffer } from 'node:buffer';
import { createPrivateKey, sign } from 'node:crypto';

function readKey(secret) {
    // The Makers console accepts the single-line Base64 body of the PKCS#8 file.
    const encoded = secret
        .replace(/\\n/g, '')
        .replace('-----BEGIN PRIVATE KEY-----', '')
        .replace('-----END PRIVATE KEY-----', '')
        .replace(/\s+/g, '');
    if (!/^[A-Za-z0-9+/]+={0,2}$/.test(encoded)) {
        throw new Error('INVALID_KEY');
    }
    const bytes = Buffer.from(encoded, 'base64');
    if (bytes.toString('base64') !== encoded) {
        throw new Error('INVALID_KEY');
    }
    let key;
    try {
        key = createPrivateKey({ key: bytes, format: 'der', type: 'pkcs8' });
    } catch {
        throw new Error('INVALID_KEY');
    }
    if (key.asymmetricKeyType !== 'ec' || key.asymmetricKeyDetails?.namedCurve !== 'prime256v1') {
        throw new Error('INVALID_KEY');
    }
    return key;
}

// The local CLI uses the same implementation. Never take these parameters from a request.
export function issueForOrigin(
    team,
    keyId,
    secret,
    origin,
    now = Math.floor(Date.now() / 1000),
    extended = false,
) {
    if (![team, keyId].every((id) => typeof id === 'string' && /^[A-Z0-9]{10}$/.test(id))) {
        throw new Error('INVALID_ID');
    }
    if (typeof secret !== 'string' || !secret) {
        throw new Error('MISSING_KEY');
    }
    const key = readKey(secret);
    const encode = (value) => Buffer.from(JSON.stringify(value)).toString('base64url');
    const header = encode({ alg: 'ES256', kid: keyId });
    // 旧版仅接受一小时。服务只提供两种固定策略，绝不接收客户指定的有效期。
    const expiresAt = now + (extended ? 3 * 24 * 3600 : 3600);
    const claims = encode({ iss: team, iat: now, exp: expiresAt, origin: [origin] });
    const data = header + '.' + claims;
    const signature = sign('sha256', Buffer.from(data), { key, dsaEncoding: 'ieee-p1363' });
    if (signature.length !== 64) {
        throw new Error('INVALID_SIGNATURE');
    }
    return { developerToken: data + '.' + signature.toString('base64url'), expiresAt };
}

// EdgeOne routes this file and terminates TLS. Host, scheme and request IDs
// inside the Node adapter are not the public URL or an authentication signal.
// Keep HTTPS enforcement and public host restrictions at the domain boundary.
export default async function onRequest({ request, env = process.env }) {
    const headers = {
        'Cache-Control': 'private, no-store',
        'Content-Type': 'application/json; charset=utf-8',
        'X-Content-Type-Options': 'nosniff',
        Vary: 'Origin, Accept',
        'X-Rhine-Signer': 'node-v6',
    };
    const reply = (status, body) => new Response(body ? JSON.stringify(body) : null, { status, headers });

    const origin = env?.MUSICKIT_WEB_ORIGIN;
    try {
        const web = new URL(origin);
        if (web.origin !== origin || (web.protocol !== 'https:' && origin !== 'http://127.0.0.1:18769')) {
            return reply(503, { error: 'configuration' });
        }
    } catch {
        return reply(503, { error: 'configuration' });
    }
    const sameOrigin = request.headers.get('Origin') === origin;
    if (sameOrigin) {
        headers['Access-Control-Allow-Origin'] = origin;
    }
    const url = new URL(request.url);
    if (url.pathname !== '/api/musickit/token') {
        return reply(404, { error: 'route_mismatch' });
    }
    if (url.search) {
        return reply(404, { error: 'query_not_allowed' });
    }
    if (!sameOrigin) {
        return reply(403, { error: 'origin_denied' });
    }

    if (request.method === 'OPTIONS') {
        if (
            request.headers.get('Access-Control-Request-Method') !== 'POST' ||
            request.headers.has('Access-Control-Request-Headers')
        ) {
            return reply(403, { error: 'preflight_denied' });
        }
        headers['Access-Control-Allow-Methods'] = 'POST';
        return reply(204);
    }
    if (request.method !== 'POST') {
        headers.Allow = 'POST, OPTIONS';
        return reply(405, { error: 'method_not_allowed' });
    }
    // An empty POST may still have a ReadableStream. No client credentials or payload are needed.
    if (
        ['Authorization', 'Music-User-Token', 'Cookie'].some((name) => request.headers.has(name)) ||
        (request.headers.get('Content-Length') ?? '0') !== '0'
    ) {
        return reply(400, { error: 'empty_request_required' });
    }
    if (request.body) {
        try {
            for await (const chunk of request.body) {
                if (chunk.byteLength) {
                    return reply(400, { error: 'empty_request_required' });
                }
            }
        } catch {
            return reply(400, { error: 'empty_request_required' });
        }
    }

    try {
        const extended =
            request.headers.get('Accept') === 'application/vnd.rhine.musickit.v6+json, application/json';
        const result = issueForOrigin(
            env.MUSICKIT_TEAM_ID,
            env.MUSICKIT_KEY_ID,
            env.MUSICKIT_PRIVATE_KEY,
            origin,
            Math.floor(Date.now() / 1000),
            extended,
        );
        return reply(200, result);
    } catch (error) {
        if (error.message === 'INVALID_ID' || error.message === 'MISSING_KEY') {
            return reply(503, { error: 'configuration' });
        }
        if (error.message === 'INVALID_KEY') {
            return reply(503, { error: 'key_import' });
        }
        return reply(503, { error: 'signing_unavailable' });
    }
}
