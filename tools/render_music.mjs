// Render the songs extracted by tools/extract_music.py to WAV through the
// web build's VIC-20 sound model (web/vic-audio.js), at the game's volume.
// Output contains Sierra's music: keep it in play/ (git-ignored).
//   node tools/render_music.mjs play/music [loops]
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const ctx = {};
vm.createContext(ctx);
vm.runInContext(fs.readFileSync(path.join(here, '../web/vic-audio.js'), 'utf8') +
  '\nthis.VicSynth = VicSynth;', ctx);

const dir = process.argv[2];
const loops = +(process.argv[3] || 1);
const SR = 44100;
for (let pf = 1; pf <= 7; pf++) {
  const f = path.join(dir, `song${pf}.writes.json`);
  if (!fs.existsSync(f)) continue;
  const { jiffy_cycles, cpu_hz, length, writes } = JSON.parse(fs.readFileSync(f, 'utf8'));
  const synth = new ctx.VicSynth(SR, [[4, 4]]);   // the loader's POKE 36878,4
  synth.volume = 4;
  synth.cpuHz = cpu_hz;
  const jt = jiffy_cycles / cpu_hz;
  for (let k = 0; k < loops; k++)
    for (const [j, reg, val] of writes)
      synth.queue.push({ t: (k * (length + 1) + j) * jt, reg, val });
  // the player silences all voices for one jiffy when a song restarts
  const secs = loops * (length + 1) * jt + 0.3;
  const n = Math.ceil(secs * SR);
  const out = new Float32Array(n);
  const blk = 128;
  for (let i = 0; i < n; i += blk) synth.render(out.subarray(i, Math.min(n, i + blk)), i / SR);
  const buf = Buffer.alloc(44 + n * 2);
  buf.write('RIFF', 0); buf.writeUInt32LE(36 + n * 2, 4); buf.write('WAVE', 8);
  buf.write('fmt ', 12); buf.writeUInt32LE(16, 16); buf.writeUInt16LE(1, 20); buf.writeUInt16LE(1, 22);
  buf.writeUInt32LE(SR, 24); buf.writeUInt32LE(SR * 2, 28); buf.writeUInt16LE(2, 32); buf.writeUInt16LE(16, 34);
  buf.write('data', 36); buf.writeUInt32LE(n * 2, 40);
  for (let i = 0; i < n; i++) buf.writeInt16LE(Math.max(-32767, Math.min(32767, Math.round(out[i] * 32767))), 44 + i * 2);
  fs.writeFileSync(path.join(dir, `song${pf}.wav`), buf);
  console.log(`song${pf}.wav ${secs.toFixed(1)} s`);
}
