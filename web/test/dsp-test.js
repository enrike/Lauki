// Banco de pruebas del DSP: simula AudioWorkletGlobalScope en Node.
const fs = require('fs'), path = require('path');
const SR = +(process.env.SR || 44100);
const PARAMS = [
  { id: 'masterVolume', min: -60, max: 6, def: 0 },
  { id: 'pitchMin', min: -36, max: 36, def: -12 },
  { id: 'pitchMax', min: -36, max: 36, def: 12 },
  { id: 'loopXfade', min: 0, max: 1, def: 0 },
];
let Proc;
const posted = [];
const scope = {
  PARAMS, sampleRate: SR,
  AudioWorkletProcessor: class { constructor() { this.port = { postMessage: (m) => posted.push(m), onmessage: null }; } },
  registerProcessor: (n, c) => { Proc = c; },
};
// El DSP se extrae del propio HTML (única fuente de verdad)
const html = fs.readFileSync(path.join(__dirname, '..', 'lauki.html'), 'utf8');
const src = html.match(/<script type="text\/plain" id="lauki-dsp">([\s\S]*?)<\/script>/)[1];
new Function(...Object.keys(scope), src)(...Object.values(scope));

function mk(params = {}) {
  const p = new Proc();
  const prm = {}; for (const d of PARAMS) prm[d.id] = new Float32Array([params[d.id] ?? d.def]);
  p.cmd = (m) => p.q.push(m);
  p.prm = prm;
  p.render = (frames) => { const L = new Float32Array(frames), R = new Float32Array(frames);
    for (let o = 0; o < frames; o += 128) { const l = new Float32Array(128), r = new Float32Array(128);
      p.process([], [[l, r]], prm); L.set(l.subarray(0, Math.min(128, frames - o)), o); R.set(r.subarray(0, Math.min(128, frames - o)), o); }
    return [L, R]; };
  return p;
}
const pad = (slot, o = {}) => [slot, o.x ?? 0, o.y ?? 0, o.vol ?? 0, o.loop ?? 0, o.rev ?? 0, o.retrig ?? 0, o.ts ?? 0, o.te ?? 1, o.smp ?? 1];
const sine = (f, sr, sec) => Float32Array.from({ length: Math.round(sr * sec) }, (_, i) => Math.sin(2 * Math.PI * f * i / sr));
const dc = (v, n) => new Float32Array(n).fill(v);
let fails = 0;
const ok = (c, msg, extra = '') => { console.log((c ? 'OK  ' : 'FAIL') + ' ' + msg + (extra ? '  ' + extra : '')); if (!c) fails++; };
const near = (a, b, tol) => Math.abs(a - b) <= tol;
const zc = (a, from, to) => { let n = 0; for (let i = from + 1; i < to; i++) if (a[i - 1] < 0 && a[i] >= 0) n++; return n; };
const maxJump = (a, from, to) => { let m = 0; for (let i = from + 2; i < to; i++) { const d2 = Math.abs(a[i] - 2 * a[i - 1] + a[i - 2]); if (d2 > m) m = d2; } return m; };

// 1. Ley de pan mono y estéreo
{ const p = mk(); p.cmd({ t: 'smp', id: 1, ch: [dc(1, SR)], sr: SR }); p.cmd({ t: 'pads', list: [pad(0)] }); p.cmd({ t: 'trig', slot: 0, force: 1 });
  const [L, R] = p.render(4096); ok(near(L[4000], Math.SQRT1_2, 1e-4) && near(R[4000], Math.SQRT1_2, 1e-4), 'pan mono centro = −3 dB', L[4000].toFixed(5)); }
{ const p = mk(); p.cmd({ t: 'smp', id: 1, ch: [dc(0.5, SR), dc(0.25, SR)], sr: SR }); p.cmd({ t: 'pads', list: [pad(0)] }); p.cmd({ t: 'trig', slot: 0, force: 1 });
  const [L, R] = p.render(4096); ok(near(L[4000], 0.5, 1e-4) && near(R[4000], 0.25, 1e-4), 'pan estéreo centro = 0 dB'); }
{ const p = mk(); p.cmd({ t: 'smp', id: 1, ch: [dc(0.5, SR), dc(0.25, SR)], sr: SR }); p.cmd({ t: 'pads', list: [pad(0, { x: -1 })] }); p.cmd({ t: 'trig', slot: 0, force: 1 });
  const [L, R] = p.render(4096); ok(near(L[4000], 0.75, 1e-4) && near(R[4000], 0, 1e-4), 'pan estéreo L = inL+inR'); }
{ const p = mk(); p.cmd({ t: 'smp', id: 1, ch: [dc(1, SR)], sr: SR }); p.cmd({ t: 'pads', list: [pad(0, { x: 0.5, vol: -6 })] }); p.cmd({ t: 'trig', slot: 0, force: 1 });
  const [L, R] = p.render(4096); const g = Math.pow(10, -6 / 20), th = 0.75 * Math.PI / 2;
  ok(near(L[4000], g * Math.cos(th), 1e-4) && near(R[4000], g * Math.sin(th), 1e-4), 'pan mono +0.5 y vol −6 dB'); }
