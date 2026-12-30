import { build } from 'esbuild';
import { createHash } from 'node:crypto';
import { readFile, writeFile } from 'node:fs/promises';

// 只打包自维护的适配器。MusicKit 仍由 Apple 加载。页面内联脚本由 CSP 固定摘要校验。
const bundle = await build({
    entryPoints: ['web/bridge.mjs'],
    target: 'safari17',
    bundle: true,
    format: 'iife',
    legalComments: 'none',
    charset: 'utf8',
    write: false,
    minifyWhitespace: true,
});
const script = bundle.outputFiles[0].text;
const digest = createHash('sha256').update(script).digest('base64');
const page = await readFile('web/index.html', 'utf8');
await writeFile(
    process.argv[2],
    page.replace('__HASH__', digest).replace('__CODE__', () => script),
);
