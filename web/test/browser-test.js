const { chromium } = require('playwright');
const fs = require('fs'), path = require('path');
// WAV estéreo 48 kHz de prueba (sierra + seno), 1.5 s
function wav(file, sr, sec) {
  const n = Math.round(sr * sec), buf = Buffer.alloc(44 + n * 4);
  buf.write('RIFF', 0); buf.writeUInt32LE(36 + n * 4, 4); buf.write('WAVEfmt ', 8); buf.writeUInt32LE(16, 16);
  buf.writeUInt16LE(1, 20); buf.writeUInt16LE(2, 22); buf.writeUInt32LE(sr, 24); buf.writeUInt32LE(sr * 4, 28); buf.writeUInt16LE(4, 32); buf.writeUInt16LE(16, 34);
  buf.write('data', 36); buf.writeUInt32LE(n * 4, 40);
  for (let i = 0; i < n; i++) { const t = i / sr; buf.writeInt16LE(Math.round(12000 * ((t * 220) % 1 * 2 - 1)), 44 + i * 4); buf.writeInt16LE(Math.round(12000 * Math.sin(2 * Math.PI * 330 * t)), 46 + i * 4); }
  fs.writeFileSync(file, buf);
}
const tmp = process.env.TMPDIR || '/tmp'; const wavFile = path.join(tmp, 'tone48k.wav'); wav(wavFile, 48000, 1.5);
(async () => {
  const browser = await chromium.launch({ args: ['--autoplay-policy=no-user-gesture-required'] });
  const page = await browser.newPage({ viewport: { width: 1400, height: 850 } });
  const errors = []; page.on('pageerror', e => errors.push(e.message)); page.on('console', m => { if (m.type() === 'error') errors.push(m.text()); });
  await page.goto('file://' + path.resolve(__dirname, '../lauki.html'));
  await page.waitForTimeout(300);
  const nPads = await page.evaluate(() => state.pads.length);
  await page.setInputFiles('#audioFileInput', wavFile);
  await page.waitForTimeout(600);
  const r1 = await page.evaluate(() => ({ ctx: sharedAudioCtx && sharedAudioCtx.state, sr: sharedAudioCtx && sharedAudioCtx.sampleRate, smpSr: state.sampleLibrary[0]?.buffer.sampleRate, looping: [...newEngine.activeLoops.keys()], peak: newEngine.peakL }));
  console.log('pads', nPads, JSON.stringify(r1));
  // click otro pad (asignación automática del último sample) y luego parar
  const box = await page.locator('.sound-pad').nth(5).boundingBox();
  await page.mouse.click(box.x + 10, box.y + 10); await page.waitForTimeout(400);
  const r2 = await page.evaluate(() => ({ looping: newEngine.activeLoops.size, phase: newEngine.getLoopPhase([...newEngine.activeLoops.keys()][0]), pk: getComputedStyle(document.querySelector('#peakReadL .peak-val')).color, pkText: document.querySelector('#peakReadL .peak-val').textContent }));
  console.log('tras clic', JSON.stringify(r2));
  await page.keyboard.press('KeyX'); await page.click('.xfade-toggle-btn[data-xfade-state="on"]');
  console.log('xfade param', await page.evaluate(() => [P.get('loopXfade'), newEngine.node.parameters.get('loopXfade').value]));
  await page.keyboard.press('Escape'); await page.waitForTimeout(300);
  console.log('tras Esc, loops', await page.evaluate(() => newEngine.activeLoops.size));
  await page.keyboard.press('KeyB'); await page.waitForTimeout(200);
  await page.mouse.click(box.x + 10, box.y + 10); await page.waitForTimeout(300);
  console.log('motor viejo', await page.evaluate(() => [document.getElementById('engineAbBtn').textContent, legacyEngine.activeLoops.size, newEngine.activeLoops.size]));
  await page.keyboard.press('KeyB'); await page.waitForTimeout(200);
  console.log('vuelta a nuevo', await page.evaluate(() => [document.getElementById('engineAbBtn').textContent, legacyEngine.activeLoops.size]));
  // MIDI simulado
  await page.evaluate(() => newEngine.midi([0x90, 36, 100])); await page.waitForTimeout(200);
  console.log('MIDI nota 36 → pad 1 en loop:', await page.evaluate(() => newEngine.isPadLooping(state.pads[0].id)));
  // estado de sesión ida y vuelta
  const sess = await page.evaluate(() => { const d = buildSessionData(); return { v: d.version, params: d.params, ok: !!parseSessionData(JSON.parse(JSON.stringify(d))) }; });
  console.log('sesión', JSON.stringify(sess));
  await page.screenshot({ path: path.join(tmp, 'lauki-new.png') });
  // Comparación numérica: motor viejo (nodos) vs DSP nuevo, mismo pad, OfflineAudioContext
  const cmp = await page.evaluate(async () => {
    const SR = 48000, N = SR; const item = state.sampleLibrary[0];
    const cfg = { st: 5, pan: -0.4, vol: -1.4, ts: 0.1, te: 0.6 };
    async function legacy() {
      const c = new OfflineAudioContext(2, N, SR);
      const src = c.createBufferSource(); src.buffer = item.buffer; src.loop = true;
      const dur = item.buffer.duration; src.loopStart = cfg.ts * dur; src.loopEnd = cfg.te * dur; src.playbackRate.value = Math.pow(2, cfg.st / 12);
      const g = c.createGain(); g.gain.value = dbToGain(cfg.vol); const pn = c.createStereoPanner(); pn.pan.value = cfg.pan;
      src.connect(g); g.connect(pn); pn.connect(c.destination); src.start(0, cfg.ts * dur); return c.startRendering();
    }
    async function nu() {
      const c = new OfflineAudioContext(2, N, SR);
      const code = `const PARAMS = ${JSON.stringify(PARAMS)};\n` + document.getElementById('lauki-dsp').textContent;
      await c.audioWorklet.addModule('data:application/javascript;charset=utf-8,' + encodeURIComponent(code));
      const node = new AudioWorkletNode(c, 'lauki-dsp', { numberOfInputs: 0, numberOfOutputs: 1, outputChannelCount: [2] });
      node.connect(c.destination);
      const b = item.buffer; node.port.postMessage({ t: 'smp', id: 1, ch: [b.getChannelData(0), b.getChannelData(1)], sr: b.sampleRate });
      const y = (cfg.st - (-12)) / 24 * 2 - 1;
      node.port.postMessage({ t: 'pads', list: [[0, cfg.pan, y, cfg.vol, 1, 0, 0, cfg.ts, cfg.te, 1]] });
      node.port.postMessage({ t: 'trig', slot: 0, force: 1 });
      await new Promise(r => setTimeout(r, 50)); return c.startRendering();
    }
    const A = await legacy(), B = await nu(); const out = {};
    for (let ch = 0; ch < 2; ch++) { const a = A.getChannelData(ch), b = B.getChannelData(ch); let e = 0, s = 0, from = 4800;
      for (let i = from; i < 20000; i++) { e += (a[i] - b[i]) ** 2; s += a[i] ** 2; }
      out['ch' + ch + '_snr_dB'] = +(10 * Math.log10(s / e)).toFixed(1); out['ch' + ch + '_rms'] = +Math.sqrt(s / (20000 - from)).toFixed(4); }
    return out;
  });
  console.log('A/B numérico (sin contar loops, 0.1–0.4 s):', JSON.stringify(cmp));
  console.log('errores:', errors.length ? errors : 'ninguno');
  await browser.close();
})();
