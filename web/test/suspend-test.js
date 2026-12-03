const { chromium } = require('playwright'); const path = require('path');
(async () => { const b = await chromium.launch({ args: ['--autoplay-policy=no-user-gesture-required'] }); const p = await b.newPage({ viewport: { width: 1400, height: 850 } });
  const errs = []; p.on('pageerror', e => errs.push(e.message));
  await p.goto('file://' + path.resolve('../lauki.html')); await p.setInputFiles('#audioFileInput', path.join(process.env.TMPDIR, 'tone48k.wav'));
  await p.waitForTimeout(500); await p.keyboard.press('Escape'); await p.waitForTimeout(13500);
  console.log('tras 13 s sin sonido:', await p.evaluate(() => [sharedAudioCtx.state, audioCtxStateBadge.textContent]));
  const box = await p.locator('.sound-pad').nth(4).boundingBox(); await p.mouse.click(box.x + 10, box.y + 10); await p.waitForTimeout(500);
  console.log('tras clic en pad:', await p.evaluate(() => [sharedAudioCtx.state, audioCtxStateBadge.textContent, newEngine.activeLoops.size, newEngine.peakL > 0 || document.querySelector('#peakReadL .peak-val').textContent]));
  console.log('errores:', errs.length ? errs : 'ninguno'); await b.close(); })();
