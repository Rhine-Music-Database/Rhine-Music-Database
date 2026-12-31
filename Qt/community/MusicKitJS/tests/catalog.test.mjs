import assert from 'node:assert/strict';
import test from 'node:test';
import { normalize, query } from '../web/catalog.mjs';

test('资料库专辑保留详情和收藏所需的两种标识', async () => {
    const album = resource('library-albums', 'l.X');
    album.relationships = { catalog: { data: [resource('albums', '32')] } };
    const api = fixture([
        { data: [album] },
        { data: [album] },
        { data: [] },
        { data: [resource('albums', '32', { inFavorites: false })] },
        {},
        { data: [resource('albums', '32', { inFavorites: true })] },
    ]);
    const row = (await api.run('likedAlbums', 0)).items[0];
    assert.equal(row.id, 'library-l.X');
    assert.equal(row.catalogId, '32');
    const [info] = await api.run('detail', row);
    assert.equal(api.calls[1].path, library + 'albums/l.X');
    assert.equal(api.calls[1].params.include, 'catalog');
    assert.equal(await api.run('subscriptionStatus', 'album', info.catalogId), 'not-subscribed');
    assert.equal((await api.run('mutate', '/album/sub', { id: info.catalogId, t: 1 })).state, 'subscribed');
    assert.deepEqual(api.calls[4].params, { 'ids[albums]': '32' });
});

test('推荐按组内续页读取，保持外层游标并拒绝越界路径及循环', async () => {
    const path = '/v1/me/recommendations/g1/contents';
    const next = path + '?offset=1&limit=1';
    const group = (next) => ({ id: 'g1', relationships: { contents: { data: [song(1)], next } } });
    const api = fixture([
        { data: [group(next), { relationships: { contents: { data: [song(3)] } } }] },
        { data: [song(2)] },
    ]);
    const page = await api.run('discover', 'daily', 0);
    assert.deepEqual(
        page.items.map((row) => row.id),
        ['1', '2', '3'],
    );
    assert.equal(page.rawCount, 2);
    assert.equal(page.more, false);
    assert.equal(api.calls[1].path, path);
    for (const bad of [
        'https://other.example/' + next,
        '/v1/me/library/songs?offset=1',
        path + '?offset=0',
    ]) {
        const invalid = fixture([{ data: [group(bad)] }]);
        await assert.rejects(invalid.run('discover', 'daily', 0), /INVALID_RESPONSE/);
        assert.equal(invalid.calls.length, 1);
    }
    const loop = fixture([{ data: [group(next)] }, { data: [song(2)], next }]);
    await assert.rejects(loop.run('discover', 'daily', 0), /INVALID_RESPONSE/);
});

test('艺人只保留 Apple Music 官方 HTTPS 页面', () => {
    const url = 'https://music.apple.com/us/artist/test/32';
    assert.equal(normalize(resource('artists', '32', { url })).sourceUrl, url);
    for (const bad of [
        'http://music.apple.com/a',
        'https://music.apple.com.evil.org/a',
        'https://u@music.apple.com/a',
    ]) {
        assert(!normalize(resource('artists', '32', { url: bad })).sourceUrl);
    }
});

test('资料库歌单仅使用已有的目录映射收藏', async () => {
    const item = resource('library-playlists', 'p.me', { playParams: { catalogId: 'pl.123' } });
    assert.equal(normalize(item).catalogId, 'pl.123');
    item.attributes.playParams.catalogId = 'p.1';
    assert(!normalize(item).catalogId);
    item.relationships = { catalog: { data: [resource('playlists', 'pl.abc')] } };
    assert.equal(normalize(item).catalogId, 'pl.abc');
});

const catalog = '/v1/catalog/{{storefrontId}}/';
const library = '/v1/me/library/';
const resource = (type, id, attributes = {}) => ({
    type,
    id,
    attributes: { name: 'Fixture', ...attributes },
});
const song = (id) => resource('songs', String(id));

