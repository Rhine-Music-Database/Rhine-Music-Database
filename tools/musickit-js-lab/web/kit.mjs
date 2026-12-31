import { catalogId, seconds } from '../../../Qt/community/MusicKitJS/web/sdk.mjs';
export * from '../../../Qt/community/MusicKitJS/web/sdk.mjs';

export function songRows(rows) {
    if (!Array.isArray(rows)) {
        throw new Error('INVALID_RESPONSE');
    }
    return rows
        .filter((item) => item?.attributes && ['songs', 'library-songs'].includes(item.type))
        .map((item) => ({
            catalogId: catalogId(item),
            title: String(item.attributes.name ?? '未命名歌曲'),
            artist: String(item.attributes.artistName ?? ''),
            duration: Math.max(0, Number(item.attributes.durationInMillis) || 0) / 1000,
        }));
}

export async function querySongs(music, term, signal) {
    const options = { fetchOptions: { signal } };
    if (term) {
        const { data } = await music.api.music(
            '/v1/catalog/{{storefrontId}}/search',
            { types: 'songs', term, limit: 12 },
            options,
        );
        if (!data?.results) {
            throw new Error('INVALID_RESPONSE');
        }
        return songRows(data.results.songs?.data ?? []);
    }
    if (!music.isAuthorized) {
        throw new Error('AUTHORIZATION_ERROR');
    }
    const { data } = await music.api.music(
        '/v1/me/library/songs',
        { include: 'catalog', limit: 12 },
        options,
    );
    return songRows(data?.data);
}

export async function libraryPlaylists(music, signal) {
    if (!music.isAuthorized) {
        throw new Error('AUTHORIZATION_ERROR');
    }
    const { data } = await music.api.music(
        '/v1/me/library/playlists',
        { limit: 12 },
        { fetchOptions: { signal } },
    );
    if (!Array.isArray(data?.data)) {
        throw new Error('INVALID_RESPONSE');
    }
    return data.data
        .filter((item) => item?.type === 'library-playlists' && validPlaylistId(item.id))
        .map((item) => ({ id: item.id, title: String(item.attributes?.name ?? '未命名歌单') }));
}

function validPlaylistId(id) {
    return typeof id === 'string' && /^[a-zA-Z0-9][a-zA-Z0-9_.-]{0,199}$/.test(id);
}

export async function playlistSongs(music, playlistId, signal) {
    if (!music.isAuthorized) {
        throw new Error('AUTHORIZATION_ERROR');
    }
    if (!validPlaylistId(playlistId)) {
        throw new Error('INVALID_RESPONSE');
    }
    const { data } = await music.api.music(
        '/v1/me/library/playlists/' + playlistId + '/tracks',
        { include: 'catalog', limit: 12 },
        { fetchOptions: { signal } },
    );
    return songRows(data?.data);
}

export async function prepare(music, songs, index) {
    if (!music.isAuthorized) {
        throw new Error('AUTHORIZATION_ERROR');
    }
    const wanted = songs[index]?.catalogId;
    if (!wanted) {
        throw new Error('CONTENT_UNAVAILABLE');
    }
    const ids = [
        ...new Set(
            songs
                .slice(index)
                .map((song) => song.catalogId)
                .filter(Boolean),
        ),
    ].slice(0, 4);
    // v3 can drop unplayable songs. Check what the SDK accepted before starting.
    const queue = await music.setQueue({ songs: ids, startPlaying: false });
    if (!queue?.items?.length) {
        throw new Error('NO_QUEUE');
    }
    if (catalogId(queue.items[0]) !== wanted) {
        throw new Error('FILTERED');
    }
    if (!music.isAuthorized) {
        throw new Error('AUTHORIZATION_ERROR');
    }
    return queue.items.length;
}

// An advancing clock is evidence, never a subscription or audibility check.
// Pauses, jumps, track changes and missing samples break the continuous run.
export class Progress {
    constructor() {
        this.reset();
    }
    reset() {
        this.run = 0;
        this.longest = 0;
        this.last = null;
        this.id = '';
        this.catalog = 0;
        this.duration = 0;
    }
    summary() {
        return {
            longestSeconds: Math.floor(this.longest),
            catalogSeconds: Math.round(this.catalog),
            playerSeconds: Math.round(this.duration),
        };
    }
    sample(id, position, playing, wall = performance.now() / 1000, catalog = 0, duration = 0) {
        if (id !== this.id) {
            this.reset();
        }
        this.id = id;
        this.catalog = seconds(catalog) || this.catalog;
        this.duration = seconds(duration) || this.duration;
        const dt = wall - this.last?.wall;
        const delta = position - this.last?.position;
        if (
            !playing ||
            !id ||
            !Number.isFinite(position) ||
            !this.last ||
            dt < 0 ||
            dt > 5 ||
            delta < -0.05 ||
            delta > dt + 0.8
        ) {
            this.run = 0;
            this.start = { wall, position };
        } else {
            this.run = Math.max(0, Math.min(position - this.start.position, wall - this.start.wall));
        }
        this.last = playing && id && Number.isFinite(position) ? { wall, position } : null;
        this.longest = Math.max(this.longest, this.run);
    }
}
