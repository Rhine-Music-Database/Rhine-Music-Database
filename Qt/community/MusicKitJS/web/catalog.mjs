import { catalogId } from './sdk.mjs';

const catalog = '/v1/catalog/{{storefrontId}}/';
const library = '/v1/me/library/';
const types = { song: 'songs', artist: 'artists', album: 'albums', playlist: 'playlists' };
const kinds = new Map(Object.entries(types).map(([kind, type]) => [type, kind]));
const personal = { likedSongs: 'songs', likedAlbums: 'albums', userPlaylists: 'playlists' };
const integer = (value) => (Number.isSafeInteger(value) && value >= 0 ? value : 0);
const text = (value) => (typeof value === 'string' ? value.slice(0, 320) : '');
// Apple 的编辑歌单用 l 指定封面语言。只允许单个语言标签，不能透传其他查询参数。
const artworkLocale = /^\?l=[a-z]{2,3}(?:-[A-Za-z]{4})?(?:-[A-Za-z]{2}|-\d{3})?$/;

function check(condition) {
    if (!condition) {
        throw new Error('INVALID_RESPONSE');
    }
}

function validId(value) {
    return typeof value === 'string' && /^[a-zA-Z0-9][a-zA-Z0-9_.-]{0,199}$/.test(value);
}

function identifier(value) {
    check(validId(value));
    return value;
}

function artwork(template) {
    if (typeof template !== 'string' || template.length > 1024) {
        return '';
    }
    try {
        const url = new URL(template.replace('{w}', '1024').replace('{h}', '1024').replace('{f}', 'jpg'));
        if (
            url.protocol === 'https:' &&
            url.hostname.endsWith('.mzstatic.com') &&
            !url.username &&
            !url.password &&
            !url.port &&
            (!url.search || artworkLocale.test(url.search)) &&
            !url.hash
        ) {
            return url.href;
        }
    } catch {
        // 无效封面不影响曲目本身。
    }
    return '';
}

function credits(resource) {
    const rows = resource?.relationships?.artists?.data;
    const result = [];
    if (!Array.isArray(rows)) {
        return result;
    }
    for (const artist of rows) {
        if (!validId(artist?.id)) {
            continue;
        }
        result.push(artist);
        if (result.length === 10) {
            break;
        }
    }
    return result;
}

function applyArtists(fields, resource, related) {
    const direct = credits(resource);
    const mapped = related && credits(related);
    // 资料库的私有艺人编号不能用于目录跳转，仍保留其署名用于显示和歌词匹配。
    const artists = [];
    for (const artist of mapped?.length ? mapped : direct) {
        const id = artist.id;
        if (artist.type !== 'library-artists' && /^\d{1,24}$/.test(id)) {
            artists.push({ id, name: text(artist.attributes?.name) });
        }
    }
    if (mapped?.length) {
        // 目录和资料库使用不同的编号。多歌手时不按数组下标猜测两个关系的对应顺序。
        for (const artist of artists) {
            if (artist.name) {
                continue;
            }
            const match = direct.find((entry) => entry.id === artist.id);
            artist.name = text(match?.attributes?.name);
            if (!artist.name && artists.length === 1 && direct.length <= 1) {
                artist.name = text(direct[0]?.attributes?.name) || text(related?.attributes?.artistName);
            }
        }
    }
    fields.artists = artists;
    if (!fields.artist && fields.kind === 'song') {
        const names = direct.map((entry) => text(entry.attributes?.name)).filter(Boolean);
        fields.artist = text(
            (names.length ? names : fields.artists.map((entry) => entry.name).filter(Boolean)).join(', '),
        );
    }
}

