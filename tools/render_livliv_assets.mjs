#!/usr/bin/env node
/*
 * Render LivLiv character states to PNG with the official player.
 *
 * This is an asset-generation tool, not a firmware dependency. Pass the
 * extracted @livliv-dev/player package directory, a directory containing the
 * character folders, the playwright-core package directory, and an output
 * directory:
 *
 *   node tools/render_livliv_assets.mjs \
 *     --player /tmp/livliv-render/site \
 *     --models /tmp/livliv-render/characters \
 *     --playwright /tmp/livliv-render/node_modules/playwright-core \
 *     --chrome "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" \
 *     --output /tmp/livliv-frames
 */

import fs from 'node:fs/promises';
import http from 'node:http';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const args = new Map();
for (let i = 2; i < process.argv.length; i += 2) {
  if (!process.argv[i].startsWith('--') || i + 1 >= process.argv.length) {
    throw new Error(`invalid argument: ${process.argv[i]}`);
  }
  args.set(process.argv[i].slice(2), process.argv[i + 1]);
}

for (const required of ['player', 'models', 'playwright', 'output']) {
  if (!args.has(required)) throw new Error(`missing --${required}`);
}

const playerRoot = path.resolve(args.get('player'));
const modelsRoot = path.resolve(args.get('models'));
const playwrightRoot = path.resolve(args.get('playwright'));
const outputRoot = path.resolve(args.get('output'));

const characters = [
  { id: 'd03', name: 'Nana' },
  { id: 'v03', name: 'Mira' },
  { id: 'v07', name: 'Stella' },
];
const renderSize = 288;

const states = [
  { id: 'Calm', expression: null, params: {} },
  {
    id: 'Blink',
    expression: null,
    params: { eyeLOpen: 0, eyeROpen: 0, eyeBallX: 0, eyeBallY: 0 },
  },
  { id: 'Happy', expression: 'smile', params: { smile: 1 } },
  {
    id: 'Speaking',
    expression: null,
    params: { mouthOpen: 0.9, vowel: 0.25, smile: 0.18 },
  },
  { id: 'Alert', expression: 'angry', params: {} },
  {
    id: 'Confident',
    expression: null,
    params: { angleY: 3, angleZ: 5, eyeBallX: 0.35, eyeBallY: 0.45, smile: 0.12 },
  },
];

const harness = `<!doctype html>
<html>
<meta charset="utf-8">
<style>
  html, body { margin: 0; width: ${renderSize}px; height: ${renderSize}px; background: transparent; overflow: hidden }
  canvas { display: block; width: ${renderSize}px; height: ${renderSize}px }
</style>
<canvas id="stage" width="${renderSize}" height="${renderSize}"></canvas>
<script type="module">
  import { Player, defaultParams } from '/dist/index.js';
  const player = new Player(document.getElementById('stage'), {
    idle: false,
    followPointer: false,
    maxPixelRatio: 1,
    autoplay: true,
  });
  player.view.head = true;
  player.view.zoom = 1.24;
  player.view.y = 0.04;
  window.player = player;
  window.defaultParams = defaultParams;
  window.rendererReady = true;
</script>
</html>`;

const mime = new Map([
  ['.html', 'text/html; charset=utf-8'],
  ['.js', 'text/javascript; charset=utf-8'],
  ['.json', 'application/json; charset=utf-8'],
  ['.webp', 'image/webp'],
  ['.png', 'image/png'],
]);

function safePath(root, urlPath) {
  const resolved = path.resolve(root, `.${decodeURIComponent(urlPath)}`);
  return resolved.startsWith(`${root}${path.sep}`) || resolved === root ? resolved : null;
}

const server = http.createServer(async (request, response) => {
  const urlPath = new URL(request.url, 'http://127.0.0.1').pathname;
  if (urlPath === '/harness.html') {
    response.writeHead(200, { 'content-type': mime.get('.html') });
    response.end(harness);
    return;
  }
  if (urlPath.startsWith('/dist/')) {
    const file = safePath(playerRoot, urlPath);
    if (!file) {
      response.writeHead(403);
      response.end();
      return;
    }
    try {
      const data = await fs.readFile(file);
      response.writeHead(200, { 'content-type': mime.get(path.extname(file)) ?? 'application/octet-stream' });
      response.end(data);
    } catch {
      response.writeHead(404);
      response.end();
    }
    return;
  }
  if (urlPath.startsWith('/characters/')) {
    const file = safePath(modelsRoot, urlPath.slice('/characters'.length));
    if (!file) {
      response.writeHead(403);
      response.end();
      return;
    }
    try {
      const data = await fs.readFile(file);
      response.writeHead(200, { 'content-type': mime.get(path.extname(file)) ?? 'application/octet-stream' });
      response.end(data);
    } catch {
      response.writeHead(404);
      response.end();
    }
    return;
  }
  response.writeHead(404);
  response.end();
});

await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
const address = server.address();
const origin = `http://127.0.0.1:${address.port}`;
const playwright = await import(pathToFileURL(path.join(playwrightRoot, 'index.js')).href);
const browser = await playwright.default.chromium.launch({
  executablePath:
    args.get('chrome') ??
    process.env.CHROME_PATH ??
    '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',
  headless: true,
});

try {
  await fs.mkdir(outputRoot, { recursive: true });
  const page = await browser.newPage({
    viewport: { width: renderSize, height: renderSize },
    deviceScaleFactor: 1,
  });
  page.on('console', (message) => {
    if (message.type() === 'error') console.error(`browser: ${message.text()}`);
  });
  await page.goto(`${origin}/harness.html`);
  await page.waitForFunction(() => window.rendererReady === true);

  for (const character of characters) {
    await page.evaluate(async ({ id }) => {
      await window.player.load(`/characters/${id}/model.json`);
    }, character);
    const directory = path.join(outputRoot, character.id);
    await fs.mkdir(directory, { recursive: true });

    for (const state of states) {
      await page.evaluate(({ expression, params }) => {
        const player = window.player;
        player.params = window.defaultParams();
        Object.assign(player.params, params);
        player.setExpression(expression);
        player.resize();
      }, state);
      await page.waitForTimeout(600);
      const dataUrl = await page.evaluate(() => window.player.snapshot());
      const png = Buffer.from(dataUrl.slice(dataUrl.indexOf(',') + 1), 'base64');
      const output = path.join(directory, `${character.id}-${state.id.toLowerCase()}.png`);
      await fs.writeFile(output, png);
      console.log(output);
    }
  }
} finally {
  await browser.close();
  await new Promise((resolve) => server.close(resolve));
}