// 不使用 fetch。只记录提交给模拟 SDK 的参数，未列出的调用均视为失败。
function fixture(data = [], authorized = true) {
    const calls = [];
    const controller = new AbortController();
    const music = {
        isAuthorized: authorized,
        api: {
            async music(path, params, { fetchOptions }) {
                const { signal, method = 'GET', body } = fetchOptions;
                assert.equal(signal, controller.signal);
                calls.push({ path, params, method, body: body ? JSON.parse(body) : undefined });
                assert.ok(data.length, 'unexpected request ' + method + ' ' + path);
                const response = data.shift();
                if (response instanceof Error) throw response;
                return { data: response };
            },
        },
    };
    return { calls, controller, run: (op, ...args) => query(music, op, args, controller.signal) };
}

test('资源仅保留必要元数据，目录映射优先于资料库 ID，不透传媒体或令牌', () => {
    const row = resource('library-songs', 'i.A', {
        artwork: { url: 'https://is1-ssl.mzstatic.com/img/{w}x{h}.{f}' },
        previews: [{ url: 'https://example.org/preview' }],
        playParams: { catalogId: '32', token: 'secret' },
        durationInMillis: 31234,
    });
    row.relationships = { catalog: { data: [song(31)] }, artists: { data: [null, { id: '../../x' }] } };
    const item = normalize(row);
    assert.equal(item.key, 'apple.web:song:31');
    assert.equal(item.libraryId, 'i.A');
    assert.equal(item.cover, 'https://is1-ssl.mzstatic.com/img/600x600.jpg');
    assert.equal(item.duration, 31234);
    assert.deepEqual(item.artists, []);
    assert.doesNotMatch(JSON.stringify(item), /secret|example.org|playParams|previews/);
    assert.equal(normalize(resource('library-songs', 'i.0')).catalogId, '');
    assert.equal(normalize(resource('library-songs', 'i.0')).id, 'library-i.0');
    assert.equal(normalize(resource('music-videos', '1')), null);
    for (const url of [
        'file:///tmp/file',
        'https://mzstatic.com.evil.org/image',
        'https://foo.mzstatic.com/img?token=x',
        'https://test:pass@foo.mzstatic.com/img',
    ]) {
        assert.equal(normalize(resource('songs', '1', { artwork: { url } })).cover, '');
    }
});

test('匿名搜索按原始记录推进，过滤不可显示的资源，不信任 next URL', async () => {
    const api = fixture(
        [
            {
                results: {
                    songs: {
                        data: [song(1), {}, song('../'), resource('albums', '45')],
                        next: 'https://example.org',
                    },
                },
            },
        ],
        false,
    );
    const page = await api.run('search', 'demo', 'song', 20);
    assert.equal(page.rawCount, 4);
    assert.equal(page.total, 25);
    assert.equal(page.items.length, 1);
    assert.equal(page.more, true);
    assert.equal(api.calls[0].path, catalog + 'search');
    assert.deepEqual(api.calls[0].params, { types: 'songs', term: 'demo', offset: 20, limit: 20 });
    for (const args of [
        ['likedSongs', 0],
        ['likedAlbums', 0],
        ['userPlaylists', 0],
        ['subscriptionStatus', 'song', '1'],
        ['likedState', ['1']],
        ['mutate', '/like', { id: '1', like: true }],
        ['discover', 'recent'],
        ['discover', 'daily'],
        ['detail', { kind: 'album', libraryId: 'x', id: 'library-x' }],
    ]) {
        await assert.rejects(api.run(...args), /AUTH/);
    }
    assert.equal(api.calls.length, 1);
});

