// 显式联网复验。只访问公开目录，在临时 WebKit 存储中检查未授权失败，不请求媒体或输出原始内容。
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { createInterface } from 'node:readline';
import { resolve } from 'node:path';

const app = process.argv[2];
assert(app?.endsWith('.app'), '请提供编译后的社区版 .app 路径');
const executable = resolve(app, 'Contents/Helpers/RhineMusicWebHost.app/Contents/MacOS/RhineMusicWebHost');
const host = spawn(executable, [], { stdio: ['pipe', 'pipe', 'ignore'] });
const exited = once(host, 'exit');
const lines = createInterface({ input: host.stdout })[Symbol.asyncIterator]();
let serial = 0;
const timer = setTimeout(() => host.kill(), 120000);
function send(op, options) {
    host.stdin.write(JSON.stringify({ v: 1, op, ...options }) + '\n');
}

async function request(op, args, expectedError = '') {
    const id = ++serial;
    send(op, { id, args, generation: 0 });
    const parts = [];
    let size = 0;
    let frame;
    for (;;) {
        const response = await lines.next();
        assert(!response.done, '宿主提前退出');
        assert(Buffer.byteLength(response.value) <= 1024 * 1024);
        frame = JSON.parse(response.value);
        assert.equal(frame.id, id);
        if (!Object.hasOwn(frame, 'part')) {
            assert.equal(size, 0);
            break;
        }
        assert.equal(frame.offset, size);
        const bytes = Buffer.from(frame.part, 'base64');
        size += bytes.length;
        assert(bytes.length && size <= 32 * 1024 * 1024);
        parts.push(bytes);
        if (frame.last) {
            frame = JSON.parse(Buffer.concat(parts).toString());
            break;
        }
    }
    assert(!/developerToken|musicUserToken|authorization:|eyJ[\w-]{12,}\./i.test(JSON.stringify(frame)));
    assert.equal(frame.id, id);
    assert.equal(frame.error ?? '', expectedError, op + ' 失败，错误类别 ' + (frame.error || '未知'));
    console.log(op, expectedError || 'OK');
    return frame.value;
}

try {
    send('init', { profile: '' });
    const first = await request('search', ['jazz', 'song', 0]);
    // 这里直接读取宿主，provider、key 和曲目 ID 列表由 Qt 目录层生成。
    const catalogSong = (item) =>
        item.kind === 'song' &&
        item.id === item.catalogId &&
        /^\d+$/.test(item.catalogId) &&
        !Object.hasOwn(item, 'provider') &&
        !Object.hasOwn(item, 'key');
    assert(first.items.length > 0 && first.items.every(catalogSong));
    assert(first.more && first.rawCount >= first.items.length);
    const next = await request('search', ['jazz', 'song', first.rawCount]);
    assert(next.items.length > 0);
    assert(next.items[0].id !== first.items[0].id);
    const songs = await request('songs', [first.items.slice(0, 2).map((item) => item.id)]);
    assert.equal(songs.length, 2);
    assert((await request('suggest', ['jazz'])).length > 0);
    const genres = await request('categories', []);
    assert(genres.length > 0);
    for (const tab of ['charts', 'playlists', 'albums']) {
        const { items } = await request('discover', [tab, 0, '']);
        assert(items.length > 0);
        if (tab === 'playlists') {
            const covers = items.filter((item) => item.cover).length;
            assert(covers >= items.length / 2, '大部分热门歌单缺少封面');
        }
        if (tab === 'charts') {
            assert(
                items.some((item) => item.audioVariants?.length),
                '歌曲榜未请求音质信息',
            );
        }
    }
    const albums = await request('search', ['jazz', 'album', 0]);
    const album = await request('detail', [albums.items[0]]);
    assert.equal(album.length, 2);
    assert.equal(album[0].kind, 'album');
    assert.equal(album[0].id, albums.items[0].id);
    assert(album[1].length > 0 && album[1].every(catalogSong));
    const artists = await request('search', ['jazz', 'artist', 0]);
    const artist = artists.items[0];
    assert((await request('artistAlbums', [artist.id, 0])).items.length > 0);
    assert((await request('trackPage', [artist, 0])).items.length > 0);
    await request('likedSongs', [0], 'AUTH');
    await request('account', [], 'AUTH');
    await request('unknown', [], 'UNSUPPORTED');
} finally {
    host.stdin.end();
    const [code] = await exited;
    clearTimeout(timer);
    assert.equal(code, 0);
}
