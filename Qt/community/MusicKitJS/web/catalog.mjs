import { catalogId } from './sdk.mjs';

const provider = 'apple.web';
const catalog = '/v1/catalog/{{storefrontId}}/';
const library = '/v1/me/library/';
const types = { song: 'songs', artist: 'artists', album: 'albums', playlist: 'playlists' };
const personal = { likedSongs: 'songs', likedAlbums: 'albums', userPlaylists: 'playlists' };
const integer = (value) => (Number.isSafeInteger(value) && value >= 0 ? value : 0);
const text = (value) => (typeof value === 'string' ? value.slice(0, 320) : '');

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
        const url = new URL(template.replace('{w}', '600').replace('{h}', '600').replace('{f}', 'jpg'));
        if (
            url.protocol === 'https:' &&
            url.hostname.endsWith('.mzstatic.com') &&
            !url.username &&
            !url.password &&
            !url.port &&
            !url.search &&
            !url.hash
        ) {
            return url.href;
        }
    } catch {
        // 无效封面不影响曲目本身。
    }
    return '';
}

// 只返回 Qt 列表所需的字段。绝不透传 Apple 的原始资源、播放参数、预览或媒体地址。
export function normalize(resource) {
    const attributes = resource?.attributes;
    const type = resource?.type;
    if (!attributes || typeof type !== 'string' || !validId(resource.id)) {
        return null;
    }
    const isLibrary = type.startsWith('library-');
    const kind = Object.keys(types).find((name) => types[name] === type.replace(/^library-/, ''));
    if (!kind) {
        return null;
    }
    const raw = identifier(resource.id);
    const related = resource.relationships?.catalog?.data?.[0];
    const catalogID = kind === 'song' ? catalogId(resource) : isLibrary ? '' : raw;
    const id = catalogID || (isLibrary ? 'library-' + raw : raw);
    const fields = {
        kind,
        id,
        title: text(attributes.name),
        artist: text(attributes.artistName || attributes.curatorName),
        album: text(attributes.albumName),
        duration: integer(attributes.durationInMillis),
        cover: artwork(attributes.artwork?.url ?? related?.attributes?.artwork?.url),
        trackCount: integer(attributes.trackCount ?? resource.relationships?.tracks?.meta?.total),
        date: text(attributes.releaseDate),
        description: text(attributes.description?.standard),
        provider,
        key: provider + ':' + kind + ':' + id,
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
        if (!catalogID) {
            fields.description = '仅限资料库，未找到可播放的目录版本';
        }
    }
    if (type === 'library-playlists') {
        const favoriteNames = [
            '喜爱歌曲',
            '喜爱的歌曲',
            '喜愛歌曲',
            '喜愛的歌曲',
            '最愛歌曲',
            '最愛的歌曲',
            'Favorite Songs',
            'Favourite Songs',
        ];
        fields.appleFavorites =
            attributes.canEdit === false &&
            attributes.isPublic === false &&
            attributes.hasCatalog === true &&
            Boolean(attributes.playParams?.globalId) &&
            favoriteNames.includes(fields.title);
        if (fields.appleFavorites) {
            fields.title = '喜爱歌曲';
        }
        fields.canAddTracks = attributes.canEdit === true;
        fields.owned = fields.canAddTracks;
        fields.lastModifiedDate = text(attributes.lastModifiedDate);
    }
    const artists = resource.relationships?.artists?.data;
    fields.artists = (Array.isArray(artists) ? artists : [])
        .filter((artist) => validId(artist?.id))
        .slice(0, 10)
        .map((artist) => ({
            id: identifier(artist.id),
            name: text(artist.attributes?.name),
        }));
    fields.albumID = text(resource.relationships?.albums?.data?.[0]?.id);
    return fields;
}

function hasNext(response, offset) {
    const count = response.data.length;
    return count > 0 && Boolean(response.next || integer(response.meta?.total) > offset + count);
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
    if (item.libraryId) {
        const libraryId = identifier(item.libraryId);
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
            const data = await read((key === 'library' ? library : catalog) + 'songs', query);
            rows.push(...page(data, 0, 'song').items);
        }
    }
    const songs = new Map(rows.map((song) => [song.id, song]));
    return ids.map((id) => songs.get(id)).filter(Boolean);
}

// 喜爱歌曲合并本地增删后会从完整曲目重建 ID，不能只传首屏元数据。
async function detail(read, item) {
    const path = source(item);
    const own = await read(
        path,
        item.libraryId && ['song', 'album', 'playlist'].includes(item.kind) ? { include: 'catalog' } : {},
    );
    const info = normalize(own?.data?.[0]);
    check(info && info.kind === item.kind);
    // 详情可能省略列表中的系统歌单属性。只沿用同一资料库歌单的标记。
    if (item.appleFavorites === true && info.kind === 'playlist' && info.libraryId && info.id === item.id) {
        info.appleFavorites = true;
        info.title = '喜爱歌曲';
    }
    if (info.kind === 'song' || info.kind === 'artist') {
        return [info, [], []];
    }
    const tracks = path + '/tracks';
    const ids = [];
    const songs = [];
    let offset = 0;
    let more;
    do {
        const query = { limit: 100, offset };
        if (item.libraryId) {
            query.include = 'catalog';
        }
        const result = page(await read(tracks, query), offset, 'song');
        for (const song of result.items) {
            ids.push(song.id);
            songs.push(song);
        }
        // 按原始记录数推进，绝不把服务返回的 next 当作可执行 URL。
        offset += result.rawCount;
        more = result.more;
        if (offset > 10000 || (more && offset === 10000)) {
            throw new Error('SIZE');
        }
    } while (more);
    info.trackCount = ids.length;
    return [info, songs, ids];
}

