// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
// Adapted from LyricsKit (MxIris-LyricsX-Project), revision recorded in lyrics-source.json.
// Core only normalizes the neutral LRC format used by local files and the built-in source.
// Provider-specific wire formats (word timing, encoded translations, etc.) live in plugins.
const MAX_CONTENT_LENGTH = 1000000;

function cleanText(value) {
    return String(value || '')
        .replace(/&lt;/g, '<')
        .replace(/&gt;/g, '>')
        .replace(/&quot;/g, '"')
        .replace(/&apos;/g, "'")
        .replace(/&#(x[0-9a-f]+|\d+);/gi, (match, code) => {
            const point = code[0].toLowerCase() === 'x' ? parseInt(code.slice(1), 16) : Number(code);
            return point <= 0x10ffff ? String.fromCodePoint(point) : match;
        })
        .replace(/&amp;/g, '&')
        .replace(/\r\n?/g, '\n')
        .slice(0, MAX_CONTENT_LENGTH);
}

function parseTags(content) {
    const tags = {};
    for (const match of content.matchAll(/^\s*\[([a-z]+):([^\]\n]*)\]\s*$/gim)) {
        tags[match[1].toLowerCase()] ??= match[2].trim();
    }
    return tags;
}

const MAX_TIMESTAMP_LENGTH = 16;
// 多行首时间戳会复制整行逐词数据；整份歌词展开后的词总量设上限，超出的行退回行级时间轴，避免坏文件放大成数百 MB。
const MAX_EXPANDED_WORDS = 50000;
const ENHANCED_TIMESTAMP = /<([^<>]{1,16})>/y;

/** Convert a bounded LRC timestamp to integer milliseconds; null means it is plain text, not timing. */
function timestampMs(value) {
    if (value.length === 0 || value.length > MAX_TIMESTAMP_LENGTH) {
        return null;
    }
    const stamp = /^([-+]?\d+):(\d+)(?:[.:](\d+))?$/.exec(value);
    if (!stamp) {
        return null;
    }
    const total = Math.round(
        (Number(stamp[1]) * 60 + Number(stamp[2])) * 1000 + Number('0.' + (stamp[3] || '0')) * 1000,
    );
    return Number.isSafeInteger(total) ? total : null;
}

function enhancedTimestamps(value) {
    const stamps = [];
    let cursor = 0;
    while (cursor < value.length) {
        const open = value.indexOf('<', cursor);
        if (open < 0) {
            break;
        }
        ENHANCED_TIMESTAMP.lastIndex = open;
        const match = ENHANCED_TIMESTAMP.exec(value);
        if (!match) {
            cursor = open + 1;
            continue;
        }
        const time = match[1].startsWith('-') ? null : timestampMs(match[1]);
        if (time === null || time < 0) {
            cursor = open + 1;
            continue;
        }
        stamps.push({ start: open, end: open + match[0].length, time });
        cursor = open + match[0].length;
    }
    return stamps;
}

function stripEnhancedTimestamps(value) {
    const stamps = enhancedTimestamps(value);
    if (!stamps.length) {
        return value;
    }
    let text = '';
    let cursor = 0;
    for (const stamp of stamps) {
        text += value.slice(cursor, stamp.start);
        cursor = stamp.end;
    }
    return text + value.slice(cursor);
}

/** Keep visible text and word timing aligned after trimming only the line's outer whitespace. */
function parseEnhancedText(value, lineStartMs) {
    const stamps = enhancedTimestamps(value);
    if (!stamps.length) {
        return { text: value.trim(), words: [] };
    }
    const pieces = [];
    const lead = value.slice(0, stamps[0].start);
    if (lead) {
        pieces.push({ startMs: lineStartMs, endMs: stamps[0].time, text: lead });
    }
    for (let index = 0; index < stamps.length; index += 1) {
        const stamp = stamps[index];
        const end = index + 1 < stamps.length ? stamps[index + 1].start : value.length;
        const fragment = value.slice(stamp.end, end);
        if (fragment) {
            pieces.push({
                startMs: stamp.time,
                endMs: index + 1 < stamps.length ? stamps[index + 1].time : undefined,
                text: fragment,
            });
        }
    }
    let first = 0;
    let last = pieces.length - 1;
    while (first <= last) {
        pieces[first].text = pieces[first].text.trimStart();
        if (pieces[first].text) {
            break;
        }
        first += 1;
    }
    while (first <= last) {
        pieces[last].text = pieces[last].text.trimEnd();
        if (pieces[last].text) {
            break;
        }
        last -= 1;
    }
    const words = [];
    for (let index = first; index <= last; index += 1) {
        const piece = pieces[index];
        if (!piece.text.trim() && words.length) {
            words[words.length - 1].text += piece.text;
            continue;
        }
        const word = { startMs: piece.startMs, text: piece.text };
        if (piece.endMs !== undefined) {
            word.endMs = piece.endMs;
        }
        words.push(word);
    }
    return { text: words.map((word) => word.text).join(''), words };
}

