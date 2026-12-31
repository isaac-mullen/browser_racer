// Packs the built game for the web:
//   dist/github-pages/            the site for GitHub Pages, which ./publish.sh puts there
//   dist/browser-racer-itch.zip   the file to upload to itch.io
// Both are the same game. They differ in what the page lets in: itch.io adds a small
// script of its own that counts how often a game is played.
//
// Usage: node pack.mjs [address of the leaderboard]
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { cpSync, mkdirSync, readdirSync, readFileSync, renameSync, rmSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { readTracks, ROOT } from './server/files.mjs';

process.chdir(fileURLToPath(ROOT));
const [server = ''] = process.argv.slice(2);
if (server && !/^https:\/\/[a-z0-9-]+(\.[a-z0-9-]+)+$/.test(server)) throw new Error(`Not an address like https://browser-racer.name.workers.dev: ${server}`);
const { homepage } = JSON.parse(readFileSync('package.json', 'utf8'));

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

// The page, with more addresses that it may reach and with more in its head.
function page({ scripts = '', connections = '', head = '' }) {
  let html = readFileSync('web/index.html', 'utf8');
  const change = (from, to) => {
    if (html.split(from).length !== 2) throw new Error(`web/index.html should contain this once: ${from}`);
    html = html.replace(from, () => to);
  };
  change(" 'wasm-unsafe-eval'", ` 'wasm-unsafe-eval'${scripts}`);
  change("connect-src 'self'", `connect-src 'self'${server && ` ${server}`}${connections}`);
  for (const file of ['icon.png', 'style.css', 'main.js']) change(`="${file}"`, `="${version}/${file}"`);
  change('</head>', `${head}</head>`);
  return html;
}

// What the page says between two bits of its text.
const tag = (from, to) => readFileSync('web/index.html', 'utf8').split(from)[1].split(to)[0];

mkdirSync('dist/github-pages');
cpSync(`dist/${version}`, `dist/github-pages/${version}`, { recursive: true });
writeFileSync('dist/github-pages/.nojekyll', '');       // GitHub should leave the files as they are
cpSync('promo/preview.png', 'dist/github-pages/preview.png');
// Some apps keep a picture for as long as its address stays the same, so a new one gets a new address.
const preview = `preview.png?${createHash('sha256').update(readFileSync('promo/preview.png')).digest('hex').slice(0, 10)}`;
writeFileSync('dist/github-pages/index.html', page({
  // What a chat shows when someone shares the link.
  head: Object.entries({
    'og:title': tag('<title>', '<'), 'og:description': tag('name="description" content="', '"'),
    'og:type': 'website', 'og:url': homepage, 'og:image': homepage + preview, 'twitter:card': 'summary_large_image',
  }).map(([name, content]) => `  <meta property="${name}" content="${content}">\n`).join(''),
}));

writeFileSync('dist/index.html', page({ scripts: ' https://static.itch.io', connections: ' https://itch.io' }));
execFileSync('python3', ['-I', '-m', 'zipfile', '-c', 'dist/browser-racer-itch.zip', 'dist/index.html', `dist/${version}`]);
rmSync('dist/index.html');
rmSync(`dist/${version}`, { recursive: true });

console.log(`Version ${version}, ${server ? `with the leaderboard at ${server}` : 'WITHOUT a leaderboard: times stay on the player\'s computer'}`);
console.log('  dist/github-pages/            for GitHub Pages');
console.log('  dist/browser-racer-itch.zip   for itch.io');
