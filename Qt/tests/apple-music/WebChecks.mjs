import assert from 'node:assert/strict';
import { readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { normalize, query } from '../../community/MusicKitJS/web/catalog.mjs';

const dir = process.argv[2];
const { data } = JSON.parse(readFileSync(new URL('./MockLibrary.json', import.meta.url)));
const write = (file, document) => writeFileSync(join(dir, file), JSON.stringify(document));
write('web.catalog.json', { items: data.map(normalize).filter(Boolean) });

const ns = [];
const batch = 100;
for (let round = -1; round < 101; round++) {
    const start = process.hrtime.bigint();
    for (let i = 0; i < batch; i++) {
        assert.equal(normalize(data[0]).albumID, '9002');
    }
    const elapsed = Number(process.hrtime.bigint() - start);
    if (round >= 0) {
        ns.push(elapsed);
    }
}
write('web.normalize.json', { batch, ns });

// 服务器即使收到 limit=100 也可能只发回 50 条。每次精确检查游标、请求数、重复项和输出顺序。
for (const size of [0, 1, 49, 50, 51, 100, 101, 1000, 10000]) {
    const rows = Array.from({ length: size }, (_, i) => data[i % 2]);
    let calls = 0;
    const path = '/v1/me/library/playlists/p.a';
    const music = {
        isAuthorized: true,
        api: {
            async music(url, params) {
                if (calls++ === 0) {
                    assert.equal(url, path);
                    return { data: { data: [data[5]] } };
                }
                assert.equal(url, path + '/tracks');
                const offset = (calls - 2) * 50;
                assert.ok(offset < Math.max(1, size));
                assert.deepEqual(params, { limit: 100, offset, include: 'catalog' });
                const page = { data: rows.slice(offset, offset + 50) };
                if (offset + 50 < size) {
                    page.next = '/next';
                }
                return { data: page };
            },
        },
    };
    const [info, songs] = await query(music, 'detail', [normalize(data[5])], new AbortController().signal);
    assert.equal(calls, 1 + Math.max(1, Math.ceil(size / 50)), `missing page at ${size}`);
    assert.equal(info.hasGlobalId, true);
    assert.equal(songs.length, size);
    assert.deepEqual(
        songs.map((row) => row.id),
        rows.map((row) => row.id),
    );
    // 将真实 SDK 替身的分页输出送到应用使用的 C++ 层，核对过滤、重复项和曲序。
    write('web.detail.' + size + '.json', [info, songs]);
}

// 一页只有一个推荐组，组内歌曲数不能参与下一组的偏移计算。
for (const more of [false, true]) {
    const group = { relationships: { contents: { data: [data[0], data[1], data[0]] } } };
    const music = {
        isAuthorized: true,
        api: {
            async music(url, params) {
                assert.equal(url, '/v1/me/recommendations');
                assert.deepEqual(params, { offset: 10, limit: 10 });
                return { data: { data: [group], ...(more ? { next: '/next' } : {}) } };
            },
        },
    };
    const page = await query(music, 'discover', ['daily', 10], new AbortController().signal);
    assert.equal(page.more, more);
    assert.equal(page.rawCount, 1);
    assert.equal(page.items.length, 3);
    write('web.daily.' + Number(more) + '.json', page);
}
