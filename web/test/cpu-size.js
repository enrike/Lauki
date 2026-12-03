const { chromium } = require('playwright'); const fs = require('fs'), path = require('path');
const wavFile = path.join(process.env.TMPDIR, 'tone48k.wav');
function cpuTicks() { let t = 0; for (const pid of fs.readdirSync('/proc').filter(x => /^\d+$/.test(x))) { try {
  if (!/chrom/i.test(fs.readFileSync(`/proc/${pid}/cmdline`, 'utf8'))) continue;
  const f = fs.readFileSync(`/proc/${pid}/stat`, 'utf8').split(') ')[1].split(' '); t += +f[11] + +f[12]; } catch (e) {} } return t; }
(async () => {
  for (const [w, h, dpr] of [[1920, 1080, 2]]) for (const anim of [true, false]) {
    const b = await chromium.launch({ args: ['--autoplay-policy=no-user-gesture-required'] });
    const p = await b.newPage({ viewport: { width: w, height: h }, deviceScaleFactor: dpr });
    await p.goto('file://' + path.resolve('../lauki.html'));
    if (!anim) await p.click('.anim-toggle-btn[data-anim-state="off"]');
    await p.setInputFiles('#audioFileInput', wavFile); await p.waitForTimeout(600);
    const pads = p.locator('.sound-pad'); const n = await pads.count();
    for (let i = 1; i < 12; i++) { const bb = await pads.nth(i * 23).boundingBox(); await p.mouse.click(bb.x + 8, bb.y + 8); await p.waitForTimeout(40); }
    await p.waitForTimeout(800); const a = cpuTicks(); await p.waitForTimeout(5000); const c = cpuTicks();
    console.log(`${w}x${h} @${dpr}x  ${n} pads  12 loops  animaciones ${anim ? 'ON ' : 'OFF'}  ${((c - a) / 5).toFixed(1)} %`);
    await b.close(); } })();
