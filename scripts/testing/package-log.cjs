// Qt 的后端初始化消息可能跨 stderr 分块，也可能早于大量自检输出。
class PackageLog {
    #tail = '';
    ffmpegLoaded = false;
    platformFailed = false;

    append(chunk) {
        const text = this.#tail + chunk.toString();
        this.ffmpegLoaded ||= text.includes('Loading media backend "ffmpeg"');
        this.platformFailed ||= /Could not (?:find|load) the Qt platform plugin/.test(text);
        // 仅为下一块保留足够拼接完整标记的尾部，原始日志仍由调用方输出。
        this.#tail = text.slice(-256);
    }
}

module.exports = { PackageLog };
