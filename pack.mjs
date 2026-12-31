// Packs the built game into dist/, which ./publish.sh uploads to itch.io.
//
// Usage: node pack.mjs [address of the leaderboard]
import { createHash } from 'node:crypto';
import { cpSync, readdirSync, readFileSync, renameSync, rmSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { readTracks, ROOT } from './server/files.mjs';

process.chdir(fileURLToPath(ROOT));
const [server = ''] = process.argv.slice(2);
if (server && !/^https:\/\/[a-z0-9-]+(\.[a-z0-9-]+)+$/.test(server)) throw new Error(`Not an address like https://browser-racer.name.workers.dev: ${server}`);

// Everything but the page itself goes into a folder that is named after its contents.
// Browsers keep files for a while, and this way they never mix those of two versions.
rmSync('dist', { recursive: true, force: true });
cpSync('web', 'dist/files', { recursive: true });
rmSync('dist/files/index.html');
writeFileSync('dist/files/tracks.json', JSON.stringify({ leaderboard: server && `${server}/api/`, tracks: readTracks() }));
const hash = createHash('sha256');
for (const file of readdirSync('dist/files', { recursive: true, withFileTypes: true }).filter((entry) => entry.isFile())
  .map((entry) => `${entry.parentPath}/${entry.name}`).sort()) hash.update(file).update(readFileSync(file));
const version = hash.digest('hex').slice(0, 10);
renameSync('dist/files', `dist/${version}`);

// The page. It may also reach the leaderboard, and itch.io's own small script, which counts
// how often a game is played.
let html = readFileSync('web/index.html', 'utf8');
function change(from, to) {
  if (html.split(from).length !== 2) throw new Error(`web/index.html should contain this once: ${from}`);
  html = html.replace(from, () => to);
}
change(" 'wasm-unsafe-eval'", " 'wasm-unsafe-eval' https://static.itch.io");
change("connect-src 'self'", `connect-src 'self'${server && ` ${server}`} https://itch.io`);
for (const file of ['icon.png', 'style.css', 'main.js']) change(`="${file}"`, `="${version}/${file}"`);
writeFileSync('dist/index.html', html);

console.log(`Version ${version} is in dist/, ${server ? `with the leaderboard at ${server}` : 'WITHOUT a leaderboard: times stay on the player\'s computer'}`);
