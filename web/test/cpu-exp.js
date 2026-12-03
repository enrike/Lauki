const { chromium } = require('playwright'); const fs = require('fs'), path = require('path');
const file = path.resolve('../lauki.html'), wavFile = path.join(process.env.TMPDIR, 'tone48k.wav');
function cpuTicks() { let t = 0; for (const pid of fs.readdirSync('/proc').filter(x => /^\d+$/.test(x))) { try {
  if (!/chrom/i.test(fs.readFileSync(`/proc/${pid}/cmdline`, 'utf8'))) continue;
  const f = fs.readFileSync(`/proc/${pid}/stat`, 'utf8').split(') ')[1].split(' '); t += +f[11] + +f[12]; } catch (e) {} } return t; }
const exps = {
  'base (1 loop)': '',
  'sin animación de pads': 'updateLoopSawtoothAnimations = () => {};',
  'sin vúmetro': 'updateVuMeter = () => {};',
  'sin sombras en pads': 'document.head.insertAdjacentHTML("beforeend","<style>.sound-pad{box-shadow:none!important;transition:none!important}</style>")',
  'sin ninguna animación': 'updateLoopSawtoothAnimations = () => {}; updateVuMeter = () => {};',
};
(async () => {
  for (const [name, js] of Object.entries(exps)) {
    const browser = await chromium.launch({ args: ['--autoplay-policy=no-user-gesture-required'] });
    const page = await browser.newPage({ viewport: { width: 1400, height: 850 } });
    await page.goto('file://' + file); await page.evaluate(js);
    await page.setInputFiles('#audioFileInput', wavFile); await page.waitForTimeout(1500);
    const a = cpuTicks(); await page.waitForTimeout(5000); const b = cpuTicks();
    console.log(name.padEnd(28), ((b - a) / 5).toFixed(1).padStart(5) + ' %'); await browser.close();
  } })();