// 只返回 Qt 列表所需的字段。绝不透传 Apple 的原始资源、播放参数、预览或媒体地址。
export function normalize(resource) {
    const attributes = resource?.attributes;
    const type = resource?.type;
    const raw = resource?.id;
    if (!attributes || typeof type !== 'string' || !validId(raw)) {
        return null;
    }
    const isLibrary = type.startsWith('library-');
    const kind = kinds.get(isLibrary ? type.slice('library-'.length) : type);
    if (!kind) {
        return null;
    }
    const related = resource.relationships?.catalog?.data?.[0];
    const catalogID = kind === 'song' ? catalogId(resource) : isLibrary ? '' : raw;
    const id = catalogID || (isLibrary ? 'library-' + raw : raw);
    const fields = {
        kind,
        id,
        title: text(attributes.name),
        artist: text(attributes.artistName || attributes.curatorName || related?.attributes?.artistName),
        album: text(attributes.albumName),
        duration: integer(attributes.durationInMillis),
        cover: artwork(attributes.artwork?.url ?? related?.attributes?.artwork?.url),
        trackCount: integer(attributes.trackCount ?? resource.relationships?.tracks?.meta?.total),
        date: text(attributes.releaseDate),
        description: text(
            attributes.description?.standard ||
                attributes.editorialNotes?.standard ||
                related?.attributes?.editorialNotes?.standard,
        ),
        isrc: text(attributes.isrc || related?.attributes?.isrc),
    };
    if (isLibrary) {
        fields.libraryId = raw;
        if (kind === 'album' || kind === 'playlist') {
            const mapped = related?.id || attributes.playParams?.catalogId;
            const pattern = kind === 'album' ? /^\d{1,24}$/ : /^pl\.[a-zA-Z0-9_.-]{1,197}$/;
            if (typeof mapped === 'string' && pattern.test(mapped)) fields.catalogId = mapped;
        }
    }
    const link = attributes.url || related?.attributes?.url;
    if (typeof link === 'string' && link.length <= 2048 && link.startsWith('https://music.apple.com/')) {
        fields.sourceUrl = link;
    }
    if (kind === 'song') {
        fields.catalogId = catalogID;
        if (isLibrary && !catalogID) {
            fields.emptyImport =
                !Object.keys(attributes.playParams ?? {}).length &&
                !attributes.artistName &&
                !attributes.albumName &&
                !attributes.artwork?.url &&
                Number.isSafeInteger(attributes.durationInMillis) &&
                attributes.durationInMillis >= 0;
        }
    }
    if (type === 'library-playlists') {
        if (typeof attributes.canEdit === 'boolean') fields.canEdit = attributes.canEdit;
        if (typeof attributes.isPublic === 'boolean') fields.isPublic = attributes.isPublic;
        fields.hasCatalog = attributes.hasCatalog === true;
        fields.hasGlobalId = Boolean(attributes.playParams?.globalId);
        fields.canAddTracks = attributes.canEdit === true;
        fields.lastModifiedDate = text(attributes.lastModifiedDate);
    }
    applyArtists(fields, resource, related);
    const album = related?.relationships?.albums?.data?.[0] ?? resource.relationships?.albums?.data?.[0];
    fields.albumID = validId(album?.id) ? (album.type === 'library-albums' ? 'library-' : '') + album.id : '';
    if (!fields.album) fields.album = text(album?.attributes?.name || related?.attributes?.albumName);
    if (kind === 'song') {
        const variants =
            Array.isArray(attributes.audioVariants) && attributes.audioVariants.length
                ? attributes.audioVariants
                : (related?.attributes?.audioVariants ?? attributes.audioVariants);
        if (Array.isArray(variants))
            fields.audioVariants = variants
                .filter((v) => typeof v === 'string' && v.length <= 64)
                .slice(0, 16);
    }
    return fields;
}

function hasNext(response, offset, total = integer(response.meta?.total)) {
    return response.data.length > 0 && Boolean(response.next || total > offset + response.data.length);
}

// 歌单、专辑和曲风要一次读完。只有首批带总数时仍按原始行数续读；
// 中途空页不能作为成功结果落盘。逐页展示的列表则保留空页终止语义。
function completeBatch(response, offset, previousTotal) {
    check(Array.isArray(response?.data));
    const total = integer(response.meta?.total ?? previousTotal);
    const rawCount = response.data.length;
    check(rawCount > 0 || (!response.next && offset >= total));
    return { rawCount, total, more: hasNext(response, offset, total) };
}