// 2. Pitch y sample rate del archivo
{ const p = mk(); p.cmd({ t: 'smp', id: 1, ch: [sine(441, SR, 2)], sr: SR }); p.cmd({ t: 'pads', list: [pad(0, { y: 1 })] }); p.cmd({ t: 'trig', slot: 0, force: 1 });
  const [L] = p.render(SR / 2); ok(near(zc(L, 0, SR / 2) * 2, 882, 3), '+12 st duplica la frecuencia', zc(L, 0, SR / 2) * 2 + ' Hz'); }
{ const p = mk(); p.cmd({ t: 'smp', id: 1, ch: [sine(480, 48000, 2)], sr: 48000 }); p.cmd({ t: 'pads', list: [pad(0)] }); p.cmd({ t: 'trig', slot: 0, force: 1 });
  const [L] = p.render(SR); ok(near(zc(L, 0, SR), 480, 2), 'sample a 48 kHz suena a su tono con host a ' + SR, zc(L, 0, SR) + ' Hz'); }
// 3. Fade-in y fin de one-shot sin click
{ const p = mk(); p.cmd({ t: 'smp', id: 1, ch: [dc(1, 2000)], sr: SR }); p.cmd({ t: 'pads', list: [pad(0)] }); p.cmd({ t: 'trig', slot: 0, force: 1 });
  const [L] = p.render(4096); const attackN = Math.round(0.002 * SR);
  ok(L[0] === 0 && L[attackN + 2] > 0.7, 'fade-in de 2 ms');
  ok(Math.abs(L[1999]) < 0.02 && L[2005] === 0 && L[1500] > 0.7, 'one-shot termina con fade (sin corte seco)', 'último=' + L[1999].toFixed(4)); }
// 4. Loop: crossfade off/on sobre material discontinuo (rampa)
for (const xf of [0, 1]) {
  const ramp = Float32Array.from({ length: SR }, (_, i) => -0.9 + 1.8 * i / SR);
  const p = mk({ loopXfade: xf }); p.cmd({ t: 'smp', id: 1, ch: [ramp], sr: SR }); p.cmd({ t: 'pads', list: [pad(0, { loop: 1, te: 0.1 })] }); p.cmd({ t: 'trig', slot: 0, force: 1 });
  const [L] = p.render(SR); const j = maxJump(L, 1000, SR);
  ok(xf ? j < 0.02 : j > 0.1, 'loop crossfade ' + (xf ? 'ON → sin click' : 'OFF → click (como el original)'), 'salto máx=' + j.toFixed(3));
}
// 5. Reverse
{ const ramp = Float32Array.from({ length: SR }, (_, i) => i / SR);
  const p = mk(); p.cmd({ t: 'smp', id: 1, ch: [ramp], sr: SR }); p.cmd({ t: 'pads', list: [pad(0, { rev: 1, ts: 0.5, te: 1 })] }); p.cmd({ t: 'trig', slot: 0, force: 1 });
  const [L] = p.render(SR); const a = L[1000] / Math.SQRT1_2, b = L[10000] / Math.SQRT1_2;
  ok(a > 0.97 && b < a && near(a - b, 9000 / SR, 0.002), 'reverse lee la región hacia atrás'); }
// 6. Release del loop: −80 dB en 25 ms y voz libre
{ const p = mk(); p.cmd({ t: 'smp', id: 1, ch: [dc(1, SR)], sr: SR }); p.cmd({ t: 'pads', list: [pad(0, { loop: 1 })] }); p.cmd({ t: 'trig', slot: 0, force: 1 });
  p.render(4096); p.cmd({ t: 'trig', slot: 0, force: 0 }); const [L] = p.render(4096); const n25 = Math.round(0.025 * SR);
  ok(near(L[Math.round(n25 / 2)] / L[0], 0.01, 0.002) && L[n25 + 130] === 0 && !p.vOn.some(x => x), 'clic en loop activo → release −80 dB/25 ms y voz liberada'); }
