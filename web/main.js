/*
 * Escape from Mt. Drash front end: paces the game core, draws the VIC-20
 * screen from its registers, feeds the sound worklet, and handles input.
 */
(() => {
  'use strict';

  // ---- VIC-20 display constants ------------------------------------------
  // NTSC palette (VICE "mike-ntsc" values)
  const PALETTE = [
    [0x00, 0x00, 0x00], [0xFF, 0xFF, 0xFF], [0xF9, 0x11, 0x37], [0x35, 0xF9, 0xF6],
    [0xFF, 0x3C, 0xC6], [0x3C, 0xED, 0xA9], [0x0F, 0x57, 0xF7], [0xFE, 0xE9, 0x63],
    [0xFB, 0x62, 0x44], [0xFB, 0xBF, 0xDE], [0xF3, 0xAC, 0xE5], [0xA8, 0xEA, 0xDD],
    [0xE6, 0xB8, 0xF7], [0xAB, 0xDD, 0xA4], [0x6A, 0xB3, 0xE7], [0xF7, 0xDA, 0xA5],
  ];
  // Visible frame in VIC pixels: the default 22x23 text window (176x184) at the
  // KERNAL's origin (36864=5, 36865=25), with border around it.
  const FRAME_W = 200, FRAME_H = 232;
  const TEXT_X0 = 12, TEXT_Y0 = 24;
  const ORIGIN_X0 = 5, ORIGIN_Y0 = 25;
  // VIC-20 NTSC pixels are 1.5 times as wide as tall: draw at 3x2 per pixel
  const SX = 3, SY = 2;

  // ---- keys ------------------------------------------------------------------
  const K = { RETURN: 13, RIGHT: 0x1D, DOWN: 0x11 };
  const KEYMAP = {
    Enter: K.RETURN, ArrowUp: K.RETURN, ' ': K.RETURN,
    ArrowRight: K.RIGHT, ArrowLeft: K.DOWN, ArrowDown: 88,
    x: 88, X: 88, b: 66, B: 66, t: 84, T: 84, s: 83, S: 83,
    z: 90, Z: 90, c: 67, C: 67,
  };

  // ---- state -------------------------------------------------------------------
  const $ = (id) => document.getElementById(id);
  const canvas = $('screen');
  const ctx = canvas.getContext('2d', { alpha: false });
  canvas.width = FRAME_W * SX;
  canvas.height = FRAME_H * SY;
  const frame = ctx.createImageData(FRAME_W, FRAME_H);
  const small = document.createElement('canvas');
  small.width = FRAME_W;
  small.height = FRAME_H;
  const sctx = small.getContext('2d');

  let core = null, mem = null, chargen = null;
  let audio = null, node = null, gainValue = 1;
  let running = false, paused = false, muted = false;
  let emuTime = 0;           // audio-clock time (s) the emulation has reached
  let wallBase = 0;          // used when audio is unavailable
  let jiffyS = 17035 / 1022727;
  let flashSeed = 1;
  const LATENCY = 0.08;
  const held = [];

  const THEMES = ['petscii', 'datasette', 'breadbox'];
  const settings = loadSettings();

  function loadSettings() {
    const d = { pal: 0, timer: 1, combat: 0, controls: 'auto', theme: 'petscii' };
    let s = d;
    try {
      s = Object.assign(d, JSON.parse(localStorage.getItem('drash-settings') || '{}'));
    } catch (e) { /* storage unavailable */ }
    if (!THEMES.includes(s.theme)) s.theme = 'petscii';   // earlier builds had other looks
    return s;
  }

  function saveSettings() {
    try { localStorage.setItem('drash-settings', JSON.stringify(settings)); } catch (e) { /* private mode */ }
  }

  // ---- core ----------------------------------------------------------------------
  async function loadCore() {
    core = await DrashCore();
    mem = () => core.HEAPU8;
    chargen = mem().slice(core._api_chargen(), core._api_chargen() + 2048);
    core._api_options(settings.pal, settings.timer, settings.combat);
    core._api_reset();
    jiffyS = core._api_jiffy_cycles() / core._api_cpu_hz();
  }

  function applyOptions() {
    core._api_options(settings.pal, settings.timer, settings.combat);
    jiffyS = core._api_jiffy_cycles() / core._api_cpu_hz();
  }

  function setKey() {
    if (core) core._api_key(held.length ? held[held.length - 1] : 0);
  }

  // The KERNAL scans the keyboard once per jiffy, so a press shorter than a
  // jiffy can be missed entirely. Quick taps are held for at least MIN_HOLD.
  const MIN_HOLD = 60;
  const pressedAt = new Map();

  function press(code) {
    if (!held.includes(code)) held.push(code);
    pressedAt.set(code, performance.now());
    setKey();
  }

  function release(code) {
    const since = performance.now() - (pressedAt.get(code) ?? -1e9);
    if (since < MIN_HOLD) {
      setTimeout(() => release(code), MIN_HOLD - since);
      return;
    }
    const i = held.indexOf(code);
    if (i >= 0) held.splice(i, 1);
    setKey();
  }

  // ---- audio -----------------------------------------------------------------------
  // The synth runs in an AudioWorklet where possible. Pages opened from
  // file:// can't load worklet modules in some browsers; then the same synth
  // runs on the main thread in a ScriptProcessorNode.
  async function startAudio() {
    const src = document.getElementById('vic-audio-src').textContent;
    try {
      audio = new (window.AudioContext || window.webkitAudioContext)({ latencyHint: 'interactive' });
    } catch (e) {
      console.warn('no audio', e);
      audio = null;
      return;
    }
    const urls = [
      () => URL.createObjectURL(new Blob([src], { type: 'application/javascript' })),
      () => 'data:application/javascript;base64,' + btoa(unescape(encodeURIComponent(src))),
    ];
    for (const mk of urls) {
      try {
        if (!audio.audioWorklet) break;
        await audio.audioWorklet.addModule(mk());
        const n = new AudioWorkletNode(audio, 'vic-sound', { outputChannelCount: [2] });
        n.connect(audio.destination);
        node = { post: (m) => n.port.postMessage(m), kind: 'worklet' };
        break;
      } catch (e) {
        console.info('worklet load failed, trying the next way', e && e.message);
      }
    }
    if (!node) {
      const VicSynth = new Function(src + '\nreturn VicSynth;')();
      const synth = new VicSynth(audio.sampleRate);
      const sp = audio.createScriptProcessor(1024, 0, 1);
      sp.onaudioprocess = (e) => synth.render(e.outputBuffer.getChannelData(0), e.playbackTime);
      sp.connect(audio.destination);
      node = { post: (m) => synth.message(m), kind: 'script-processor', keep: sp };
    }
    node.post({ type: 'gain', value: muted ? 0 : gainValue });
    if (audio.state !== 'running') await audio.resume();
  }

  function now() {
    return audio ? audio.currentTime : performance.now() / 1000 - wallBase;
  }

  // ---- main loop ---------------------------------------------------------------------
  function tick() {
    if (running && !paused) {
      const target = now() + LATENCY;
      let due = Math.floor((target - emuTime) / jiffyS);
      if (due > 30) {                       // tab was hidden or the device stalled: skip ahead
        emuTime = target - jiffyS;
        due = 1;
      }
      if (due > 0 && replay && (replay.done || replay.ff)) {
        // replay paused at its end, or fast-forwarding: no real-time pacing
        if (replay.ff && !replay.done) fastForward();
        emuTime += due * jiffyS;
      } else if (due > 0) {
        const fast = replay && replay.speed > 1;
        const n = core._api_run(fast ? due * replay.speed : due);
        if (replay && core._api_replay_done()) replayFinished();
        if (node && n && !fast) {
          const p = core._api_sound() >> 2;  // struct of 8 bytes: u32 offset, reg, val
          const u32 = core.HEAPU32, u8 = core.HEAPU8, base8 = core._api_sound();
          const ev = new Array(n * 3);
          for (let i = 0; i < n; i++) {
            ev[i * 3] = u32[p + i * 2];
            ev[i * 3 + 1] = u8[base8 + i * 8 + 4];
            ev[i * 3 + 2] = u8[base8 + i * 8 + 5];
          }
          node.post({ type: 'events', base: emuTime, cpuHz: core._api_cpu_hz(), events: ev });
        }
        emuTime += due * jiffyS;
      }
    }
    draw();
    if (replay) updateReplayBar();
    updateCounter();
    requestAnimationFrame(tick);
  }

  // ---- replays of recorded games (debug mode) ---------------------------------------
  // Each recording is one key per GET statement, as used by the VICE tests.
  const recordings = (() => {
    try { return JSON.parse(document.getElementById('replays').textContent); } catch (e) { return []; }
  })();
  let replay = null;          // { rec, speed, ff, done, level, lastStats }
  const KEYNAMES = { 13: 'RETURN', 29: 'CRSR →', 17: 'CRSR ↓', 88: 'X', 66: 'B', 84: 'T', 83: 'S', 90: 'Z', 67: 'C' };

  function resyncSound() {
    // after fast play the synth missed writes: send the registers as they are now
    if (!node) return;
    const p = core._api_sound_regs();
    const ev = [];
    for (let r = 0; r < 5; r++) ev.push(0, r, core.HEAPU8[p + r]);
    node.post({ type: 'reset' });
    node.post({ type: 'events', base: now() + LATENCY, cpuHz: core._api_cpu_hz(), events: ev });
    node.post({ type: 'gain', value: muted ? 0 : gainValue });
  }

  async function startReplay(rec) {
    if (!core) return;
    if (!running) await start();
    const buf = core._api_replay_buffer() >> 2;
    const n = Math.min(rec.keys.length, core._api_replay_max());
    for (let i = 0; i < n; i++) core.HEAP32[buf + i] = rec.keys[i];
    core._api_replay_start(n);
    applyOptions();
    replay = { rec, speed: 1, ff: false, done: false, level: 1, lastStats: 0 };
    if (node) node.post({ type: 'reset' });
    emuTime = now() + LATENCY;
    held.length = 0;
    setKey();
    if (paused) togglePause();
    document.body.classList.add('replay');
    $('replay-bar').hidden = false;
    $('rb-title').textContent = 'Replay · ' + rec.title;
    $('rb-takeover').hidden = true;
    $('rb-next').hidden = false;
    setSpeed(1);
  }

  function stopReplay(takeOver) {
    if (!replay) return;
    if (takeOver) {
      core._api_replay_continue();           // keep the game, hand it to the keyboard
      resyncSound();
      replay = null;
      document.body.classList.remove('replay');
      $('replay-bar').hidden = true;
      emuTime = now() + LATENCY;
    } else {
      restart();
    }
  }

  function setSpeed(s) {
    if (!replay) return;
    const was = replay.speed;
    replay.speed = s;
    for (const b of document.querySelectorAll('[data-speed]'))
      b.setAttribute('aria-pressed', String(Number(b.dataset.speed) === s));
    if (node) node.post({ type: 'gain', value: muted || s > 1 ? 0 : gainValue });
    if (s === 1 && was > 1) resyncSound();
  }

  function fastForward() {
    // run until the level changes (or the replay ends), within ~12 ms per frame
    const t0 = performance.now();
    if (node) node.post({ type: 'gain', value: 0 });
    while (performance.now() - t0 < 12) {
      core._api_run(60);
      if (core._api_replay_done()) { replayFinished(); break; }
      if (core._api_level() !== replay.ffFrom) { replay.ff = false; break; }
    }
    if (!replay.ff && replay.speed === 1) resyncSound();
    $('rb-next').disabled = replay.ff;
  }

  function replayFinished() {
    replay.done = true;
    replay.ff = false;
    if (node) node.post({ type: 'gain', value: 0 });
    $('rb-next').hidden = true;
    $('rb-takeover').hidden = false;
    $('rb-next').disabled = false;
  }

  function updateReplayBar() {
    const t = performance.now();
    if (t - replay.lastStats < 100) return;
    replay.lastStats = t;
    const pos = core._api_replay_pos(), len = core._api_replay_len();
    const k = core._api_replay_last_key();
    const key = k < 0 ? '—' : (KEYNAMES[k] || String.fromCharCode(k));
    const status = replay.done ? 'finished: Take over to play on from here'
      : replay.ff ? 'skipping to the next level…' : `${replay.speed}× speed`;
    $('rb-stats').innerHTML =
      `GET <b>${Math.min(pos, len)}</b> / ${len}   level <b>${core._api_level()}</b>   lives <b>${core._api_lives()}</b>\n` +
      `line <b>${core._api_line()}</b>   last key <b>${key}</b>   ${status}`;
  }

  for (const b of document.querySelectorAll('[data-speed]'))
    b.addEventListener('click', () => setSpeed(Number(b.dataset.speed)));
  $('rb-next').addEventListener('click', () => {
    if (!replay || replay.done) return;
    replay.ff = true;
    replay.ffFrom = core._api_level();
    $('rb-next').disabled = true;
  });
  $('rb-stop').addEventListener('click', () => stopReplay(false));
  $('rb-takeover').addEventListener('click', () => stopReplay(true));

  if (recordings.length) {
    const pick = $('replay-pick');
    recordings.forEach((r, i) => {
      const o = document.createElement('option');
      o.value = String(i);
      o.textContent = r.title;
      pick.appendChild(o);
    });
    const showDesc = () => {
      const r = recordings[Number(pick.value)];
      $('replay-desc').textContent = `${r.keys.length} keys: ${r.desc}.`;
    };
    pick.addEventListener('change', showDesc);
    showDesc();
    $('replay-watch').addEventListener('click', () => {
      dlg.close();
      startReplay(recordings[Number(pick.value)]);
    });
  } else {
    $('replays-section').hidden = true;
  }

  // ---- renderer ------------------------------------------------------------------------
  function draw() {
    if (!core) return;
    const u8 = core.HEAPU8;
    const vic = u8.subarray(core._api_vic(), core._api_vic() + 16);
    const scr = u8.subarray(core._api_screen(), core._api_screen() + 506);
    const col = u8.subarray(core._api_colour(), core._api_colour() + 506);
    const px = frame.data;

    const cols = vic[2] & 0x7F;
    const rows = (vic[3] >> 1) & 0x3F;
    const ox = TEXT_X0 + ((vic[0] & 0x7F) - ORIGIN_X0) * 4;
    const oy = TEXT_Y0 + (vic[1] - ORIGIN_Y0) * 2;
    const bg = vic[15] >> 4, border = vic[15] & 7, aux = vic[14] >> 4;
    const inverse = !(vic[15] & 8);
    const normal = vic[5] === 0xC0 && !(vic[2] & 0x80);   // screen $1000, ROM characters
    if (!normal) flashSeed = (flashSeed * 1103515245 + 12345) >>> 0;

    // border
    const bc = PALETTE[border];
    for (let i = 0; i < px.length; i += 4) {
      px[i] = bc[0]; px[i + 1] = bc[1]; px[i + 2] = bc[2]; px[i + 3] = 255;
    }
    const four = [bg, border, 0, aux];
    for (let r = 0; r < rows; r++) {
      for (let c = 0; c < cols; c++) {
        const idx = r * cols + c;
        let code, colour;
        if (normal) {
          code = idx < 512 ? scr[idx] ?? 32 : 32;
          colour = idx < 506 ? col[idx] : 1;
        } else {                                   // video matrix moved off RAM: garbage
          const h = Math.imul(idx + 1, 2654435761) ^ flashSeed;
          code = (h >>> 8) & 255;
          colour = (h >>> 20) & 15;
        }
        const multi = colour & 8;
        const fg = colour & 7;
        four[2] = fg;
        for (let y = 0; y < 8; y++) {
          const py = oy + r * 8 + y;
          if (py < 0 || py >= FRAME_H) continue;
          const bits = normal ? chargen[code * 8 + y]
            : ((Math.imul(code * 8 + y + 1, 40503) ^ flashSeed) >>> 4) & 255;
          for (let x = 0; x < 8; x++) {
            const pxx = ox + c * 8 + x;
            if (pxx < 0 || pxx >= FRAME_W) continue;
            let ci;
            if (multi) {
              ci = four[(bits >> (6 - (x & 6))) & 3];
            } else {
              const on = (bits >> (7 - x)) & 1;
              ci = (on ^ (inverse ? 1 : 0)) ? fg : bg;
            }
            const p = PALETTE[ci];
            const o = (py * FRAME_W + pxx) * 4;
            px[o] = p[0]; px[o + 1] = p[1]; px[o + 2] = p[2];
          }
        }
      }
    }
    sctx.putImageData(frame, 0, 0);
    ctx.imageSmoothingEnabled = false;
    ctx.drawImage(small, 0, 0, FRAME_W * SX, FRAME_H * SY);
  }

  // ---- input ------------------------------------------------------------------------------
  window.addEventListener('keydown', (e) => {
    if (e.target.closest && e.target.closest('dialog')) return;
    if (e.key === 'p' || e.key === 'P' || e.key === 'Escape') { togglePause(); e.preventDefault(); return; }
    if (e.key === 'm' || e.key === 'M') { toggleMute(); e.preventDefault(); return; }
    const code = KEYMAP[e.key];
    if (code === undefined || e.ctrlKey || e.metaKey || e.altKey) return;
    e.preventDefault();
    if (!running) { start(); return; }
    if (!e.repeat) press(code);
  });
  window.addEventListener('keyup', (e) => {
    const code = KEYMAP[e.key];
    if (code !== undefined) release(code);
  });
  window.addEventListener('blur', () => { held.length = 0; setKey(); });

  for (const b of document.querySelectorAll('[data-key]')) {
    const code = Number(b.dataset.key);
    const down = (e) => {
      e.preventDefault();
      if (!running) { start(); return; }
      b.setPointerCapture?.(e.pointerId);
      b.classList.add('down');
      press(code);
      if (navigator.vibrate) navigator.vibrate(8);
    };
    const up = (e) => {
      e.preventDefault();
      b.classList.remove('down');
      release(code);
    };
    b.addEventListener('pointerdown', down);
    b.addEventListener('pointerup', up);
    b.addEventListener('pointercancel', up);
    b.addEventListener('contextmenu', (e) => e.preventDefault());
  }

  // ---- controls ------------------------------------------------------------------------------
  function togglePause() {
    if (!running) return;
    paused = !paused;
    $('pause').setAttribute('aria-pressed', paused);
    $('pause').textContent = paused ? 'Resume' : 'Pause';
    $('paused').hidden = !paused;
    if (audio) paused ? audio.suspend() : audio.resume();
    if (!paused) {
      emuTime = now() + LATENCY;
      if (!audio) wallBase = performance.now() / 1000 - emuTime + LATENCY;
    }
    held.length = 0;
    setKey();
  }

  function toggleMute() {
    muted = !muted;
    $('mute').setAttribute('aria-pressed', muted);
    $('mute').textContent = muted ? 'Unmute' : 'Mute';
    if (node) node.post({ type: 'gain', value: muted ? 0 : gainValue });
  }

  function restart() {
    if (!core) return;
    if (replay) {                            // leave replay mode
      replay = null;
      document.body.classList.remove('replay');
      $('replay-bar').hidden = true;
      if (node) node.post({ type: 'gain', value: muted ? 0 : gainValue });
    }
    core._api_reset();
    applyOptions();
    if (node) node.post({ type: 'reset' });
    emuTime = now() + LATENCY;
    held.length = 0;
    setKey();
    if (paused) togglePause();
  }

  async function start() {
    if (running || !core) return;
    $('start').hidden = true;
    await startAudio();
    wallBase = performance.now() / 1000;
    emuTime = now() + LATENCY;
    running = true;
  }

  $('pause').addEventListener('click', togglePause);
  $('mute').addEventListener('click', toggleMute);
  $('restart').addEventListener('click', () => {
    if (confirm('Restart the game from the beginning?')) restart();
  });
  $('start').addEventListener('click', start);
  $('paused').addEventListener('click', togglePause);

  // settings dialog
  const dlg = $('settings');
  $('open-settings').addEventListener('click', () => {
    $('opt-pal').value = String(settings.pal);
    $('opt-timer').value = String(settings.timer);
    $('opt-combat').checked = !!settings.combat;
    $('opt-controls').value = settings.controls;
    $('opt-theme').value = settings.theme;
    dlg.showModal();
  });
  $('settings-form').addEventListener('submit', (e) => {
    if (e.submitter && e.submitter.value !== 'ok') return;
    settings.pal = Number($('opt-pal').value);
    settings.timer = Number($('opt-timer').value);
    settings.combat = $('opt-combat').checked ? 1 : 0;
    settings.controls = $('opt-controls').value;
    settings.theme = $('opt-theme').value;
    saveSettings();
    if (core) applyOptions();
    applyControls();
    applyTheme();
  });

  function applyControls() {
    const coarse = matchMedia('(pointer: coarse)').matches;
    const show = settings.controls === 'on' || (settings.controls === 'auto' && coarse);
    document.body.classList.toggle('touch', show);
  }
  applyControls();

  function applyTheme() {
    document.documentElement.dataset.theme = THEMES.includes(settings.theme) ? settings.theme : 'petscii';
  }
  applyTheme();

  // Datasette theme: the tape counter shows the level's countdown, or the
  // GET count while a recorded game plays
  let counterShown = '';
  function updateCounter() {
    if (settings.theme !== 'datasette' || !core) return;
    const v = replay ? core._api_replay_pos() % 1000 : core._api_timer();
    const txt = String(v).padStart(3, '0');
    if (txt === counterShown) return;
    counterShown = txt;
    const spans = $('counter').children;
    for (let i = 0; i < 3; i++) spans[i].textContent = txt[i];
  }

  document.addEventListener('visibilitychange', () => {
    if (document.hidden && running && !paused) togglePause();
  });

  loadCore().then(() => {
    $('start').disabled = false;
    $('start').querySelector('.label').textContent = 'Start';
    requestAnimationFrame(tick);
  }).catch((e) => {
    $('start').querySelector('.label').textContent = 'Failed to load';
    console.error(e);
  });

  // test hook (headless checks)
  window.__drash = { get core() { return core; }, start, press, release, get running() { return running; },
    setTheme(t) { settings.theme = t; applyTheme(); counterShown = ''; },
    get audioKind() { return node ? node.kind : 'none'; }, get audioState() { return audio ? audio.state : 'none'; } };
})();
