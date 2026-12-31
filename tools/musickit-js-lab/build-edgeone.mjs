// Upload only the public landing page and the Node.js handler. Never read credentials.
import { mkdirSync, writeFileSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import { checkIngress } from './check-ingress.mjs';

const dir = new URL('../../output/music-lab/', import.meta.url);
const name = 'Rhine-MusicKit-EdgeOne-Node-v5.zip';
// Do not prepare the deployment archive while the public endpoint accepts HTTP.
try {
    await checkIngress();
} catch {
    console.error('签发路径尚未确认强制 HTTPS。请先运行 node tools/musickit-js-lab/check-ingress.mjs。');
    process.exit(1);
}
mkdirSync(dir, { recursive: true });
const zip = execFileSync('zip', ['-q', '-X', '-', 'index.html', 'cloud-functions/api/musickit/token.js'], {
    cwd: new URL('edgeone/', import.meta.url),
    env: { PATH: '/usr/bin:/bin' },
});
writeFileSync(new URL(name, dir), zip);
console.log('output/music-lab/' + name);
