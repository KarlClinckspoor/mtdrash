// Headless checks of the web build: the WASM core matches the native core,
// the audio worklet loads, keys reach the game, the layout fits phones.
// Saves screenshots for review.
// Usage: node tests/web_check.mjs FILE_OR_URL NATIVE_DUMP OUTDIR
import { createRequire } from 'module';
import fs from 'fs';
import path from 'path';

const require = createRequire(import.meta.url);
const { chromium, devices } = require('playwright');

let [target, nativeDump, outDir] = process.argv.slice(2);
const url = /^[a-z]+:/.test(target) ? target : 'file://' + path.resolve(target);
const native = fs.readFileSync(nativeDump, 'utf8').trim().split(' ');
const browser = await chromium.launch();
const results = [];
const ok = (name, cond, info = '') => {
  results.push(cond);
  console.log(`${cond ? 'ok  ' : 'FAIL'} ${name}${info ? '  (' + info + ')' : ''}`);
};

// 1. desktop: core equivalence, start, audio, keys
{
  const page = await browser.newPage({ viewport: { width: 1280, height: 860 } });
  const errors = [];
  page.on('pageerror', (e) => errors.push(String(e)));
  page.on('console', (m) => { if (m.type() === 'error') errors.push(m.text()); });
  await page.goto(url);
  await page.waitForFunction(() => window.__drash && window.__drash.core);
  const wasm = await page.evaluate((n) => {
    const c = window.__drash.core;
    c._api_reset();
    c._api_run(n);
    const hex = (p, len) => Array.from(c.HEAPU8.subarray(p, p + len), (b) => b.toString(16).padStart(2, '0')).join('');
    return [hex(c._api_screen(), 506), hex(c._api_colour(), 506), String(c._api_line()), String(c._api_level())];
  }, 900);
  ok('WASM core = native core after 900 jiffies: screen', wasm[0] === native[0]);
  ok('WASM core = native core after 900 jiffies: colour', wasm[1] === native[1]);
  ok('same BASIC line and level', wasm[2] === native[2] && wasm[3] === native[3], `line ${wasm[2]}, level ${wasm[3]}`);
  await page.evaluate(() => window.__drash.core._api_reset());

  // the synth's pitch: render each voice offline and count zero crossings
  const tones = await page.evaluate(async () => {
    const src = document.getElementById('vic-audio-src').textContent;
    const url = URL.createObjectURL(new Blob([src], { type: 'application/javascript' }));
    const VicSynth = new Function(src + '\nreturn VicSynth;')();
    URL.revokeObjectURL(url);
    const out = [];
    for (const [voice, reg, speed] of [[0, 0xF0, 4], [1, 0xE0, 3], [2, 0xF0, 2], [2, 0xC8, 2]]) {
      const synth = new VicSynth(48000, [[4, 15], [voice, reg]]);
      const d = new Float32Array(48000);
      synth.render(d, 0);
      let n = 0, peak = 0;
      for (let i = 4800; i < d.length; i++) {         // skip the filters' settling time
        if (d[i - 1] < 0 && d[i] >= 0) n++;
        peak = Math.max(peak, Math.abs(d[i]));
      }
      const a = (127 - (reg & 127)) || 128;            // (~reg & 127), 0 means 128
      out.push({ voice, reg, measured: n / 0.9, expected: 1022727 / (16 * (a << speed)), peak });
    }
    return out;
  });
  for (const t of tones)
    ok(`synth voice ${t.voice} reg $${t.reg.toString(16)}: ${t.measured.toFixed(1)} Hz`,
       Math.abs(t.measured - t.expected) / t.expected < 0.01 && t.peak > 0.05, `expected ${t.expected.toFixed(1)} Hz`);

  // the game's own music through the synth: first 25 s from power-on, saved as WAV
  const SR = 22050;
  const music = await page.evaluate(async (SR) => {
    const c = window.__drash.core;
    const src = document.getElementById('vic-audio-src').textContent;
    const VicSynth = new Function(src + '\nreturn VicSynth;')();
    const synth = new VicSynth(SR);
    c._api_reset();
    const hz = c._api_cpu_hz(), jiffy = c._api_jiffy_cycles() / hz;
    let t = 0, events = 0;
    for (let j = 0; j < 25 * 60; j++) {
      const n = c._api_run(1);
      const p = c._api_sound(), ev = [];
      for (let i = 0; i < n; i++)
        ev.push(c.HEAPU32[(p >> 2) + i * 2], c.HEAPU8[p + i * 8 + 4], c.HEAPU8[p + i * 8 + 5]);
      synth.message({ type: 'events', base: t, cpuHz: hz, events: ev });
      events += n;
      t += jiffy;
    }
    const out = new Float32Array(Math.floor(t * SR));
    synth.render(out, 0);
    c._api_reset();
    let sum = 0;
    for (const v of out) sum += v * v;
    return { events, rms: Math.sqrt(sum / out.length), samples: Array.from(out) };
  }, SR);
  ok('music events reach the synth', music.events > 200, `${music.events} register writes in 25 s`);
  ok('music is audible', music.rms > 0.01, `rms ${music.rms.toFixed(3)}`);
  {
    const pcm = Buffer.alloc(44 + music.samples.length * 2);
    pcm.write('RIFF', 0); pcm.writeUInt32LE(36 + music.samples.length * 2, 4); pcm.write('WAVEfmt ', 8);
    pcm.writeUInt32LE(16, 16); pcm.writeUInt16LE(1, 20); pcm.writeUInt16LE(1, 22);
    pcm.writeUInt32LE(SR, 24); pcm.writeUInt32LE(SR * 2, 28); pcm.writeUInt16LE(2, 32); pcm.writeUInt16LE(16, 34);
    pcm.write('data', 36); pcm.writeUInt32LE(music.samples.length * 2, 40);
    music.samples.forEach((v, i) => pcm.writeInt16LE(Math.max(-32768, Math.min(32767, Math.round(v * 32767))), 44 + i * 2));
    fs.writeFileSync(`${outDir}/music-first-25s.wav`, pcm);
  }

  await page.click('#start');
  await page.waitForFunction(() => window.__drash.running);
  const audio = await page.evaluate(() => [window.__drash.audioKind, window.__drash.audioState]);
  ok('sound running', audio[0] !== 'none' && audio[1] === 'running', `${audio[0]}, ${audio[1]}`);
  // title, maze generation, level 1: about 14 s on the VIC-20 (native core: 13.3-15 s)
  const t0 = Date.now();
  await page.waitForFunction(() => { const l = window.__drash.core._api_line(); return l >= 30000 && l < 31000; },
    null, { timeout: 60000, polling: 100 });
  const secs = (Date.now() - t0) / 1000;
  ok('reached the key loop in real time', secs > 11 && secs < 18, `${secs.toFixed(1)} s`);
  await page.waitForTimeout(500);
  await page.screenshot({ path: `${outDir}/desktop-level1.png` });
  for (const k of ['ArrowRight', 'ArrowRight', 'Enter', 'ArrowLeft']) {
    await page.keyboard.down(k);
    await page.waitForTimeout(100);
    await page.keyboard.up(k);
    await page.waitForTimeout(900);
  }
  await page.screenshot({ path: `${outDir}/desktop-after-keys.png` });
  const compass = await page.evaluate(() => {
    const c = window.__drash.core;
    return Array.from(c.HEAPU8.subarray(c._api_screen() + 220, c._api_screen() + 225));
  });
  // NORTH at the start; after right, right, walk, left the player faces EAST
  const word = String.fromCharCode(...compass.map((b) => b + 64));
  ok('keys reached the game (compass reads EAST)', word === 'EAST`', word);
  ok('no page errors', errors.length === 0, errors.join(' | '));
  await page.close();
}

