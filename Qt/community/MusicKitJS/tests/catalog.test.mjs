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
    assert.equal(await api.run('mutate', 'setFavorite', { id: info.catalogId, kind: 'album' }), true);
    assert.equal(await api.run('subscriptionStatus', 'album', info.catalogId), 'subscribed');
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

test('资料库和目录歌手关系互补，保留目录编号与有名署名', async () => {
    const direct = resource('library-artists', 'r.1', { name: 'Example Band' });
    const entry = resource('library-songs', 'i.1');
    const catalogSong = resource('songs', '123', { artistName: 'Example Band' });
    entry.relationships = { artists: { data: [direct] }, catalog: { data: [catalogSong] } };
    for (const data of [[{ type: 'artists', id: '777' }], []]) {
        catalogSong.relationships = { artists: { data } };
        const api = fixture([{ data: [entry] }]);
        const [item] = await api.run('detail', { kind: 'song', id: 'library-i.1', libraryId: 'i.1' });
        assert.equal(item.artist, 'Example Band');
        assert.deepEqual(item.artists, data.length ? [{ id: '777', name: 'Example Band' }] : []);
    }
    catalogSong.relationships = { artists: { data: [resource('artists', '101', { name: 'Correct' })] } };
    assert.equal(normalize(entry).artists[0].name, 'Correct');
    catalogSong.relationships.artists.data = [{ type: 'artists', id: '777' }];
    entry.relationships.artists.data = [];
    assert.equal(normalize(entry).artists[0].name, 'Example Band');
    delete catalogSong.attributes.artistName;
    entry.relationships.artists.data = [direct];
    catalogSong.relationships.artists.data = [];
    assert.equal(normalize(entry).artist, 'Example Band');
    assert.deepEqual(normalize(entry).artists, []);
    catalogSong.relationships.artists.data = [{ type: 'artists', id: '777' }];
    assert.equal(normalize(entry).artist, 'Example Band');
    assert.equal(normalize(entry).artists[0].name, 'Example Band');
    entry.relationships.artists.data.push(resource('library-artists', 'r.2', { name: 'Guest' }));
    catalogSong.relationships.artists.data.push({ type: 'artists', id: '888' });
    assert.equal(normalize(entry).artist, 'Example Band, Guest');
    assert.deepEqual(normalize(entry).artists, [
        { id: '777', name: '' },
        { id: '888', name: '' },
    ]);
});