function resolveLink(raw) {
    check(typeof raw === 'string' && raw.length <= 2048 && URL.canParse(raw));
    const link = new URL(raw);
    check(link.origin === 'https://music.apple.com' && !link.username && !link.password);
    const parts = link.pathname.split('/').filter(Boolean);
    const kind = parts[1];
    check(/^[a-z]{2}$/.test(parts[0]) && Object.hasOwn(types, kind));
    const track = kind === 'album' && link.searchParams.get('i');
    const id = identifier(track || parts.at(-1));
    check(kind === 'playlist' ? id.startsWith('pl.') : /^\d{1,24}$/.test(id));
    return { kind: track ? 'song' : kind, id };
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
        return result;
    }
    const charts = { albums: 'albums', charts: 'songs', playlists: 'playlists' };
    check(Object.hasOwn(charts, tab));
    const type = charts[tab];
    const parameters = { types: type, offset, limit: 25 };
    if (typeof filter === 'string' && /^genre:\d+$/.test(filter)) {
        parameters.genre = filter.slice(6);
    }
    const data = await read(catalog + 'charts', parameters);
    return page(data?.results?.[type]?.[0] ?? { data: [] }, offset);
}

async function genres(read) {
    const rows = [];
    let offset = 0;
    while (offset < 500) {
        const result = await read(catalog + 'genres', { offset, limit: 25 });
        check(Array.isArray(result?.data));
        for (const row of result.data) {
            if (/^\d+$/.test(row.id) && row.attributes?.name) {
                rows.push({ id: row.id, name: text(row.attributes.name) });
            }
        }
        if (!hasNext(result, offset)) {
            break;
        }
        offset += result.data.length;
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
async function mutate(music, read, [route, values], signal) {
    const write = async (path, query, body, method = 'POST') => {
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
    const addToLibrary = async (id) => {
        if (values.addToLibrary === true && values.inLibrary !== true && /^\d+$/.test(id)) {
            try {
                await write('/v1/me/library', { 'ids[songs]': id });
            } catch {
                // 主操作已经受理。告知用户刷新核对，防止误以为整次失败而重复添加。
                throw new Error('PARTIAL');
            }
        }
    };
    if (route === '/playlist/create') {
        const name = text(values.name).trim();
        check(name.length > 0 && name.length <= 100);
        const result = await write(library + 'playlists', {}, { attributes: { name } });
        const row = result?.data?.[0];
        check(row?.type === 'library-playlists');
        const item = normalize(row);
        check(item);
        return { applied: true, item };
    }
    if (route === '/playlist/tracks') {
        if (values.op !== 'add' || !values.pid?.startsWith('library-')) {
            throw new Error('UNSUPPORTED');
        }
        const path = library + 'playlists/' + identifier(values.pid.slice(8));
        const playlist = normalize((await read(path, {}))?.data?.[0]);
        check(playlist?.id === values.pid && playlist.canAddTracks);
        const librarySong = values.tracks?.startsWith('library-');
        const id = identifier(librarySong ? values.tracks.slice(8) : values.tracks);
        check(librarySong || /^\d+$/.test(id));
        await write(path + '/tracks', {}, { data: [{ id, type: librarySong ? 'library-songs' : 'songs' }] });
        if (!librarySong) {
            await addToLibrary(id);
        }
        return { applied: true };
    }
    const kinds = {
        '/like': 'song',
        '/playlist/subscribe': 'playlist',
        '/artist/sub': 'artist',
        '/album/sub': 'album',
    };
    if (!Object.hasOwn(kinds, route)) {
        throw new Error('UNSUPPORTED');
    }
    const kind = kinds[route];
    const id = identifier(values.id);
    if (id.startsWith('library-')) {
        throw new Error('NO_CATALOG');
    }
    check(kind === 'playlist' ? id.startsWith('pl.') : /^\d{1,24}$/.test(id));
    const remove = route === '/like' && values.like === false;
    if (remove) {
        await write('/v1/me/ratings/songs/' + id, {}, undefined, 'DELETE');
    } else {
        if (route === '/like' ? values.like !== true : values.t !== 1) {
            throw new Error('UNSUPPORTED');
        }
        await write('/v1/me/favorites', { ['ids[' + types[kind] + ']']: id });
        if (route === '/like') {
            await addToLibrary(id);
        }
    }
    // 202 仅表示受理。重试读取而不重放写操作，避免重复创建或重复追加。
    const expected = remove ? 'not-subscribed' : 'subscribed';
    for (const delay of [250, 750, 1500]) {
        await new Promise((resolve) => setTimeout(resolve, delay));
        signal.throwIfAborted();
        const states = await favorites(read, kind, [id]).catch(() => {
            throw new Error('UNCONFIRMED');
        });
        if (states[id] === expected) {
            return { state: expected };
        }
    }
    throw new Error('UNCONFIRMED');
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
    if (operation === 'resolveLink') {
        return resolveLink(args[0]);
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
        return page(await read(path, { limit: 25, offset }), offset, songs ? 'song' : 'album');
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
        const response = await read(catalog + 'search', { types: type, term, offset, limit: 20 });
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
