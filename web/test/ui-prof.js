const { chromium } = require('playwright'); const path = require('path');
const file = process.argv[2], wavFile = path.join(process.env.TMPDIR, 'tone48k.wav'), nLoops = +(process.argv[3] || 1);
(async () => {
  const browser = await chromium.launch({ args: ['--autoplay-policy=no-user-gesture-required'] });
  const page = await browser.newPage({ viewport: { width: 1400, height: 850 } });
  await page.goto('file://' + path.resolve(file)); await page.setInputFiles('#audioFileInput', wavFile); await page.waitForTimeout(800);
  const pads = page.locator('.sound-pad');
  for (let i = 1; i < nLoops; i++) { const b = await pads.nth(i * 13).boundingBox(); await page.mouse.click(b.x + 10, b.y + 10); await page.waitForTimeout(50); }
  await page.waitForTimeout(500);
  const cdp = await page.context().newCDPSession(page); await cdp.send('Performance.enable');
  const get = async () => Object.fromEntries((await cdp.send('Performance.getMetrics')).metrics.map(m => [m.name, m.value]));
  await cdp.send('Profiler.enable'); await cdp.send('Profiler.start');
  const a = await get(); await page.waitForTimeout(5000); const b = await get();
  const { profile } = await cdp.send('Profiler.stop');
  for (const k of ['TaskDuration', 'ScriptDuration', 'RecalcStyleDuration', 'LayoutDuration', 'RecalcStyleCount', 'LayoutCount'])
    console.log(k.padEnd(22), k.endsWith('Count') ? (b[k] - a[k]) : ((b[k] - a[k]) / 5 * 100).toFixed(2) + ' % del hilo');
  // self time por función
  const self = new Map(), dt = profile.timeDeltas; const byId = new Map(profile.nodes.map(n => [n.id, n]));
  profile.samples.forEach((id, i) => { const n = byId.get(id); const k = n.callFrame.functionName || n.callFrame.url.split('/').pop() || '(' + n.callFrame.functionName + ')'; self.set(k, (self.get(k) || 0) + (dt[i] || 0)); });
  [...self].sort((x, y) => y[1] - x[1]).slice(0, 12).forEach(([k, v]) => console.log('  ', k.padEnd(36), (v / 1000).toFixed(0) + ' ms'));
  await browser.close(); })();
