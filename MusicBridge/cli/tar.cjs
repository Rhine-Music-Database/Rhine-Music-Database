// 最小 tar.gz 解包器，仅用于终端环境自举 npm 运行时（不依赖 child_process/tar）。
// 支持 ustar、GNU longname、PAX path/linkpath、普通文件/目录/符号链接/硬链接。
const fs = require('node:fs');
const path = require('node:path');
const zlib = require('node:zlib');

const BLOCK_SIZE = 512;

function readString(buffer, start, length) {
    const slice = buffer.subarray(start, start + length);
    const end = slice.indexOf(0);
    return slice.subarray(0, end === -1 ? slice.length : end).toString('utf8');
}

function readNumber(buffer, start, length) {
    const first = buffer[start];
    if (first & 0x80) {
        let value = first & 0x7f;
        for (let index = 1; index < length; index += 1) {
            value = value * 256 + buffer[start + index];
        }
        return value;
    }
    const text = buffer
        .subarray(start, start + length)
        .toString('ascii')
        .replace(/\0.*$/, '')
        .trim();
    return text ? Number.parseInt(text, 8) || 0 : 0;
}

function parsePax(data) {
    const values = {};
    let offset = 0;
    while (offset < data.length) {
        const space = data.indexOf(0x20, offset);
        if (space < 0) break;
        const length = Number.parseInt(data.subarray(offset, space).toString('ascii'), 10);
        if (!Number.isFinite(length) || length <= 0) break;
        const end = offset + length;
        if (end > data.length) break;
        const record = data.subarray(space + 1, end - 1).toString('utf8');
        const separator = record.indexOf('=');
        if (separator > 0) {
            values[record.slice(0, separator)] = record.slice(separator + 1);
        }
        offset = end;
    }
    return values;
}

function normalizeEntryPath(raw, stripComponents) {
    let normalized = String(raw || '').replace(/\\/g, '/').replace(/^\.\/+/, '');
    if (!normalized || normalized === '.') return '';
    if (normalized.startsWith('/')) {
        throw new Error('tar 包含绝对路径');
    }
    const parts = normalized.split('/').filter((part) => part && part !== '.');
    if (parts.some((part) => part === '..')) {
        throw new Error('tar 包含路径穿越');
    }
    const sliced = parts.slice(Math.max(0, stripComponents));
    return sliced.join('/');
}

function ensureInside(root, target) {
    const resolvedRoot = path.resolve(root);
    const resolvedTarget = path.resolve(target);
    if (resolvedTarget !== resolvedRoot && !resolvedTarget.startsWith(resolvedRoot + path.sep)) {
        throw new Error('tar 条目越出目标目录');
    }
    return resolvedTarget;
}

/**
 * 解包 gzip tar 到 destination。
 * @param {Buffer} gzipBuffer npm registry tarball
 * @param {string} destination 目标目录
 * @param {{stripComponents?: number}} options
 */
function extractTarGz(gzipBuffer, destination, { stripComponents = 0 } = {}) {
    const archive = zlib.gunzipSync(gzipBuffer);
    const root = path.resolve(destination);
    fs.mkdirSync(root, { recursive: true });
    let offset = 0;
    let longName = '';
    let longLink = '';
    let pax = {};
    const globalPax = {};

    while (offset + BLOCK_SIZE <= archive.length) {
        const header = archive.subarray(offset, offset + BLOCK_SIZE);
        if (header.every((byte) => byte === 0)) break;
        const type = String.fromCharCode(header[156] || 48);
        const headerSize = readNumber(header, 124, 12);
        const size = ['x', 'g', 'L', 'K'].includes(type)
            ? headerSize
            : (pax.size !== undefined ? Number(pax.size) : headerSize);
        const dataStart = offset + BLOCK_SIZE;
        const dataEnd = dataStart + size;
        if (!Number.isFinite(size) || size < 0 || dataEnd > archive.length) {
            throw new Error('tar 数据被截断');
        }
        const data = archive.subarray(dataStart, dataEnd);
        offset = dataStart + Math.ceil(size / BLOCK_SIZE) * BLOCK_SIZE;

        if (type === 'L') {
            longName = readString(data, 0, data.length);
            continue;
        }
        if (type === 'K') {
            longLink = readString(data, 0, data.length);
            continue;
        }
        if (type === 'x') {
            Object.assign(pax, parsePax(data));
            continue;
        }
        if (type === 'g') {
            Object.assign(globalPax, parsePax(data));
            continue;
        }

        const name = readString(header, 0, 100);
        const prefix = readString(header, 345, 155);
        const linkName = readString(header, 157, 100);
        const rawPath = pax.path
            || globalPax.path
            || longName
            || (prefix ? `${prefix}/${name}` : name);
        const rawLink = pax.linkpath || globalPax.linkpath || longLink || linkName;
        const relative = normalizeEntryPath(rawPath, stripComponents);
        const mode = readNumber(header, 100, 8) & 0o777;

        longName = '';
        longLink = '';
        pax = {};
        if (!relative) continue;

        const target = ensureInside(root, path.join(root, relative));
        const parent = path.dirname(target);
        fs.mkdirSync(parent, { recursive: true });

        if (type === '5') {
            fs.mkdirSync(target, { recursive: true });
            if (mode) fs.chmodSync(target, mode);
        } else if (type === '0' || type === '\0') {
            fs.writeFileSync(target, data);
            fs.chmodSync(target, mode || 0o644);
        } else if (type === '2') {
            const linkTarget = path.resolve(parent, rawLink);
            ensureInside(root, linkTarget);
            if (fs.existsSync(target)) fs.rmSync(target, { recursive: true, force: true });
            fs.symlinkSync(rawLink, target);
        } else if (type === '1') {
            const sourceRelative = normalizeEntryPath(rawLink, stripComponents);
            if (sourceRelative) {
                const source = ensureInside(root, path.join(root, sourceRelative));
                if (fs.existsSync(source)) {
                    fs.copyFileSync(source, target);
                }
            }
        }
    }
    return root;
}

module.exports = {
    extractTarGz,
};
