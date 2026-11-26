/*
 * VIC-20 (6560/6561) sound.
 *
 * Input: timestamped writes to $900A-$900E from the game core. Each tone
 * voice counts CPU cycles down from ((~reg & 127) or 128) << speed (speed 4,
 * 3, 2 for the three voices) and on each reload steps an 8-bit twisted-ring
 * register, giving a square wave at clock / (16 * reload). The noise voice
 * (speed 1) steps a 16-bit LFSR on each reload and its output register on
 * the LFSR's rising edge. The voices are summed, scaled by the volume
 * register, and filtered like the VIC-20 output stage (about 1.6 kHz
 * low-pass, 160 Hz high-pass).
 *
 * VicSynth is plain JavaScript. In an AudioWorklet it is wrapped in the
 * 'vic-sound' processor below; where worklets can't load (pages opened from
 * file://), main.js runs the same class in a ScriptProcessorNode.
 */
class VicSynth {
  constructor(sampleRate, writes) {
    this.sr = sampleRate;
    this.cpuHz = 1022727;
    this.queue = [];              // {t (seconds, audio clock), reg, val}, in time order
    this.gain = 1;
    this.lp = 0;
    this.hp = 0;
    this.reset();
    for (const [reg, val] of writes || []) this.write(reg, val);
  }

  message(m) {
    if (m.type === 'events') {
      this.cpuHz = m.cpuHz;
      const ev = m.events;
      for (let i = 0; i < ev.length; i += 3)
        this.queue.push({ t: m.base + ev[i] / m.cpuHz, reg: ev[i + 1], val: ev[i + 2] });
    } else if (m.type === 'reset') {
      this.queue.length = 0;
      this.reset();
    } else if (m.type === 'gain') {
      this.gain = m.value;
    }
  }

  reset() {
    this.reg = [0, 0, 0, 0];      // $900A-$900D
    this.volume = 0;              // $900E low nibble
    this.ctr = [1, 1, 1, 1];
    this.shift = [0, 0, 0, 0];
    this.out = [0, 0, 0, 0];
    this.lfsr = 0;
    this.lfsr0 = 0;
    this.frac = 0;
  }

  write(reg, val) {
    if (reg < 4) this.reg[reg] = val;
    else if (reg === 4) this.volume = val & 15;
  }

  reload(j) {
    let a = (~this.reg[j]) & 127;
    if (a === 0) a = 128;
    return a << [4, 3, 2, 1][j];
  }

  // advance one voice by n cycles; returns the sum of its output over them
  stepVoice(j, n) {
    let acc = 0;
    while (n >= this.ctr[j]) {
      const c = this.ctr[j];
      acc += this.out[j] * c;
      n -= c;
      this.ctr[j] = this.reload(j);
      const enabled = (this.reg[j] >> 7) & 1;
      if (j < 3) {
        const s = this.shift[j];
        this.shift[j] = ((s << 1) | ((((s >> 7) & 1) ^ 1) & enabled)) & 255;
        this.out[j] = this.shift[j] & 1;
      } else {
        const rising = (this.lfsr & 1) && !this.lfsr0;
        if (rising) {
          const s = this.shift[3];
          this.shift[3] = ((s << 1) | ((((s >> 7) & 1) ^ 1) & enabled)) & 255;
        }
        const g1 = ((this.lfsr >> 3) ^ (this.lfsr >> 12)) & 1;
        const g2 = ((this.lfsr >> 14) ^ (this.lfsr >> 15)) & 1;
        const g4 = (((g1 ^ g2) ^ 1) & enabled) ^ 1;
        this.lfsr0 = this.lfsr & 1;
        this.lfsr = ((this.lfsr << 1) | g4) & 0xFFFF;
        this.out[3] = this.shift[3] & enabled;
      }
    }
    acc += this.out[j] * n;
    this.ctr[j] -= n;
    return acc;
  }

  // fill out[] with samples starting at audio-clock time t0
  render(out, t0) {
    const sr = this.sr;
    const cps = this.cpuHz / sr;
    const lpb = (1 / sr) / (1 / sr + 1e-4);
    const hpb = (1 / sr) / (1 / sr + 1e-3);
    const q = this.queue;
    for (let i = 0; i < out.length; i++) {
      const t = t0 + i / sr;
      while (q.length && q[0].t <= t) {
        const e = q.shift();
        this.write(e.reg, e.val);
      }
      this.frac += cps;
      const n = Math.floor(this.frac);
      this.frac -= n;
      let acc = 0;
      for (let j = 0; j < 4; j++) acc += this.stepVoice(j, n);
      const x = n ? (acc / n) * 0.25 * (this.volume / 15) : 0;
      this.lp += lpb * (x - this.lp);
      this.hp += hpb * (this.lp - this.hp);
      // the game plays at volume 4 of 15: boost, with soft clipping for loud effects
      out[i] = Math.tanh((this.lp - this.hp) * 3.5) * this.gain;
    }
    // drop events that are hopelessly late (e.g. after a pause)
    while (q.length && q[0].t < t0 - 1) q.shift();
  }
}

if (typeof registerProcessor === 'function') {
  class VicSound extends AudioWorkletProcessor {
    constructor(options) {
      super();
      this.synth = new VicSynth(sampleRate, options && options.processorOptions && options.processorOptions.writes);
      this.port.onmessage = (e) => this.synth.message(e.data);
    }

    process(inputs, outputs) {
      const out = outputs[0];
      this.synth.render(out[0], currentTime);
      for (let c = 1; c < out.length; c++) out[c].set(out[0]);
      return true;
    }
  }
  registerProcessor('vic-sound', VicSound);
}