test('拒绝任意路径、危险 ID 及伪造 Apple Music 链接', async () => {
    const api = fixture();
    for (const args of [
        ['search', 'test', '__proto__', 0],
        ['search', 'demo', 'song', -1],
        ['search', '  ', 'playlist', 0],
        ['detail', { kind: 'album', id: 'a/../b' }],
        ['songs', ['../../']],
        ['songs', Array(101).fill('1')],
        ['fetch', 'https://example.org'],
        ['resolveLink', 'not a url'],
        ['resolveLink', 'https://music.apple.com.evil.invalid/us/song/1'],
        ['resolveLink', 'http://music.apple.com/us/song/1'],
        ['resolveLink', 'https://user@music.apple.com/us/song/1'],
    ]) {
        await assert.rejects(api.run(...args), /INVALID_RESPONSE|UNSUPPORTED/);
    }
    assert.deepEqual(await api.run('resolveLink', 'https://music.apple.com/us/album/name/10?i=123'), {
        kind: 'song',
        id: '123',
    });
    assert.deepEqual(await api.run('resolveLink', 'https://music.apple.com/cn/playlist/name/pl.123'), {
        kind: 'playlist',
        id: 'pl.123',
    });
    assert.equal(api.calls.length, 0);
});

test('喜爱歌曲按实际详情合并后，跨越 50 和 100 首仍保留完整顺序和资料库映射', async () => {
    for (const count of [0, 49, 50, 51, 100, 137]) {
        const rows = Array.from({ length: count }, (_, i) =>
            resource('library-songs', 'i.' + i, { playParams: { catalogId: String(i + 1) } }),
        );
        const playlist = resource('library-playlists', 'p.fav', {
            name: 'Favorite Songs',
            canEdit: false,
            isPublic: false,
            hasCatalog: true,
            playParams: { globalId: 'favorites' },
        });
        const pages = [];
        for (let offset = 0; offset < Math.max(count, 1); offset += 50) {
            pages.push({
                data: rows.slice(offset, offset + 50),
                next: offset + 50 < count ? '/next' : undefined,
            });
        }
        const api = fixture([{ data: [playlist] }, ...pages]);
        const [info, songs, ids] = await api.run('detail', normalize(playlist));
        assert.equal(info.appleFavorites, true);
        assert.equal(ids.length, count);
        assert.equal(songs.length, count);
        assert.deepEqual(
            songs.map((row) => row.id),
            ids,
        );
        assert.deepEqual(
            songs.map((row) => row.libraryId),
            rows.map((row) => row.id),
        );
        assert.deepEqual(
            api.calls.slice(1).map((call) => call.params.offset),
            pages.map((_, i) => i * 50),
        );
    }
});

test('推荐内容超过 100 项时按推荐组推进，不丢掉组内尾项', async () => {
    const rows = Array.from({ length: 104 }, (_, i) => song(i + 1));
    const group = (data) => ({ relationships: { contents: { data } } });
    const api = fixture([{ data: [group(rows.slice(0, 60)), group(rows.slice(60))], next: '/next' }]);
    const result = await api.run('discover', 'daily', 0);
    assert.equal(result.rawCount, 2);
    assert.equal(result.more, true);
    assert.equal(result.items.length, 104);
});

test('只有总数时也能读完资料库，空页终止', async () => {
    const api = fixture([
        { data: [resource('library-playlists', 'p.1')], meta: { total: 2 } },
        { data: [], meta: { total: 2 } },
    ]);
    assert.equal((await api.run('userPlaylists', 0)).more, true);
    assert.equal((await api.run('userPlaylists', 1)).more, false);
});

test('详情未重复返回系统歌单标记时，保留列表对同一喜爱歌单的识别', async () => {
    const playlist = resource('library-playlists', 'p.fav');
    const api = fixture([{ data: [playlist] }, { data: [song(1)] }]);
    const [info] = await api.run('detail', { ...normalize(playlist), appleFavorites: true });
    assert.equal(info.appleFavorites, true);
    assert.equal(info.title, '喜爱歌曲');
});

test('分类只有总数时按原始页长度继续请求', async () => {
    const genre = (id) => resource('genres', id);
    const api = fixture([{ data: [genre('1')], meta: { total: 2 } }, { data: [genre('2')] }]);
    assert.deepEqual(
        (await api.run('categories')).map((row) => row.id),
        ['1', '2'],
    );
    assert.equal(api.calls[1].params.offset, 1);
});