function page(response, offset, kind) {
    check(Array.isArray(response?.data));
    const rows = response.data;
    const items = rows.map(normalize).filter((value) => value && (!kind || value.kind === kind));
    const more = hasNext(response, offset);
    const total = Math.max(integer(response.meta?.total), offset + rows.length + Number(more));
    return { items, total, rawCount: rows.length, more };
}

function source(item) {
    check(item && Object.hasOwn(types, item.kind));
    const id = identifier(item.id);
    // 同专辑入口只传 albumID。映射成功的歌曲沿用目录详情，保留本地资料库身份。
    if (item.kind === 'song' && /^\d{1,24}$/.test(id)) return catalog + 'songs/' + id;
    if (item.libraryId || id.startsWith('library-')) {
        const libraryId = identifier(item.libraryId || id.slice(8));
        check(item.kind === 'song' || id === 'library-' + libraryId);
        return library + types[item.kind] + '/' + libraryId;
    }
    return catalog + types[item.kind] + '/' + id;
}

async function songBatch(read, ids) {
    check(Array.isArray(ids) && ids.length <= 100);
    const rows = [];
    const grouped = { catalog: [], library: [] };
    for (const value of ids) {
        const id = identifier(value);
        if (id.startsWith('library-')) {
            grouped.library.push(identifier(id.slice(8)));
        } else {
            check(/^\d{1,24}$/.test(id));
            grouped.catalog.push(id);
        }
    }
    for (const [key, group] of Object.entries(grouped)) {
        for (let index = 0; index < group.length; index += 25) {
            const query = { ids: group.slice(index, index + 25).join(',') };
            if (key === 'library') {
                query.include = 'catalog';
            } else {
                query.extend = 'audioVariants';
            }
            const data = await read((key === 'library' ? library : catalog) + 'songs', query);
            rows.push(...page(data, 0, 'song').items);
        }
    }
    const songs = new Map();
    for (const song of rows) songs.set(song.libraryId ? 'library-' + song.libraryId : song.id, song);
    return ids.map((id) => songs.get(id)).filter(Boolean);
}

// 喜爱歌曲合并本地增删后会从完整曲目重建 ID，不能只传首屏元数据。
async function detail(read, item) {
    const path = source(item);
    const fromLibrary = path.startsWith(library);
    const params = {};
    if (item.kind === 'song') {
        params.include = fromLibrary ? 'artists,albums,catalog' : 'artists,albums';
        if (!fromLibrary) {
            params.extend = 'audioVariants';
        }
    } else if (fromLibrary) {
        params.include = 'catalog';
    }
    const own = await read(path, params);
    const info = normalize(own?.data?.[0]);
    check(info && info.kind === item.kind);
    if (!fromLibrary && item.kind === 'song' && item.libraryId && info.id === item.id) {
        info.libraryId = identifier(item.libraryId);
    }
    if (info.kind === 'song' || info.kind === 'artist') {
        return [info, []];
    }
    const tracks = path + '/tracks';
    const songs = [];
    let offset = 0;
    let total = 0;
    let more;
    do {
        const query = { limit: 100, offset };
        if (fromLibrary) {
            query.include = 'catalog';
        } else {
            query['extend[songs]'] = 'audioVariants';
        }
        const batch = await read(tracks, query);
        const result = completeBatch(batch, offset, total);
        total = result.total;
        for (const row of batch.data) {
            const song = normalize(row);
            if (song?.kind === 'song') songs.push(song);
        }
        // 按原始记录数推进，绝不把服务返回的 next 当作可执行 URL。
        offset += result.rawCount;
        more = result.more;
        if (offset > 10000 || (more && offset === 10000)) {
            throw new Error('SIZE');
        }
    } while (more);
    return [info, songs];
}

