// The app's drawer (screen_manager/app/drawer/draw.mjs) for the tests beside this: a process of its own, started as the app
// starts it (face_drawer.py), over the preview that stands in web/src/wasm now. It reads the files of the editor's build,
// packed, as static/drawer.json names them (web/vite.config.ts packedFirmware), so here they are laid out for it: the job that
// rebuilds the preview runs these tests before the editor is built on it. The build's own files are drawn with in
// tests/test_face_drawer.py.
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { mkdirSync, mkdtempSync, readFileSync, realpathSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { createInterface } from 'node:readline';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { gzipSync } from 'node:zlib';

/** `ask(question)`: its answer. `end()`: how it went when the app went. */
export function appDrawer() {
  const here = dirname(fileURLToPath(import.meta.url)), script = join(here, '../../screen_manager/app/drawer/draw.mjs'), wasm = join(here, '../src/wasm');
  const built = realpathSync(mkdtempSync(join(tmpdir(), 'app-draws-')));
  mkdirSync(join(built, 'assets'));
  const packed = (from, name) => { writeFileSync(join(built, 'assets', name), gzipSync(readFileSync(join(wasm, from)), { level: 1 })); return `assets/${name}`; };
  const { profiles } = JSON.parse(readFileSync(join(wasm, 'renderer.json'), 'utf8'));
  writeFileSync(join(built, 'drawer.json'), JSON.stringify({
    firmware: Object.fromEntries(Object.entries({ full: 'firmware_preview', lite: 'firmware_preview_lite' }).map(([tier, name]) => [tier, { binary: packed(`${name}.wasm`, `${name}.bin`), script: packed(`${name}.js`, `${name}-script.bin`) }])),
    fonts: Object.fromEntries(profiles.map(({ key }) => [key, packed(`fonts/${key}.bin`, `fonts-${key}.bin`)])), profiles }));
  process.on('exit', () => rmSync(built, { recursive: true, force: true }));
  const drawer = spawn(process.execPath, ['--permission', '--disallow-code-generation-from-strings', `--allow-fs-read=${built}/*`, `--allow-fs-read=${dirname(script)}/*`, script, built],
    { stdio: ['pipe', 'pipe', 'inherit'], env: {} });
  const answers = createInterface({ input: drawer.stdout })[Symbol.asyncIterator]();
  let count = 0;
  return {
    async ask(question) {
      drawer.stdin.write(`${JSON.stringify({ ...question, id: ++count })}\n`);
      const { value, done } = await answers.next();
      assert.ok(!done, 'the drawer is there');
      const answer = JSON.parse(value);
      assert.equal(answer.id, count);
      assert.equal(answer.error, undefined);
      return answer;
    },
    end() { const ended = new Promise((done) => { drawer.on('exit', done); }); drawer.stdin.end(); return ended; },
  };
}