// 2. phones, portrait and landscape: layout
for (const [name, opts] of [['phone-portrait', devices['Pixel 7']], ['phone-landscape', devices['Pixel 7 landscape']]]) {
  const ctx = await browser.newContext({ ...opts });
  const page = await ctx.newPage();
  await page.goto(url);
  await page.waitForFunction(() => window.__drash && window.__drash.core);
  await page.tap('#start');
  await page.waitForFunction(() => { const l = window.__drash.core._api_line(); return l >= 30000 && l < 31000; },
    null, { timeout: 60000, polling: 100 });
  const overflow = await page.evaluate(() => document.documentElement.scrollWidth > window.innerWidth
    || document.documentElement.scrollHeight > window.innerHeight + 1);
  ok(`${name}: fits the screen, no scrolling`, !overflow);
  const touch = await page.evaluate(() => document.body.classList.contains('touch'));
  ok(`${name}: touch controls shown`, touch);
  await page.tap('[data-key="29"]');               // turn right with the on-screen button
  await page.waitForTimeout(1500);
  const f = await page.evaluate(() => {
    const c = window.__drash.core;
    return String.fromCharCode(...Array.from(c.HEAPU8.subarray(c._api_screen() + 220, c._api_screen() + 224), (b) => b + 64));
  });
  ok(`${name}: on-screen button works (compass reads EAST)`, f === 'EAST', f);
  await page.screenshot({ path: `${outDir}/${name}.png` });
  await ctx.close();
}

