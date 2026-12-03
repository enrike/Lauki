// Mide la CPU (todos los procesos de Chromium) en varios escenarios.
const { chromium } = require('playwright'); const fs = require('fs'), path = require('path'), { execSync } = require('child_process');
const file = process.argv[2]; const tmp = process.env.TMPDIR;
const wavFile = path.join(tmp, 'tone48k.wav');
function cpuTicks() { // suma utime+stime de los procesos chrome
  let t = 0; for (const pid of fs.readdirSync('/proc').filter(x => /^\d+$/.test(x))) { try {
    const cmd = fs.readFileSync(`/proc/${pid}/cmdline`, 'utf8'); if (!/chrom/i.test(cmd)) continue;
    const f = fs.readFileSync(`/proc/${pid}/stat`, 'utf8').split(') ')[1].split(' '); t += +f[11] + +f[12]; } catch (e) {} } return t; }
async function measure(page, label, ms = 5000) { const a = cpuTicks(); await page.waitForTimeout(ms); const b = cpuTicks();
  console.log(`${label.padEnd(34)} ${((b - a) / 100 / (ms / 1000) * 100).toFixed(1).padStart(6)} % CPU`); }
(async () => {
  const browser = await chromium.launch({ args: ['--autoplay-policy=no-user-gesture-required'] });
  const page = await browser.newPage({ viewport: { width: 1400, height: 850 } });
  await page.goto('file://' + path.resolve(file)); await page.waitForTimeout(1000);
  console.log('==', path.basename(file));
  await measure(page, 'reposo sin audio');
  await page.setInputFiles('#audioFileInput', wavFile); await page.waitForTimeout(800);
  await page.keyboard.press('Escape'); await page.waitForTimeout(500);
  await measure(page, 'reposo con motor arrancado');
  const pads = page.locator('.sound-pad');
  const click = async (i) => { const b = await pads.nth(i).boundingBox(); await page.mouse.click(b.x + 10, b.y + 10); };
  await click(3); await page.waitForTimeout(300);
  await measure(page, '1 loop sonando');
  for (let i = 10; i < 21; i++) { await click(i * 7); await page.waitForTimeout(60); }
  await measure(page, '12 loops sonando');
  await page.keyboard.press('Escape'); await page.waitForTimeout(1500);
  await measure(page, 'después de Stop All');
  await browser.close();
})();
