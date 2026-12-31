// The compiled physics and the tracks, read from the disk. Cloudflare has no disk, so
// running this file by itself writes the tracks to build/tracks.json for it.
import { createHash } from 'node:crypto';
import { existsSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

export const ROOT = new URL('../', import.meta.url);

if (!existsSync(new URL('build/sim.mjs', ROOT)) || !existsSync(new URL('web/game.js', ROOT)))
  throw new Error('The game has not been built yet. Run ./build.sh first.');
const { default: createSim } = await import('../build/sim.mjs');
const physics = readFileSync(new URL('build/sim.wasm', ROOT)), compiled = new WebAssembly.Module(physics);
export const openSim = () => createSim({ instantiateWasm(imports, done) { WebAssembly.instantiate(compiled, imports).then(done); } });

const sim = await openSim(), check = sim.cwrap('sim_load', 'string', ['string']);

// Every track in a folder. The mark stands for the track and the physics together, so it
// changes with either of them.
export const readTracks = (folder = 'tracks/') => readdirSync(new URL(folder, ROOT))
  .filter((file) => file.endsWith('.txt')).sort().map((file) => {
    const text = readFileSync(new URL(folder + file, ROOT), 'utf8'), problem = check(text);
    if (problem) throw new Error(`${folder}${file}: ${problem}`);
    const mark = createHash('sha256').update(physics).update(text).digest('hex').slice(0, 12);
    return { name: file.slice(0, -'.txt'.length), text, mark };
  });

if (process.argv[1] === fileURLToPath(import.meta.url))
  writeFileSync(new URL('build/tracks.json', ROOT), JSON.stringify(readTracks()));
