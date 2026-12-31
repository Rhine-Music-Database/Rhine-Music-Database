import test from 'node:test';
import assert from 'node:assert/strict';
import { generateKeyPairSync, verify } from 'node:crypto';
import { spawnSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { issue, origin } from '../token.mjs';
import {
    catalogId,
    checkToken,
    errorCode,
    errorText,
    libraryPlaylists,
    playlistSongs,
    prepare,
    Progress,
    querySongs,
    songRows,
} from '../web/kit.mjs';

function fixture(curve = 'prime256v1') {
    const pair = generateKeyPairSync('ec', { namedCurve: curve });
    return { pem: pair.privateKey.export({ type: 'pkcs8', format: 'pem' }), publicKey: pair.publicKey };
}

test('temporary P-256 key signs a one-hour local-origin token with a 64-byte JOSE signature', () => {
    const { pem, publicKey } = fixture();
    const token = issue('TEAMID1234', 'ABC123DE45', pem, 10000);
    const [header, claims, raw] = token.split('.');
    const decode = (value) => JSON.parse(Buffer.from(value, 'base64url'));
    assert.deepEqual(decode(header), { alg: 'ES256', kid: 'ABC123DE45' });
    assert.deepEqual(decode(claims), { iss: 'TEAMID1234', iat: 10000, exp: 13600, origin: [origin] });
    const signature = Buffer.from(raw, 'base64url');
    assert.equal(signature.length, 64);
    assert.ok(
        verify(
            'sha256',
            Buffer.from(header + '.' + claims),
            { key: publicKey, dsaEncoding: 'ieee-p1363' },
            signature,
        ),
    );
    assert.doesNotThrow(() => checkToken(token, origin, 10001));
    assert.throws(() => checkToken(token, origin, 13600), /TOKEN_TIME/);
    assert.throws(() => checkToken(token, origin, 9000), /TOKEN_TIME/);
    assert.throws(() => checkToken(token, 'http://localhost:18769', 10500), /TOKEN_ORIGIN/);
    const localServer = readFileSync(new URL('../mac/Loopback.m', import.meta.url), 'utf8');
    assert.ok(localServer.includes('#define LAB_PORT "' + new URL(origin).port + '"'));
});

test('wrong key, invalid ID and accidental private-key paste fail locally', () => {
    const { pem } = fixture('secp384r1');
    assert.throws(() => issue('TEAMID1234', 'ABC123DE45', pem), /INVALID_KEY/);
    assert.throws(() => issue('bad', 'ABC123DE45', pem), /INVALID_ID/);
    assert.throws(() => checkToken(pem, origin), /TOKEN_FORMAT/);
    assert.throws(() => checkToken('x.y.z', origin), /TOKEN_FORMAT/);
});

test('the local CLI infers the key ID, accepts an override and redacts errors', (t) => {
    const dir = mkdtempSync(join(tmpdir(), 'music-lab-fixture-'));
    t.after(() => rmSync(dir, { recursive: true }));
    const path = join(dir, 'AuthKey_ABC123DE45.p8');
    const mediaPath = join(dir, 'musickit_AuthKey_ABC123DE45.p8');
    const { pem } = fixture();
    writeFileSync(path, pem, { mode: 0o600 });
    const script = fileURLToPath(new URL('../token.mjs', import.meta.url));
    const call = (...args) =>
        spawnSync(process.execPath, [script, 'TEAMID1234', path, ...args], { encoding: 'utf8' });
    for (const key of [undefined, 'EXAMPLE123']) {
        const result = key ? call(key) : call();
        assert.equal(result.status, 0);
        assert.equal(result.stderr, '');
        checkToken(result.stdout, origin);
        const header = JSON.parse(Buffer.from(result.stdout.split('.')[0], 'base64url'));
        assert.equal(header.kid, key ?? 'ABC123DE45');
    }
    writeFileSync(mediaPath, pem, { mode: 0o600 });
    const media = spawnSync(process.execPath, [script, 'TEAMID1234', mediaPath], { encoding: 'utf8' });
    assert.equal(media.status, 0);
    assert.equal(JSON.parse(Buffer.from(media.stdout.split('.')[0], 'base64url')).kid, 'ABC123DE45');
    const bad = call('invalid');
    assert.equal(bad.status, 1);
    assert.equal(bad.stdout, '');
    assert.ok(!bad.stderr.includes(path) && !bad.stderr.includes('PRIVATE KEY'));
});

test('catalog and library reads use v3 passthrough, storefront substitution and explicit user permission', async () => {
    const calls = [];
    const item = { id: '100', type: 'songs', attributes: { name: 'A', durationInMillis: 123000 } };
    const api = {
        music: async (...args) => {
            calls.push(args);
            return {
                data: {
                    results: { songs: { data: [item] } },
                    data: [
                        {
                            id: 'i.private',
                            type: 'library-songs',
                            relationships: { catalog: { data: [item] } },
                            attributes: {},
                        },
                    ],
                },
            };
        },
    };
    const signal = new AbortController().signal;
    const found = await querySongs({ api }, 'test', signal);
    assert.equal(found[0].duration, 123);
    assert.equal(calls[0][0], '/v1/catalog/{{storefrontId}}/search');
    assert.deepEqual(calls[0][1], { types: 'songs', term: 'test', limit: 12 });
    assert.equal(calls[0][2].fetchOptions.signal, signal);
    await assert.rejects(querySongs({ api }, ''), /AUTHORIZATION_ERROR/);
    assert.equal(calls.length, 1);
    const library = await querySongs({ api, isAuthorized: true }, '');
    assert.equal(library[0].catalogId, '100');
    assert.equal(calls[1][0], '/v1/me/library/songs');
    assert.equal(calls[1][1].include, 'catalog');
    assert.ok(!JSON.stringify(library).includes('i.private'));
});

test('playlists and tracks are gated, bounded and scoped to the selected playlist', async () => {
    const calls = [];
    const music = {
        isAuthorized: false,
        api: {
            music: async (...args) => {
                calls.push(args);
                if (args[0].endsWith('/tracks')) {
                    return {
                        data: {
                            data: [
                                {
                                    type: 'library-songs',
                                    id: 'i.private',
                                    attributes: { name: 'A', playParams: { catalogId: '11' } },
                                },
                            ],
                        },
                    };
                }
                return {
                    data: {
                        data: [
                            { type: 'library-playlists', id: 'p.test-A', attributes: { name: 'Mix' } },
                            { type: 'library-playlists', id: '../private' },
                            { type: 'playlists', id: 'wrong' },
                        ],
                    },
                };
            },
        },
    };
    await assert.rejects(libraryPlaylists(music), /AUTHORIZATION_ERROR/);
    await assert.rejects(playlistSongs(music, 'p.test-A'), /AUTHORIZATION_ERROR/);
    music.isAuthorized = true;
    for (const id of ['.', '..', '/me', 'id?foo=1', 'p.test%2Ffoo', '', 'p.x#fragment']) {
        await assert.rejects(playlistSongs(music, id), /INVALID_RESPONSE/);
    }
    assert.equal(calls.length, 0);
    const signal = new AbortController().signal;
    const playlists = await libraryPlaylists(music, signal);
    assert.deepEqual(playlists, [{ id: 'p.test-A', title: 'Mix' }]);
    const songs = await playlistSongs(music, playlists[0].id, signal);
    assert.equal(songs[0].catalogId, '11');
    assert.deepEqual(calls, [
        ['/v1/me/library/playlists', { limit: 12 }, { fetchOptions: { signal } }],
        [
            '/v1/me/library/playlists/p.test-A/tracks',
            { include: 'catalog', limit: 12 },
            { fetchOptions: { signal } },
        ],
    ]);
});

test('a library-only item never becomes a catalog ID or gets matched by title', () => {
    assert.equal(catalogId({ type: 'library-songs', id: '123' }), '');
    assert.equal(catalogId({ type: 'library-songs', attributes: { playParams: { catalogId: '88' } } }), '88');
    assert.equal(catalogId({ id: 'https://example.invalid/' }), '');
    assert.deepEqual(songRows([{}, { type: 'music-videos', attributes: {} }]), []);
    assert.throws(() => songRows(null), /INVALID_RESPONSE/);
});

const list = ['1', '2', '2', '', '3', '4', '5', '6'].map((catalogId) => ({ catalogId }));

test('selection starts a bounded queue without implicitly starting playback', async () => {
    let request;
    const music = {
        isAuthorized: true,
        setQueue: async (options) => {
            request = options;
            return { items: options.songs.map((id) => ({ id })) };
        },
    };
    assert.equal(await prepare(music, list, 1), 4);
    assert.deepEqual(request, { songs: ['2', '3', '4', '5'], startPlaying: false });
    await assert.rejects(prepare(music, list, 3), /CONTENT_UNAVAILABLE/);
    await assert.rejects(prepare({ isAuthorized: false }, list, 0), /AUTHORIZATION_ERROR/);
});

test('unsupported playback, filtering of the requested song and lost permission are distinct failures', async () => {
    const music = { isAuthorized: true, setQueue: () => undefined };
    await assert.rejects(prepare(music, list, 0), /NO_QUEUE/);
    music.setQueue = () => ({ items: [{ id: '2' }] });
    await assert.rejects(prepare(music, list, 0), /FILTERED/);
    music.setQueue = () => {
        music.isAuthorized = false;
        return { items: [{ id: '1' }] };
    };
    await assert.rejects(prepare(music, list, 0), /AUTHORIZATION_ERROR/);
});

test('continuous progress does not count seeking, a pause, lost samples or another track', () => {
    const sample = new Progress();
    for (let t = 0; t <= 12; t++) {
        sample.sample('a', t, true, t);
    }
    assert.equal(sample.longest, 12);
    sample.sample('a', 95, true, 13);
    assert.equal(sample.run, 0);
    sample.sample('a', 96, true, 14);
    sample.sample('a', 96, false, 15);
    assert.equal(sample.run, 0);
    sample.sample('a', 98, true, 16);
    sample.sample('a', 109, true, 28);
    assert.equal(sample.run, 0);
    assert.equal(sample.longest, 12);
    sample.sample('a', 110, true, 29, 193.4, 30);
    const snapshot = sample.summary();
    sample.sample('b', 0, true, 30);
    assert.equal(sample.longest, 0);
    assert.deepEqual(snapshot, { longestSeconds: 12, catalogSeconds: 193, playerSeconds: 30 });
});

test('diagnostics allow only known error codes, never the payload or request text', () => {
    const secret = 'not-a-real-secret';
    for (const error of [{ error: { code: secret } }, new Error(secret), { name: secret }, secret]) {
        assert.equal(errorCode(error), 'UNKNOWN');
        assert.ok(!errorText(errorCode(error)).includes(secret));
    }
    assert.equal(errorCode({ status: 401 }), 'UNAUTHORIZED_ERROR');
    assert.equal(errorCode({ response: { status: 403 } }), 'ACCESS_DENIED');
    assert.equal(errorCode({ statusCode: 429 }), 'QUOTA_EXCEEDED');
    assert.equal(errorCode({ error: { code: 'MEDIA_LICENSE' } }), 'MEDIA_LICENSE');
    assert.equal(errorCode({ name: 'NotAllowedError' }), 'USER_INTERACTION_REQUIRED');
    assert.equal(errorCode({ code: 'toString' }), 'UNKNOWN');
});