test('歌手署名跳过无效项，收齐十个有效编号后停止读取', () => {
    const artists = Array.from({ length: 10 }, (_, i) => resource('artists', String(i + 1)));
    const data = [null, { id: '../invalid' }, ...artists];
    Object.defineProperty(data, data.length, {
        get() {
            assert.fail('已达到署名上限，仍在遍历后续艺人');
        },
    });
    const catalog = resource('songs', '123');
    catalog.relationships = { artists: { data } };
    const library = resource('library-songs', 'i.123');
    library.relationships = { catalog: { data: [catalog] } };
    for (const entry of [catalog, library]) {
        assert.deepEqual(
            normalize(entry).artists.map((artist) => artist.id),
            artists.map((artist) => artist.id),
        );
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
    assert.equal(item.id, '31');
    assert.equal(item.kind, 'song');
    assert.equal(item.key, undefined);
    assert.equal(item.libraryId, 'i.A');
    assert.equal(item.cover, 'https://is1-ssl.mzstatic.com/img/1024x1024.jpg');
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

test('热门歌单保留 Apple 本地化封面，只接收单个语言参数', async () => {
    const cdn = 'https://is1-ssl.mzstatic.com/image/thumb/Features/v4/cover.png/';
    const rows = ['zh-Hans', 'zh-Hant-TW', 'en-US', 'es-419', 'ja'].map((locale, i) =>
        resource('playlists', 'pl.' + i, { artwork: { url: cdn + '{w}x{h}SC.DN02.jpg?l=' + locale } }),
    );
    const api = fixture([{ results: { playlists: [{ data: rows }] } }], false);
    const page = await api.run('discover', 'playlists', 0, '');
    assert.deepEqual(
        page.items.map((item) => item.cover),
        rows.map((row) => row.attributes.artwork.url.replace('{w}x{h}', '1024x1024')),
    );
    assert.equal(api.calls.length, 1);
    assert.deepEqual(api.calls[0].params, { types: 'playlists', offset: 0, limit: 25 });
    for (const query of ['l=', 'l=x', 'l=zh-Hans&token=x', 'l=ja&l=en', 'l=zh%26key', 'l=zh#x', 'a=en']) {
        const url = cdn + '{w}x{h}SC.FPESS05.jpg?' + query;
        assert.equal(normalize(resource('playlists', 'pl.X', { artwork: { url } })).cover, '');
    }
});

test('曲目详情、批量、榜单和歌单随原请求读取支持的音质，资料库可用关联目录补齐', async () => {
    const variants = ['lossy-stereo', 'lossless', 'hi-res-lossless'];
    const row = resource('songs', '42', { audioVariants: variants });
    const playlist = resource('playlists', 'pl.1');
    const api = fixture([
        { data: [row] },
        { data: [row] },
        { results: { songs: [{ data: [row] }] } },
        { data: [playlist] },
        { data: [row] },
        { data: [row] },
    ]);
    const [detail] = await api.run('detail', { kind: 'song', id: '42' });
    // 单曲补查也必须保留 ID 数组，扁平参数应在访问 Apple 前被拒绝。
    await assert.rejects(api.run('songs', '42'), /INVALID_RESPONSE/);
    assert.equal(api.calls.length, 1);
    const [batch] = await api.run('songs', ['42']);
    const chart = await api.run('discover', 'charts', 0, '');
    const [, tracks] = await api.run('detail', { kind: 'playlist', id: 'pl.1' });
    const artist = await api.run('trackPage', { id: '67' }, 0);
    const librarySong = resource('library-songs', 'i.a', { audioVariants: [] });
    librarySong.relationships = { catalog: { data: [row] } };
    assert.equal(api.calls.length, 6);
    assert.equal(api.calls[0].params.extend, 'audioVariants');
    assert.equal(api.calls[1].params.extend, 'audioVariants');
    for (const i of [2, 4, 5]) {
        assert.equal(api.calls[i].params['extend[songs]'], 'audioVariants');
    }
    for (const item of [detail, batch, chart.items[0], tracks[0], artist.items[0], normalize(librarySong)]) {
        assert.deepEqual(item.audioVariants, variants);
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
    assert.deepEqual(api.calls[0].params, {
        types: 'songs',
        term: 'demo',
        offset: 20,
        limit: 20,
        'extend[songs]': 'audioVariants',
    });
    for (const args of [
        ['likedSongs', 0],
        ['likedAlbums', 0],
        ['userPlaylists', 0],
        ['subscriptionStatus', 'song', '1'],
        ['likedState', ['1']],
        ['mutate', 'setFavorite', { id: '1', kind: 'song' }],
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
    // 分享链接由 C++ 解析，即使参数合法也不能再把该操作发给 SDK。
    await assert.rejects(
        api.run('resolveLink', 'https://music.apple.com/us/album/name/10?i=123'),
        /UNSUPPORTED/,
    );
    assert.equal(api.calls.length, 0);
});

test('歌曲档案主动请求专辑和艺人，映射的资料库歌曲保留加入资料库的身份', async () => {
    for (const libraryId of ['', 'i.42']) {
        const row = song(42);
        row.relationships = {
            albums: { data: [resource('albums', '96')] },
            artists: { data: [resource('artists', '32')] },
        };
        const album = resource('albums', '96', { editorialNotes: { standard: '专辑简介' } });
        const api = fixture([{ data: [row] }, { data: [album] }, { data: [row, song(43)] }]);
        const [info] = await api.run('detail', { id: '42', kind: 'song', libraryId });
        assert.equal(api.calls[0].path, catalog + 'songs/42');
        assert.equal(api.calls[0].params.include, 'artists,albums');
        assert.equal(info.albumID, '96');
        assert.equal(info.artists[0].id, '32');
        assert.equal(info.libraryId ?? '', libraryId);
        const [detail, tracks] = await api.run('detail', { kind: 'album', id: info.albumID });
        assert.equal(detail.description, '专辑简介');
        assert.equal(tracks.length, 2);
        assert.deepEqual(
            tracks.map((row) => row.id),
            ['42', '43'],
        );
    }
});

test('仅资料库歌曲的同专辑页不向目录发送资料库标识', async () => {
    const row = resource('library-songs', 'i.a');
    const album = resource('library-albums', 'l.b');
    row.relationships = { albums: { data: [album] } };
    const api = fixture([{ data: [row] }, { data: [album] }, { data: [row] }]);
    const [info] = await api.run('detail', normalize(row));
    assert.equal(info.albumID, 'library-l.b');
    await api.run('detail', { kind: 'album', id: info.albumID });
    assert.deepEqual(
        api.calls.map((c) => c.path),
        [library + 'songs/i.a', library + 'albums/l.b', library + 'albums/l.b/tracks'],
    );
    assert.equal(api.calls[2].params.include, 'catalog');
});

test('仅标记缺少播放信息的导入记录，不传递原始播放参数并保留关联专辑', () => {
    const row = resource('library-songs', 'i.x', { name: '标题', durationInMillis: 1200 });
    assert.equal(normalize(row).emptyImport, true);
    row.attributes.playParams = { id: 'i.x' };
    assert.equal(normalize(row).emptyImport, false);
    delete row.attributes.playParams;
    row.attributes.durationInMillis = 180000;
    assert(normalize(row));
    const mapped = song(42);
    mapped.relationships = { albums: { data: [resource('albums', '96')] } };
    row.relationships = { catalog: { data: [mapped] } };
    assert.equal(normalize(row).albumID, '96');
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
        const [info, songs] = await api.run('detail', normalize(playlist));
        assert.equal(info.hasGlobalId, true);
        assert.equal(info.canEdit, false);
        assert.equal(info.hasCatalog, true);
        assert.equal(info.isPublic, false);
        assert.equal(songs.length, count);
        assert.deepEqual(
            songs.map((row) => row.id),
            rows.map((row) => row.attributes.playParams.catalogId),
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

test('详情未返回系统歌单标记时不伪造 SDK 属性，列表标记由公共层核对', async () => {
    const playlist = resource('library-playlists', 'p.fav');
    const api = fixture([{ data: [playlist] }, { data: [song(1)] }]);
    const [info] = await api.run('detail', { ...normalize(playlist), appleFavorites: true });
    assert.equal(info.id, 'library-p.fav');
    assert.equal(info.hasGlobalId, false);
    assert.equal(info.title, 'Fixture');
});

test('批量补曲保留资料库顺序与重复项，使用关联目录 ID 播放', async () => {
    const row = resource('library-songs', 'i.a');
    row.relationships = { catalog: { data: [song(77)] } };
    const api = fixture([{ data: [song(42)] }, { data: [row] }]);
    const items = await api.run('songs', ['library-i.a', '42', 'library-i.a']);
    assert.equal(api.calls[1].params.include, 'catalog');
    assert.deepEqual(
        items.map((s) => s.id),
        ['77', '42', '77'],
    );
});

test('流派缺少对应榜单时只结束当前区，其余错误不能吞掉', async () => {
    const missing = Object.assign(new Error('missing'), { status: 404, code: '40400' });
    const api = fixture([missing, missing, new Error('NETWORK')]);
    const page = await api.run('discover', 'albums', 0, 'genre:1');
    assert.deepEqual(page.items, []);
    assert.equal(page.more, false);
    await assert.rejects(api.run('discover', 'charts', 0), /missing/);
    await assert.rejects(api.run('discover', 'albums', 0, 'genre:1'), /NETWORK/);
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

test('完整详情保留首批总数，后续没有 next 和 total 仍取到第 101 条', async () => {
    const rows = Array.from({ length: 101 }, (_, i) => song(i + 1));
    for (const item of [resource('library-playlists', 'p.large'), resource('albums', '201')]) {
        const api = fixture([
            { data: [item] },
            { data: rows.slice(0, 50), meta: { total: rows.length } },
            { data: rows.slice(50, 100) },
            { data: rows.slice(100) },
        ]);
        const [, songs] = await api.run('detail', normalize(item));
        assert.equal(songs.length, 101);
        assert.equal(songs.at(-1).id, '101');
        assert.deepEqual(
            api.calls.slice(1).map((call) => call.params.offset),
            [0, 50, 100],
        );
    }
});

test('详情在总数未读完或仍有 next 时遇到空页必须失败，不能缓存残缺歌单', async () => {
    const item = resource('library-playlists', 'p.short');
    for (const empty of [{ data: [] }, { data: [], next: '/next' }]) {
        const api = fixture([{ data: [item] }, { data: [song(1)], meta: { total: 2 } }, empty]);
        await assert.rejects(api.run('detail', normalize(item)), /INVALID_RESPONSE/);
        assert.equal(api.calls.length, 3);
    }
});

test('完整曲风列表按首批总数和原始行数续读，不受过滤和缺少后续 total 的影响', async () => {
    const genre = (id) => resource('genres', id);
    const api = fixture([
        { data: [genre('1'), genre('invalid')], meta: { total: 4 } },
        { data: [genre('2')] },
        { data: [genre('3')] },
    ]);
    const rows = await api.run('categories');
    assert.deepEqual(
        rows.map((row) => row.id),
        ['1', '2', '3'],
    );
    assert.deepEqual(
        api.calls.map((call) => call.params.offset),
        [0, 2, 3],
    );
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
        const [, songs] = await api.run('detail', { kind, id: '123' });
        assert.equal(songs.length, rows.length);
        assert.deepEqual(
            songs.map((row) => row.id),
            rows.map((row) => row.id),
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
    const [info, first] = await api.run('detail', {
        kind: 'playlist',
        id: 'library-p.1',
        libraryId: 'p.1',
    });
    assert.equal(info.canAddTracks, true);
    assert.equal(first.length, 52);
    assert.deepEqual(
        first.map((row) => row.id),
        Array.from({ length: 52 }, (_, i) => String(i + 1)),
    );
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

test('SDK 每条命令只发起指定的写入，确认和补写由公共层调度', async () => {
    const api = fixture([{}, {}, {}, {}, {}]);
    assert.equal(await api.run('mutate', 'setFavorite', { id: '22', kind: 'song' }), true);
    assert.equal(await api.run('mutate', 'addLibrary', { id: '22' }), true);
    assert.equal(await api.run('mutate', 'removeRating', { id: '22', kind: 'song' }), true);
    assert.equal(await api.run('mutate', 'setFavorite', { id: 'pl.test', kind: 'playlist' }), true);
    assert.equal(await api.run('mutate', 'setFavorite', { id: '19', kind: 'artist' }), true);
    assert.deepEqual(
        api.calls.map((c) => [c.method, c.path, c.params]),
        [
            ['POST', '/v1/me/favorites', { 'ids[songs]': '22' }],
            ['POST', '/v1/me/library', { 'ids[songs]': '22' }],
            ['DELETE', '/v1/me/ratings/songs/22', {}],
            ['POST', '/v1/me/favorites', { 'ids[playlists]': 'pl.test' }],
            ['POST', '/v1/me/favorites', { 'ids[artists]': '19' }],
        ],
    );
});

test('写入遇到超时或取消不自动重发', async () => {
    const api = fixture([new Error('offline')]);
    await assert.rejects(api.run('mutate', 'setFavorite', { id: '11', kind: 'song' }), /offline/);
    assert.equal(api.calls.length, 1);
    const canceled = fixture();
    canceled.controller.abort();
    await assert.rejects(canceled.run('mutate', 'removeRating', { id: '11', kind: 'song' }), {
        name: 'AbortError',
    });
    assert.equal(canceled.calls.length, 0);
});

test('只允许创建、向可编辑的个人歌单追加，拒绝其他写法和非目录歌曲喜爱', async () => {
    const playlist = (canEdit) => ({ data: [resource('library-playlists', 'p.1', { canEdit })] });
    const api = fixture([playlist(true), playlist(true), {}, playlist(false)]);
    const result = await api.run('mutate', 'create', { name: ' Name ' });
    assert.equal(result.applied, true);
    assert.equal(result.item.id, 'library-p.1');
    assert.deepEqual(api.calls[0].body, { attributes: { name: 'Name' } });
    const args = { pid: 'library-p.1', op: 'add', tracks: 'library-i.1' };
    await api.run('mutate', 'append', args);
    assert.deepEqual(api.calls[2].body, { data: [{ id: 'i.1', type: 'library-songs' }] });
    assert.equal(api.calls[2].path, library + 'playlists/p.1/tracks');
    await assert.rejects(api.run('mutate', 'append', args), /INVALID_RESPONSE/);
    for (const [route, values] of [
        ['create', { name: ' ' }],
        ['append', { ...args, pid: 'library-../escape' }],
        ['removeRating', { id: 'library-i.1', kind: 'song' }],
        ['addLibrary', { id: '1#' }],
        ['setFavorite', { kind: 'song', id: '1/' }],
        ['setFavorite', { kind: 'video', id: '1' }],
        ['setFavorite', { kind: 'playlist', id: '42' }],
        ['appendNative', args],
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

test('歌单导入只传递匹配字段，不传 SDK 原始播放参数', async () => {
    const row = resource('songs', '123', {
        name: 'Demo',
        artistName: 'Artist',
        albumName: 'Album',
        durationInMillis: 123000,
        isrc: 'ABC123',
        playParams: { id: '123', secret: 'private' },
    });
    const tracks = [row, resource('songs', 'not.catalog'), resource('albums', '124')];
    const api = fixture([{ data: tracks }, { results: { songs: { data: tracks } } }]);
    const first = await api.run('importTracks', 'isrc', { codes: ['ABC123', 'DEF456'] });
    const second = await api.run('importTracks', 'search', { term: 'Artist Demo' });
    assert.deepEqual(first, [
        {
            id: '123',
            title: 'Demo',
            artist: 'Artist',
            album: 'Album',
            duration: 123000,
            isrc: 'ABC123',
            playable: true,
        },
    ]);
    assert.deepEqual(first, second);
    assert.equal(api.calls[0].path, catalog + 'songs');
    assert.deepEqual(api.calls[0].params, { 'filter[isrc]': 'ABC123,DEF456' });
    assert.equal(api.calls[1].path, catalog + 'search');
    assert.deepEqual(api.calls[1].params, { types: 'songs', term: 'Artist Demo', limit: 15 });
});

test('同一套导入写入覆盖新建、批次、手动追加和喜爱，不主动重放 POST', async () => {
    const playlist = resource('library-playlists', 'p.test', { canEdit: true });
    const api = fixture([{ data: [playlist] }, {}, { data: [playlist] }, {}, {}, {}, new Error('TIMEOUT')]);
    const run = (action, params) => api.run('importTracks', action, params);
    assert.equal(await run('cloud', {}), true);
    const playlistID = await run('create', { name: 'Demo', description: 'Test' });
    assert.equal(playlistID, 'library-p.test');
    const ids = ['42', '17'];
    assert.equal(await run('append', { playlistID, ids }), true);
    assert.equal(await run('append', { playlistID, ids: ['43'], manual: true }), true);
    assert.equal(await run('favorite', { id: '44' }), true);
    assert.equal(await run('library', { ids }), true);
    await assert.rejects(run('append', { playlistID, ids }), /TIMEOUT/);
    assert.equal(api.calls.length, 7);
    assert.equal(api.calls[0].path, library + 'playlists');
    assert.deepEqual(api.calls[0].body, { attributes: { name: 'Demo', description: 'Test' } });
    assert.equal(api.calls[1].path, library + 'playlists/p.test/tracks');
    assert.deepEqual(api.calls[1].body, { data: ids.map((id) => ({ type: 'songs', id })) });
    assert.equal(api.calls[2].method, 'GET');
    assert.equal(api.calls[3].method, 'POST');
    assert.equal(api.calls[4].path, '/v1/me/favorites');
    assert.deepEqual(api.calls[4].params, { 'ids[songs]': '44' });
    assert.equal(api.calls[5].path, '/v1/me/library');
    assert.deepEqual(api.calls[5].params, { 'ids[songs]': '42,17' });
});

test('授权缺失、任务中断、非法标识、越界批次、只读歌单均不能触发写入', async () => {
    const anonymous = fixture([], false);
    await assert.rejects(anonymous.run('importTracks', 'cloud', {}), /AUTH/);
    const api = fixture([{ data: [resource('library-playlists', 'p.test', { canEdit: false })] }]);
    for (const [action, payload] of [
        ['create', { name: ' ' }],
        ['appendNative', {}],
        ['https://other.example', {}],
        ['isrc', { codes: ['#bad'] }],
        ['isrc', { codes: Array(26).fill('ABC') }],
        ['search', { term: '  ' }],
        ['library', { ids: Array(16).fill('42') }],
        ['library', { ids: [] }],
        ['favorite', { id: 'library-42' }],
        ['favorite', { id: '42/' }],
        ['append', { playlistID: 'library-../secret', ids: ['42'] }],
        ['append', { playlistID: 'p.test', ids: ['42'] }],
        ['append', { playlistID: 'library-p.test', ids: ['42'], manual: true }],
    ])
        await assert.rejects(api.run('importTracks', action, payload), /INVALID_RESPONSE|UNSUPPORTED/);
    api.controller.abort();
    await assert.rejects(api.run('importTracks', 'favorite', { id: '42' }), { name: 'AbortError' });
    assert.equal(anonymous.calls.length, 0);
    assert.equal(api.calls.length, 1);
    assert.equal(api.calls[0].method, 'GET');
});