async function discover(read, [tab, start, filter]) {
    const offset = integer(start);
    if (tab === 'recent') {
        return page(await read('/v1/me/recent/played/tracks', { offset, limit: 25 }), offset);
    }
    if (tab === 'daily') {
        const groups = await read('/v1/me/recommendations', { offset, limit: 10 });
        check(Array.isArray(groups?.data));
        // 外层偏移按推荐组计数。组内只允许续读当前组的 contents，不能直接请求 next。
        const resources = [];
        for (const row of groups.data) {
            let part = row.relationships?.contents;
            if (!part) continue;
            let cursor = 0;
            for (;;) {
                check(Array.isArray(part?.data));
                resources.push(...part.data);
                if (!part.next) break;
                const path = '/v1/me/recommendations/' + identifier(row.id) + '/contents';
                check(
                    typeof part.next === 'string' && part.next.startsWith(path + '?') && part.data.length > 0,
                );
                const query = new URLSearchParams(part.next.slice(path.length + 1));
                const offset = Number(query.get('offset'));
                const limit = Number(query.get('limit') ?? 25);
                check(integer(offset) === cursor + part.data.length && offset <= 10000);
                check(integer(limit) > 0 && limit <= 100);
                cursor = offset;
                part = await read(path, { offset, limit });
            }
        }
        const result = page({ data: resources }, offset);
        result.rawCount = groups.data.length;
        result.more = hasNext(groups, offset);
        // total、rawCount 和游标都按推荐组计。组内项目数只用于渲染。
        result.total = Math.max(integer(groups.meta?.total), offset + result.rawCount + Number(result.more));
        return result;
    }
    const charts = { albums: 'albums', charts: 'songs', playlists: 'playlists' };
    check(Object.hasOwn(charts, tab));
    const type = charts[tab];
    const parameters = { types: type, offset, limit: 25 };
    if (type === 'songs') {
        parameters['extend[songs]'] = 'audioVariants';
    }
    if (typeof filter === 'string' && /^genre:\d+$/.test(filter)) {
        parameters.genre = filter.slice(6);
    }
    try {
        const data = await read(catalog + 'charts', parameters);
        return page(data?.results?.[type]?.[0], offset);
    } catch (error) {
        const code = error?.response?.data?.errors?.[0]?.code ?? error?.code;
        if (
            parameters.genre &&
            Number(error?.response?.status ?? error?.status) === 404 &&
            String(code) === '40400'
        )
            return page({ data: [] }, offset);
        throw error;
    }
}

async function genres(read) {
    const rows = [];
    let offset = 0;
    let total = 0;
    while (offset < 500) {
        const batch = await read(catalog + 'genres', { offset, limit: 25 });
        const result = completeBatch(batch, offset, total);
        total = result.total;
        for (const row of batch.data) {
            if (/^\d+$/.test(row.id) && row.attributes?.name) {
                rows.push({ id: row.id, name: text(row.attributes.name) });
            }
        }
        if (!result.more) {
            break;
        }
        offset += result.rawCount;
    }
    return rows;
}

async function favorites(read, kind, ids) {
    check(Object.hasOwn(types, kind) && Array.isArray(ids) && ids.length <= 100);
    const wanted = ids.map(identifier).filter((id) => !id.startsWith('library-'));
    const states = {};
    for (let offset = 0; offset < wanted.length; offset += 25) {
        const data = await read(catalog + types[kind], {
            ids: wanted.slice(offset, offset + 25).join(','),
            extend: 'inFavorites',
        });
        check(Array.isArray(data?.data));
        for (const item of data.data) {
            const flag = item.attributes?.inFavorites;
            if (typeof flag === 'boolean' && wanted.includes(item.id)) {
                states[item.id] = flag ? 'subscribed' : 'not-subscribed';
            }
        }
    }
    return states;
}

// 只从 Qt 已有的明确操作映射到 Apple 接口。不代理任意 method、路径或请求体。
function writer(music, signal) {
    return async (path, query, body, method = 'POST') => {
        signal.throwIfAborted();
        if (!music.isAuthorized) {
            throw new Error('AUTH');
        }
        const fetchOptions = { method, signal };
        if (body) {
            fetchOptions.headers = { 'Content-Type': 'application/json' };
            fetchOptions.body = JSON.stringify(body);
        }
        const result = await music.api.music(path, query, { fetchOptions });
        return result?.data;
    };
}

