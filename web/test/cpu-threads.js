const { chromium } = require('playwright'); const fs = require('fs'), path = require('path');
const file = process.argv[2], tmp = process.env.TMPDIR, wavFile = path.join(tmp, 'tone48k.wav');
function snap() { const m = new Map(); for (const pid of fs.readdirSync('/proc').filter(x => /^\d+$/.test(x))) { try {
  const cmd = fs.readFileSync(`/proc/${pid}/cmdline`, 'utf8'); if (!/chrom/i.test(cmd)) continue;
  const type = (cmd.match(/--type=([a-z-]+)/) || [, 'browser'])[1];
  for (const tid of fs.readdirSync(`/proc/${pid}/task`)) { const st = fs.readFileSync(`/proc/${pid}/task/${tid}/stat`, 'utf8');
    const comm = st.slice(st.indexOf('(') + 1, st.lastIndexOf(')')); const f = st.split(') ')[1].split(' ');
    const k = type + ':' + comm.replace(/\d+$/, ''); m.set(pid + '/' + tid + '|' + k, +f[11] + +f[12]); } } catch (e) {} } return m; }
(async () => {
  const browser = await chromium.launch({ args: ['--autoplay-policy=no-user-gesture-required'] });
  const page = await browser.newPage({ viewport: { width: 1400, height: 850 } });
  await page.goto('file://' + path.resolve(file)); await page.setInputFiles('#audioFileInput', wavFile); await page.waitForTimeout(800); if (process.argv[3] === 'idle') { await page.keyboard.press('Escape'); } await page.waitForTimeout(1500);
  const a = snap(); await page.waitForTimeout(5000); const b = snap(); const agg = new Map();
  for (const [k, v] of b) { const d = v - (a.get(k) || 0); const name = k.split('|')[1]; agg.set(name, (agg.get(name) || 0) + d); }
  [...agg].filter(x => x[1] > 0).sort((x, y) => y[1] - x[1]).slice(0, 10).forEach(([k, v]) => console.log(k.padEnd(45), (v / 5).toFixed(1) + ' %'));
  await browser.close(); })();
