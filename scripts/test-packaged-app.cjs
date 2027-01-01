const assert = require('node:assert/strict');
const test = require('node:test');
const { PackageLog } = require('./testing/package-log.cjs');

const marker = Buffer.from('Loading media backend "ffmpeg"');
const longOutput = Buffer.from('self-test passed\r\n'.repeat(1024));

test('打包自检跨 stderr 分块识别 FFmpeg，长日志不丢失启动结果', () => {
    for (let split = 0; split <= marker.length; split++) {
        const log = new PackageLog();
        log.append(marker.subarray(0, split));
        log.append(Buffer.concat([marker.subarray(split), longOutput]));
        log.append(longOutput);
        assert.equal(log.ffmpegLoaded, true, 'split=' + split);
        assert.equal(log.platformFailed, false);
    }
});

test('打包自检不接受其他媒体后端或不完整的 FFmpeg 标记', () => {
    const log = new PackageLog();
    log.append(Buffer.from('Loading media backend "other"\r\n'));
    log.append(marker.subarray(0, -1));
    assert.equal(log.ffmpegLoaded, false);
});

test('加载 FFmpeg 后仍识别跨块的 Qt 平台插件错误', () => {
    for (const verb of ['find', 'load']) {
        const log = new PackageLog();
        log.append(marker);
        log.append(Buffer.from('Could not ' + verb + ' the Qt plat'));
        log.append(Buffer.concat([Buffer.from('form plugin'), longOutput]));
        assert.equal(log.platformFailed, true);
    }
});