function importCandidate(row) {
    if (row?.type !== 'songs' || typeof row.id !== 'string' || !/^\d{1,24}$/.test(row.id)) return [];
    const item = normalize(row);
    if (!item) return [];
    const { title, artist, album, duration, isrc } = item;
    const playable = Object.keys(row.attributes.playParams ?? {}).length > 0;
    return [{ id: row.id, title, artist, album, duration, isrc, playable }];
}

async function createPlaylist(write, payload) {
    const name = text(payload.name).trim();
    check(name && [...name].length <= 100);
    const attributes = { name };
    if (payload.description) attributes.description = text(payload.description);
    const result = await write(library + 'playlists', {}, { attributes });
    const row = result?.data?.[0];
    check(row?.type === 'library-playlists');
    identifier(row.id);
    return row;
}

async function appendTracks(write, read, pid, data, verify) {
    check(typeof pid === 'string' && pid.startsWith('library-'));
    const path = library + 'playlists/' + identifier(pid.slice(8));
    if (verify) {
        const playlist = normalize((await read(path, {}))?.data?.[0]);
        check(playlist?.id === pid && playlist.canAddTracks);
    }
    await write(path + '/tracks', {}, { data });
}

async function importTracks(music, read, [action, payload], signal) {
    signal.throwIfAborted();
    if (!music.isAuthorized) throw new Error('AUTH');
    check(payload && typeof payload === 'object' && !Array.isArray(payload));
    if (action === 'cloud') return true;
    if (action === 'isrc') {
        const codes = payload.codes;
        check(Array.isArray(codes) && codes.length > 0 && codes.length <= 25 && codes.every(validId));
        const result = await read(catalog + 'songs', { 'filter[isrc]': codes.join(',') });
        check(Array.isArray(result?.data));
        return result.data.flatMap(importCandidate);
    }
    if (action === 'search') {
        const term = text(payload.term).trim();
        check(term);
        const result = await read(catalog + 'search', { types: 'songs', term, limit: 15 });
        const songs = result?.results?.songs?.data ?? [];
        check(Array.isArray(songs));
        return songs.slice(0, 15).flatMap(importCandidate);
    }
    const write = writer(music, signal);
    if (action === 'create') {
        const row = await createPlaylist(write, payload);
        return 'library-' + row.id;
    }
    if (!['favorite', 'library', 'append'].includes(action)) throw new Error('UNSUPPORTED');
    const ids = action === 'favorite' ? [payload.id] : payload.ids;
    check(Array.isArray(ids) && ids.length > 0 && ids.length <= 15);
    check(ids.every((id) => typeof id === 'string' && /^\d{1,24}$/.test(id)));
    if (action === 'append') {
        await appendTracks(
            write,
            read,
            payload.playlistID,
            ids.map((id) => ({ id, type: 'songs' })),
            payload.manual,
        );
    } else {
        const path = action === 'favorite' ? '/v1/me/favorites' : '/v1/me/library';
        await write(path, { 'ids[songs]': ids.join(',') });
    }
    return true;
}

async function mutate(music, read, [action, values], signal) {
    const write = writer(music, signal);
    check(values && typeof values === 'object' && !Array.isArray(values));
    if (action === 'create') {
        const item = normalize(await createPlaylist(write, values));
        check(item);
        return { applied: true, item };
    }
    if (action === 'append') {
        const local = values.tracks?.startsWith('library-');
        const id = identifier(local ? values.tracks.slice(8) : values.tracks);
        check(local || /^\d{1,24}$/.test(id));
        await appendTracks(write, read, values.pid, [{ id, type: local ? 'library-songs' : 'songs' }], true);
        return true;
    }
    if (!['setFavorite', 'removeRating', 'addLibrary'].includes(action)) throw new Error('UNSUPPORTED');
    const id = identifier(values.id);
    const kind = action === 'addLibrary' ? 'song' : values.kind;
    check(Object.hasOwn(types, kind));
    check(kind === 'playlist' ? id.startsWith('pl.') && id.length > 3 : /^\d{1,24}$/.test(id));
    if (action === 'removeRating') {
        check(kind === 'song');
        await write('/v1/me/ratings/songs/' + id, {}, undefined, 'DELETE');
    } else {
        const path = action === 'setFavorite' ? '/v1/me/favorites' : '/v1/me/library';
        await write(path, { ['ids[' + types[kind] + ']']: id });
    }
    return true;
}

