// Local developer utility. No dependency on the network, WebKit or the main app.
import { issueForOrigin } from './edgeone/cloud-functions/api/musickit/token.js';
import { readFileSync } from 'node:fs';
import { basename } from 'node:path';
import { pathToFileURL } from 'node:url';

export const origin = 'http://127.0.0.1:18769';

export function issue(team, keyId, pem, now = Math.floor(Date.now() / 1000)) {
    return issueForOrigin(team, keyId, pem.toString(), origin, now).developerToken;
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
    const [team, file, keyId] = process.argv.slice(2);
    if (process.stdout.isTTY || !team || !file || process.argv.length > 5) {
        console.error('用法：node token.mjs TEAM_ID /path/AuthKey_KEYID.p8 [KEY_ID] | pbcopy');
        process.exitCode = 2;
    } else {
        try {
            const kid = keyId ?? /^(?:musickit_)?AuthKey_([A-Z0-9]{10})\.p8$/.exec(basename(file))?.[1];
            process.stdout.write(issue(team, kid, readFileSync(file)));
        } catch {
            console.error('签发失败，请核对 Team ID、Key ID 和本机 Media Services 私钥。');
            process.exitCode = 1;
        }
    }
}