// 7. Regla de 12 pads + MIDI
{ const p = mk(); p.cmd({ t: 'smp', id: 1, ch: [dc(0.1, SR)], sr: SR });
  p.cmd({ t: 'pads', list: Array.from({ length: 13 }, (_, i) => pad(i, { loop: 1 })) }); p.cmd({ t: 'order', slots: Array.from({ length: 13 }, (_, i) => i) });
  for (let i = 0; i < 13; i++) p.cmd({ t: 'midi', d: [0x90, 36 + i, 100] });
  p.render(128 * 30); const looping = new Set(); for (let v = 0; v < 64; v++) if (p.vOn[v] && !p.vRls[v]) looping.add(p.vPad[v]);
  ok(looping.size === 12 && !looping.has(0) && looping.has(12), 'MIDI nota 36+n → pad n; el 13.º para el más antiguo');
  p.cmd({ t: 'midi', d: [0xb0, 123, 0] }); p.render(128 * 30); ok(!p.vOn.some(x => x), 'CC 123 = Stop All'); }
// 8. One-shot en vivo: cambio de pitch suavizado
{ const p = mk(); p.cmd({ t: 'smp', id: 1, ch: [sine(441, SR, 3)], sr: SR }); p.cmd({ t: 'pads', list: [pad(0)] }); p.cmd({ t: 'trig', slot: 0, force: 1 });
  p.render(SR / 4); p.cmd({ t: 'pads', list: [pad(0, { y: 1 })] }); const [L] = p.render(SR / 2);
  ok(near(zc(L, SR / 4, SR / 2) * 4, 882, 6) && maxJump(L, 0, SR / 2) < 0.05, 'one-shot sigue el pitch en vivo, sin escalón'); }
// 9. Retrigger y polifonía 64
{ const p = mk(); p.cmd({ t: 'smp', id: 1, ch: [dc(0.01, SR)], sr: SR }); p.cmd({ t: 'pads', list: [pad(0, { retrig: 1 })] });
  for (let i = 0; i < 5; i++) { p.cmd({ t: 'trig', slot: 0, force: 1 }); p.render(128); }
  p.render(128 * 40); let on = 0; for (let v = 0; v < 64; v++) if (p.vOn[v]) on++; ok(on === 1, 'retrigger ON deja una sola voz'); }
{ const p = mk(); p.cmd({ t: 'smp', id: 1, ch: [dc(0.01, SR)], sr: SR }); p.cmd({ t: 'pads', list: [pad(0)] });
  for (let i = 0; i < 100; i++) p.cmd({ t: 'trig', slot: 0, force: 1 }); p.render(128);
  let on = 0; for (let v = 0; v < 64; v++) if (p.vOn[v]) on++; ok(on === 64, 'pool limitado a 64 voces'); }
// 10. Estado hacia la UI
{ posted.length = 0; const p = mk(); p.cmd({ t: 'smp', id: 1, ch: [dc(0.5, SR)], sr: SR }); p.cmd({ t: 'pads', list: [pad(3, { loop: 1 })] }); p.cmd({ t: 'trig', slot: 3, force: 1, cseq: 7 });
  p.render(SR / 2); const st = posted.filter(m => m.t === 'st').pop();
  ok(st && st.cseq === 7 && st.lp[0] === 3 && st.pk[0] > 0.3, 'estado: fase de loop, pico y cseq', JSON.stringify({ lp: st.lp.map(x => +x.toFixed(3)), pk: st.pk.map(x => +x.toFixed(3)) })); }
// 11. Rendimiento: 64 voces estéreo con pitch distinto
{ const p = mk(); p.cmd({ t: 'smp', id: 1, ch: [sine(300, SR, 4), sine(301, SR, 4)], sr: SR });
  p.cmd({ t: 'pads', list: [pad(0, { x: 0.3, y: 0.2 })] });
  for (let i = 0; i < 64; i++) p.cmd({ t: 'trig', slot: 0, force: 1 });
  const out = [[new Float32Array(128), new Float32Array(128)]]; p.process([], out, p.prm);
  const blocks = Math.round(SR * 5 / 128); const t0 = process.hrtime.bigint();
  for (let b = 0; b < blocks; b++) { out[0][0].fill(0); out[0][1].fill(0); p.process([], out, p.prm); }
  const ms = Number(process.hrtime.bigint() - t0) / 1e6; let on = 0; for (let v = 0; v < 64; v++) if (p.vOn[v]) on++;
  console.log(`INFO rendimiento: ${on} voces activas, 5 s de audio en ${ms.toFixed(0)} ms → ${(ms / 50).toFixed(1)} % de un núcleo`); }
console.log(fails ? `\n${fails} FALLOS` : '\nTodo OK'); process.exit(fails ? 1 : 0);