export async function query(music, operation, args, signal) {
    const read = async (path, parameters) => {
        if (path.startsWith('/v1/me/') && !music.isAuthorized) {
            throw new Error('AUTH');
        }
        signal.throwIfAborted();
        const response = await music.api.music(path, parameters, { fetchOptions: { signal } });
        signal.throwIfAborted();
        return response.data;
    };
    if (operation === 'importTracks') {
        return importTracks(music, read, args, signal);
    }
    if (operation === 'suggest') {
        const response = await read(catalog + 'search/hints', { term: text(args[0]), limit: 4 });
        return (response?.results?.terms ?? []).slice(0, 4).map(text);
    }
    if (operation === 'discover') {
        return discover(read, args);
    }
    if (operation === 'categories') {
        return genres(read);
    }
    if (operation === 'artistAlbums' || operation === 'trackPage') {
        const songs = operation === 'trackPage';
        const id = identifier(songs ? args[0].id : args[0]);
        const offset = integer(args[1]);
        const path = catalog + 'artists/' + id + (songs ? '/view/top-songs' : '/albums');
        const params = { limit: 25, offset };
        if (songs) {
            params['extend[songs]'] = 'audioVariants';
        }
        return page(await read(path, params), offset, songs ? 'song' : 'album');
    }
    if (operation === 'subscriptionStatus' || operation === 'likedState' || operation === 'mutate') {
        if (!music.isAuthorized) {
            throw new Error('AUTH');
        }
        if (operation === 'mutate') {
            return mutate(music, read, args, signal);
        }
        if (operation === 'likedState') {
            return favorites(read, 'song', args[0]);
        }
        const states = await favorites(read, args[0], [args[1]]);
        return states[args[1]] ?? 'unknown';
    }
    if (operation === 'search') {
        const [term, kind, offset] = args;
        check(typeof term === 'string' && term.trim() && term.length <= 100 && integer(offset) === offset);
        check(Object.hasOwn(types, kind));
        const type = types[kind];
        const params = { types: type, term, offset, limit: 20 };
        if (kind === 'song') {
            params['extend[songs]'] = 'audioVariants';
        }
        const response = await read(catalog + 'search', params);
        check(response?.results);
        return page(response.results[type] ?? { data: [] }, offset, kind);
    }
    if (Object.hasOwn(personal, operation)) {
        const offset = integer(args[0]);
        const params = { offset, limit: 50 };
        if (operation === 'likedSongs' || operation === 'likedAlbums') {
            params.include = 'catalog';
        }
        const result = page(await read(library + personal[operation], params), offset);
        if (operation === 'likedSongs') {
            // 和现有资料库页面一样单独询问喜爱状态。未返回标志时保留未知，不能把入库当作喜爱。
            const ids = result.items.map((item) => item.catalogId).filter(Boolean);
            try {
                result.favoriteStates = await favorites(read, 'song', [...new Set(ids)]);
            } catch {
                signal.throwIfAborted();
                if (!music.isAuthorized) {
                    throw new Error('AUTH');
                }
                // 喜爱标志不可用时仍展示已成功读取的资料库歌曲。
            }
        }
        return result;
    }
    if (operation === 'detail') {
        return detail(read, args[0]);
    }
    if (operation === 'songs') {
        return songBatch(read, args[0]);
    }
    throw new Error('UNSUPPORTED');
}