// 3. replays of the recorded test games: each ends exactly where the C core's
//    run of the same recording ended (build/logic/<name>.c.json, last dump).
//    The countdown digits and the exit tile's colour depend on real time and
//    are masked, as in test_logic_vs_vice.py.
{
  const page = await browser.newPage({ viewport: { width: 1280, height: 900 } });
  await page.goto(url);
  await page.waitForFunction(() => window.__drash && window.__drash.core);
  const recs = await page.evaluate(() => JSON.parse(document.getElementById('replays').textContent).map((r) => r.id));
  ok('recorded games embedded', recs.length > 0, recs.join(' '));
  const logicDir = path.join(path.dirname(nativeDump), 'logic');
  for (const id of recs) {
    const cPath = path.join(logicDir, `${id}.c.json`);
    if (!fs.existsSync(cPath)) continue;
    const cDumps = JSON.parse(fs.readFileSync(cPath, 'utf8'));
    const want = cDumps[cDumps.length - 1];
    const t0 = Date.now();
    const got = await page.evaluate((id) => {
      const c = window.__drash.core;
      const rec = JSON.parse(document.getElementById('replays').textContent).find((r) => r.id === id);
      const buf = c._api_replay_buffer() >> 2;
      rec.keys.forEach((k, i) => { c.HEAP32[buf + i] = k; });
      c._api_replay_start(rec.keys.length);
      for (let i = 0; i < 2000000 && !c._api_replay_done(); i++) c._api_run(60);
      const hex = (p, len) => Array.from(c.HEAPU8.subarray(p, p + len), (b) => b.toString(16).padStart(2, '0')).join('');
      return { screen: hex(c._api_screen(), 506), colour: hex(c._api_colour(), 506), level: c._api_level(),
               lives: c._api_lives(), pos: c._api_replay_pos(), done: c._api_replay_done() };
    }, id);
    const mask = (hex, cells) => hex.replace(/../g, (h, i) => (cells.includes(i / 2) ? '..' : h));
    const sameScreen = mask(got.screen, [0xE3, 0xE4, 0xE5]) === mask(want.screen, [0xE3, 0xE4, 0xE5]);
    const sameColour = mask(got.colour, [0x22]) === mask(want.color, [0x22]);
    ok(`replay ${id}: ends on the same screen and colours as the test run`,
       got.done && sameScreen && sameColour && got.level === want.vars.LV && got.lives === want.vars.P,
       `level ${got.level}, lives ${got.lives}, ${((Date.now() - t0) / 1000).toFixed(1)} s`);
  }
  await page.evaluate(() => window.__drash.core._api_reset());

  // the UI: pick a game in Settings, watch, change speed, skip a level
  await page.click('#open-settings');
  await page.selectOption('#replay-pick', { index: recs.findIndex((r) => r.startsWith('bot2')) });
  await page.click('#replay-watch');
  await page.waitForFunction(() => !document.getElementById('replay-bar').hidden);
  await page.waitForTimeout(3000);
  const p1 = await page.evaluate(() => window.__drash.core._api_replay_pos());
  await page.click('[data-speed="8"]');
  await page.waitForFunction(() => window.__drash.core._api_level() >= 1 && window.__drash.core._api_line() >= 3000,
    null, { timeout: 60000 });
  const lv0 = await page.evaluate(() => window.__drash.core._api_level());
  await page.click('#rb-next');
  await page.waitForFunction((lv0) => window.__drash.core._api_level() !== lv0, lv0, { timeout: 60000 });
  await page.waitForTimeout(2500);
  const st = await page.evaluate(() => ({ pos: window.__drash.core._api_replay_pos(), lv: window.__drash.core._api_level(),
    text: document.getElementById('rb-stats').textContent }));
  ok('replay UI: watch, 8x speed, next level', st.pos > p1 && st.lv === lv0 + 1, `level ${lv0} -> ${st.lv}; ${st.text.replace(/\s+/g, ' ')}`);
  await page.screenshot({ path: `${outDir}/replay-desktop.png` });
  await page.close();

  const ctx = await browser.newContext({ ...devices['Pixel 7'] });
  const phone = await ctx.newPage();
  await phone.goto(url);
  await phone.waitForFunction(() => window.__drash && window.__drash.core);
  await phone.tap('#open-settings');
  await phone.tap('#replay-watch');
  await phone.waitForTimeout(16000);
  const overflow = await phone.evaluate(() => document.documentElement.scrollWidth > window.innerWidth
    || document.documentElement.scrollHeight > window.innerHeight + 1);
  ok('replay on a phone: fits the screen', !overflow);
  await phone.screenshot({ path: `${outDir}/replay-phone.png` });
  await ctx.close();
}
await browser.close();
process.exit(results.every(Boolean) ? 0 : 1);