test('歌单第二页失败时拒绝整份详情，避免把首屏当作完整数据缓存', async () => {
    const playlist = resource('library-playlists', 'p.fail');
    const api = fixture([
        { data: [playlist] },
        { data: Array.from({ length: 50 }, (_, i) => song(i + 1)), next: '/next' },
        new Error('NETWORK'),
    ]);
    await assert.rejects(api.run('detail', normalize(playlist)), /NETWORK/);
});

test('普通专辑和歌单详情也保留第 51 首以后的曲目，包括重复曲目', async () => {
    for (const kind of ['playlist', 'album']) {
        const rows = [...Array.from({ length: 51 }, (_, i) => song(i + 1)), song(1)];
        const api = fixture([{ data: [resource(kind + 's', '123')] }, { data: rows }]);
        const [, songs, ids] = await api.run('detail', { kind, id: '123' });
        assert.equal(songs.length, rows.length);
        assert.deepEqual(
            songs.map((row) => row.id),
            ids,
        );
    }
});

test('歌单详情按原始记录数翻页，过滤非歌曲并保持完整顺序', async () => {
    const rows = Array.from({ length: 51 }, (_, i) => song(i + 1));
    const api = fixture([
        { data: [resource('library-playlists', 'p.1', { canEdit: true })] },
        { data: [...rows, null, resource('music-videos', '2')], next: 'https://evil.invalid' },
        { data: [song(52)] },
        { data: [song(52), song(51)] },
    ]);
    const [info, first, ids] = await api.run('detail', {
        kind: 'playlist',
        id: 'library-p.1',
        libraryId: 'p.1',
    });
    assert.equal(info.trackCount, 52);
    assert.equal(info.canAddTracks, true);
    assert.equal(first.length, 52);
    assert.equal(ids.length, 52);
    assert.equal(api.calls[2].path, library + 'playlists/p.1/tracks');
    assert.deepEqual(api.calls[2].params, { offset: 53, limit: 100, include: 'catalog' });
    const batch = await api.run('songs', ['51', '52', '51']);
    assert.deepEqual(
        batch.map((item) => item.id),
        ['51', '52', '51'],
    );
});

test('喜爱状态区分未知、未喜爱与已喜爱，分批读取不推断资料库歌曲', async () => {
    const api = fixture([
        {
            data: [
                resource('songs', '11', { inFavorites: false }),
                resource('songs', '22', { inFavorites: true }),
                song(23),
                resource('songs', '88', { inFavorites: true }),
            ],
        },
        { data: [] },
        { data: [] },
    ]);
    const ids = Array.from({ length: 26 }, (_, i) => String(i + 1));
    assert.deepEqual(await api.run('likedState', [...ids, 'library-i.1']), {
        11: 'not-subscribed',
        22: 'subscribed',
    });
    assert.equal(api.calls[0].params.extend, 'inFavorites');
    assert.equal(api.calls[1].params.ids, '26');
    assert.equal(await api.run('subscriptionStatus', 'album', '24'), 'unknown');
});

test('资料库歌曲单独读取喜爱状态，跳过没有目录映射的导入曲目并合并重复 ID', async () => {
    const librarySong = (id, catalogId) => resource('library-songs', id, { playParams: { catalogId } });
    const api = fixture([
        {
            data: [
                librarySong('i.1', '101'),
                librarySong('i.2', '101'),
                librarySong('i.3', '102'),
                librarySong('i.4'),
            ],
        },
        {
            data: [
                resource('songs', '101', { inFavorites: false }),
                resource('songs', '102', { inFavorites: true }),
            ],
        },
    ]);
    const result = await api.run('likedSongs', 50);
    assert.equal(result.rawCount, 4);
    assert.equal(api.calls[0].params.include, 'catalog');
    assert.equal(api.calls[0].params.offset, 50);
    assert.equal(api.calls[1].params.ids, '101,102');
    assert.deepEqual(result.favoriteStates, { 101: 'not-subscribed', 102: 'subscribed' });
});