function shiftWordTime(value, delta) {
    const shifted = value + delta;
    if (shifted <= 0) {
        return 0;
    }
    return Math.min(Number.MAX_SAFE_INTEGER, shifted);
}

/** Expand multi-timestamp LRC rows and keep empty lines as interlude boundaries. */
function parseLrc(input) {
    const content = cleanText(input);
    const lines = [];
    let expandedWords = 0;
    for (const row of content.split('\n')) {
        const match = /^\s*((?:\[[-+]?\d+:\d+(?:[.:]\d+)?\])+)(.*)$/.exec(row);
        if (!match) {
            continue;
        }
        const translation = /【(.*)】$/.exec(match[2]);
        const body = match[2].replace(/【.*】$/, '');
        const stamps = [...match[1].matchAll(/\[([^\]]+)\]/g)]
            .map((stamp) => timestampMs(stamp[1]))
            .filter((time) => time !== null);
        if (!stamps.length) {
            continue;
        }
        const baseMs = stamps[0];
        const base = parseEnhancedText(body, baseMs);
        for (const startMs of stamps) {
            let words = [];
            if (base.words.length && expandedWords + base.words.length <= MAX_EXPANDED_WORDS) {
                const delta = startMs - baseMs;
                words = base.words.map((word) => {
                    const shifted = { startMs: shiftWordTime(word.startMs, delta), text: word.text };
                    if (word.endMs !== undefined) {
                        shifted.endMs = shiftWordTime(word.endMs, delta);
                    }
                    return shifted;
                });
                expandedWords += words.length;
            }
            lines.push({ startMs, endMs: null, text: base.text, translation: translation?.[1] || '', words });
        }
    }
    return lines.sort((left, right) => left.startMs - right.startMs);
}

function attachTranslation(lines, translation) {
    const translated = parseLrc(translation);
    for (const line of lines) {
        if (!line.text) {
            continue;
        }
        let closest = null;
        let distance = 700;
        for (const candidate of translated) {
            const delta = Math.abs(line.startMs - candidate.startMs);
            if (candidate.text && delta < distance) {
                closest = candidate;
                distance = delta;
            }
        }
        if (closest) {
            line.translation = closest.text;
        }
    }
}

function isCreditLine(line, tags) {
    const text = line.text.trim();
    const role =
        /^(作词|作曲|编曲|制谱|演唱|制作人|录音棚|录音师|混音师|母带制作|民谣吉他|电吉他|手风琴|第一小提琴|第二小提琴|中提琴|大提琴|词|曲|lyrics by|composed by|written by|produced by|arranged by)(?:\s+[^:：]+)?\s*[:：]/i;
    if (role.test(text)) {
        return true;
    }
    const title = tags.ti?.trim();
    const artist = tags.ar?.trim();
    return !!title && !!artist && text === title + ' - ' + artist;
}

/**
 * Convert a neutral LRC payload into the public lyrics document.
 * `source` is only a document label; it must not select any platform-specific parser.
 */
function normalizeLyrics(source, body, metadata = {}) {
    const raw = body.response || body;
    if (raw.code !== undefined && ![0, 200].includes(raw.code)) {
        return { code: 502, message: '歌词来源暂不可用' };
    }
    const original = cleanText(
        raw.lrc?.lyric || (typeof raw.lrc === 'string' ? raw.lrc : '') || raw.lyric || raw.decodeContent || '',
    );
    const translation = cleanText(raw.tlyric?.lyric || raw.translation || '');
    const lines = parseLrc(original);
    attachTranslation(lines, translation);
    const tags = parseTags(original);
    tags.ti ||= metadata.title;
    tags.ar ||= metadata.artist;
    const filtered = lines.filter((line) => !isCreditLine(line, tags));
    const hasContent = filtered.some(
        (line) =>
            line.text &&
            !/^(作词|作曲|编曲|制作人|演唱|混音|录音)\s*[:：]/.test(line.text) &&
            !/^(纯音乐|此歌曲为没有填词的纯音乐)/.test(line.text),
    );
    const timed = hasContent && new Set(filtered.map((line) => line.startMs)).size > 1;
    const wordTimed = timed && filtered.some((line) => line.words.length > 0);
    let timing = 'none';
    if (wordTimed) {
        timing = 'word';
    } else if (timed) {
        timing = 'line';
    }
    const plainText = timed
        ? ''
        : stripEnhancedTimestamps(original)
              .replace(/^\[[a-z]+:.*\]\s*$/gim, '')
              .replace(/\[[^\]\n]+\]/g, '')
              .trim();
    const offsetMs = Number(tags.offset || 0);
    return {
        code: 200,
        document: {
            version: 1,
            source: String(source || 'local'),
            timing,
            offsetMs: Number.isFinite(offsetMs) && Math.abs(offsetMs) <= 10000 ? offsetMs : 0,
            lines: timed ? filtered : [],
            plainText,
        },
    };
}

module.exports = { parseLrc, normalizeLyrics };
