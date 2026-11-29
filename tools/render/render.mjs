#!/usr/bin/env node
/**
 * render.mjs - renders the simulator's scripted demo to numbered frames, one by one.
 *
 * The simulator page has an offline mode (?render=1) with no clock of its own: this script
 * steps it one frame at a time and takes a screenshot after each step, so the film is the same
 * on a fast machine and a slow one, and every frame is finished before it is saved.
 *
 *   node tools/render/render.mjs --out build/film                 # 1920x1080, 30 fps
 *   node tools/render/render.mjs --out build/film --shards 4      # four browsers side by side
 *   node tools/render/render.mjs --out build/film --from 30 --to 36
 *
 * Writes <out>/frames/000000.png ... and <out>/sounds.json: everything that made a noise, with
 * the time it happened (tools/audio/mix.py turns that list into the soundtrack).
 *
 * Needs Node 18+ and Playwright with Chromium. No GPU required (it is slower without one).
 *
 * SPDX-License-Identifier: MIT
 */
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import { createRequire } from 'node:module';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const simulator = path.resolve(here, '../../simulator');

function options(argv) {
  const out = { out: 'build/film', width: 1920, height: 1080, fps: 30, shards: 1, shard: null, from: null, to: null, query: '' };
  for (let i = 0; i < argv.length; i++) {
    const key = argv[i].replace(/^--/, '');
    if (!(key in out)) throw new Error(`unknown option ${argv[i]}`);
    const value = argv[++i];
    out[key] = typeof out[key] === 'number' || ['shard', 'from', 'to'].includes(key) ? Number(value) : value;
  }
  return out;
}

/** A static file server for the simulator directory, on a free local port. */
function serve(root) {
  const types = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.wasm': 'application/wasm', '.mp3': 'audio/mpeg', '.json': 'application/json' };
  const server = http.createServer((request, response) => {
    let file = path.normalize(path.join(root, decodeURIComponent(request.url.split('?')[0])));
    if (!file.startsWith(root)) { response.writeHead(403); response.end(); return; }
    if (file.endsWith(path.sep)) file = path.join(file, 'index.html');
    fs.readFile(file, (error, data) => {
      if (error) { response.writeHead(404); response.end(); return; }
      response.writeHead(200, { 'Content-Type': types[path.extname(file)] ?? 'application/octet-stream' });
      response.end(data);
    });
  });
  return new Promise((resolve) => server.listen(0, '127.0.0.1', () => resolve(server)));
}

/** Render frames [first, last) in this process. */
async function renderRange(opt, first, last, writeSounds) {
  const require = createRequire(import.meta.url);
  const { chromium } = require('playwright');
  const server = await serve(simulator);
  // Software WebGL is fine: the page is stepped, not played.
  const browser = await chromium.launch({ args: ['--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
  const page = await browser.newPage({ viewport: { width: opt.width, height: opt.height }, deviceScaleFactor: 1 });
  page.on('pageerror', (error) => { console.error(`[page] ${error.message}`); process.exitCode = 1; });
  const query = `render=1&w=${opt.width}&h=${opt.height}&fps=${opt.fps}${opt.query ? `&${opt.query}` : ''}`;
  await page.goto(`http://127.0.0.1:${server.address().port}/index.html?${query}`);
  await page.waitForFunction('window.simReady === true', null, { timeout: 120000 });
  await page.evaluate('document.fonts.ready');
  const info = await page.evaluate('demo.start()');
  const end = Math.min(last, info.frames);

  const frames = path.join(opt.out, 'frames');
  fs.mkdirSync(frames, { recursive: true });
  const sounds = [];
  // Everything before the first frame still has to happen - but it need not be drawn, except
  // for the last few frames: a browser's first paint of anything is not quite its second.
  if (first > 0) {
    const warmUp = Math.min(first, 3);
    sounds.push(...await page.evaluate(`(() => {
      const heard = [];
      for (let f = 0; f < ${first}; f++) heard.push(...demo.step(f >= ${first - warmUp}));
      return heard;
    })()`));
    await page.screenshot({ timeout: 600000 });  // makes the browser really draw them
  }
  const started = Date.now();
  for (let frame = first; frame < end; frame++) {
    sounds.push(...await page.evaluate('demo.step(true)'));
    await page.screenshot({ path: path.join(frames, `${String(frame).padStart(6, '0')}.png`), timeout: 600000 });
    const done = frame - first + 1;
    if (done % 30 === 0 || frame === end - 1) {
      const each = (Date.now() - started) / done;
      console.log(`frames ${first}-${end - 1}: ${done}/${end - first}, ${(each / 1000).toFixed(2)} s each, ${Math.round(each * (end - first - done) / 60000)} min left`);
    }
  }
  if (writeSounds) {
    // The list must cover the whole film, whatever part of it was drawn here.
    if (end < info.frames) {
      sounds.push(...await page.evaluate(`(() => { const heard = []; for (let f = ${end}; f < ${info.frames}; f++) heard.push(...demo.step(false)); return heard; })()`));
    }
    fs.writeFileSync(path.join(opt.out, 'sounds.json'), JSON.stringify({ fps: info.fps, frames: info.frames, duration: info.frames / info.fps, sounds }, null, 1));
  }
  await browser.close();
  server.close();
}

const opt = options(process.argv.slice(2));
const total = Math.round(54 * opt.fps);  // corrected by the page once it has loaded
const first = opt.from === null ? 0 : Math.round(opt.from * opt.fps);
const last = opt.to === null ? Number.MAX_SAFE_INTEGER : Math.round(opt.to * opt.fps);

if (opt.shard !== null || opt.shards <= 1) {
  // One browser: either the whole range, or slice number `shard` of `shards`.
  let from = first;
  let to = Math.min(last, total);
  if (opt.shard !== null) {
    const span = Math.min(last, total) - first;
    from = first + Math.floor(span * opt.shard / opt.shards);
    to = first + Math.floor(span * (opt.shard + 1) / opt.shards);
  }
  await renderRange(opt, from, opt.shard !== null ? to : last, opt.shard === null || opt.shard === 0);
} else {
  // Several browsers, each drawing its own slice of the film.
  const jobs = [];
  for (let shard = 0; shard < opt.shards; shard++) {
    const args = [fileURLToPath(import.meta.url), '--out', opt.out, '--width', opt.width, '--height', opt.height, '--fps', opt.fps, '--shards', opt.shards, '--shard', shard];
    if (opt.from !== null) args.push('--from', opt.from);
    if (opt.to !== null) args.push('--to', opt.to);
    if (opt.query) args.push('--query', opt.query);
    jobs.push(new Promise((resolve, reject) => {
      const child = spawn(process.execPath, args.map(String), { stdio: 'inherit' });
      child.on('exit', (code) => (code === 0 ? resolve() : reject(new Error(`shard ${shard} failed (${code})`))));
    }));
  }
  await Promise.all(jobs);
}