test('喜爱接口暂时失败时保留已读取的资料库页，不伪造状态', async () => {
    const api = fixture([
        { data: [resource('library-songs', 'i.1', { playParams: { catalogId: '101' } })] },
        new Error('NETWORK'),
    ]);
    const result = await api.run('likedSongs', 0);
    assert.equal(result.items[0].id, '101');
    assert.equal(result.favoriteStates, undefined);
    assert.equal(api.calls.length, 2);
});

test('收藏和入库分别由用户意图决定，取消喜爱只撤销评分，写入后读回确认', async () => {
    const visible = (flag) => ({ data: [resource('songs', '22', { inFavorites: flag })] });
    const api = fixture([{}, {}, visible(true), {}, visible(false), {}, visible(true)]);
    assert.deepEqual(await api.run('mutate', '/like', { id: '22', like: true, addToLibrary: true }), {
        state: 'subscribed',
    });
    assert.deepEqual(api.calls[0].params, { 'ids[songs]': '22' });
    assert.deepEqual(await api.run('mutate', '/like', { id: '22', like: false, addToLibrary: true }), {
        state: 'not-subscribed',
    });
    await api.run('mutate', '/like', { id: '22', like: true, addToLibrary: true, inLibrary: true });
    assert.deepEqual(
        api.calls.filter((c) => c.method !== 'GET').map((c) => [c.method, c.path]),
        [
            ['POST', '/v1/me/favorites'],
            ['POST', '/v1/me/library'],
            ['DELETE', '/v1/me/ratings/songs/22'],
            ['POST', '/v1/me/favorites'],
        ],
    );
});

test('受理后未同步、部分成功或终止时不会重放写请求', async () => {
    const api = fixture([{}, { data: [] }, { data: [] }, { data: [] }]);
    await assert.rejects(api.run('mutate', '/like', { id: '11', like: true }), /UNCONFIRMED/);
    assert.deepEqual(
        api.calls.map((c) => c.method),
        ['POST', 'GET', 'GET', 'GET'],
    );
    const partial = fixture([{}, new Error('offline')]);
    await assert.rejects(
        partial.run('mutate', '/like', { id: '11', like: true, addToLibrary: true }),
        /PARTIAL/,
    );
    assert.equal(partial.calls.length, 2);
    const canceled = fixture();
    canceled.controller.abort();
    await assert.rejects(canceled.run('mutate', '/like', { id: '11', like: false }), { name: 'AbortError' });
    assert.equal(canceled.calls.length, 0);
});

test('只允许创建、向可编辑的个人歌单追加，拒绝其他写法和非目录歌曲喜爱', async () => {
    const playlist = (canEdit) => ({ data: [resource('library-playlists', 'p.1', { canEdit })] });
    const api = fixture([playlist(true), playlist(true), {}, playlist(false)]);
    const result = await api.run('mutate', '/playlist/create', { name: ' Name ' });
    assert.equal(result.applied, true);
    assert.equal(result.item.id, 'library-p.1');
    assert.deepEqual(api.calls[0].body, { attributes: { name: 'Name' } });
    const args = { pid: 'library-p.1', op: 'add', tracks: 'library-i.1' };
    await api.run('mutate', '/playlist/tracks', args);
    assert.deepEqual(api.calls[2].body, { data: [{ id: 'i.1', type: 'library-songs' }] });
    assert.equal(api.calls[2].path, library + 'playlists/p.1/tracks');
    await assert.rejects(api.run('mutate', '/playlist/tracks', args), /INVALID_RESPONSE/);
    for (const [route, values] of [
        ['/playlist/create', { name: ' ' }],
        ['/playlist/delete', {}],
        ['/playlist/tracks', { ...args, op: 'del' }],
        ['/like', { id: 'library-i.1', like: true }],
        ['/like', { id: '1' }],
        ['/album/sub', { id: '3', t: 0 }],
        ['/like', { id: 'test', like: true }],
    ]) {
        await assert.rejects(api.run('mutate', route, values), /NO_CATALOG|UNSUPPORTED|INVALID_RESPONSE/);
    }
    assert.equal(api.calls.length, 4);
});
