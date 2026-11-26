// Screenshots of each UI theme at desktop and phone sizes, in level 1.
// Usage: node tests/theme_shots.mjs build/web/drash.html OUTDIR
import { createRequire } from 'module';
import path from 'path';
const require = createRequire(import.meta.url);
const { chromium, devices } = require('playwright');
const [file, out] = process.argv.slice(2);
const url = 'file://' + path.resolve(file);
const THEMES = ['modern', 'breadbox', 'petscii', 'crt', 'datasette'];
const browser = await chromium.launch();
for (const [dev, opts] of [['desktop', { viewport: { width: 1280, height: 860 } }], ['phone', devices['Pixel 7']]]) {
  const ctx = await browser.newContext(opts);
  const page = await ctx.newPage();
  await page.goto(url);
  await page.waitForFunction(() => window.__drash && window.__drash.core);
  if (dev === 'phone') await page.tap('#start'); else await page.click('#start');
  await page.waitForFunction(() => { const l = window.__drash.core._api_line(); return l >= 30000 && l < 31000; },
    null, { timeout: 60000, polling: 100 });
  for (const t of THEMES) {
    await page.evaluate((t) => window.__drash.setTheme(t), t);
    await page.waitForTimeout(400);
    const overflow = await page.evaluate(() => document.documentElement.scrollWidth > window.innerWidth
      || document.documentElement.scrollHeight > window.innerHeight + 1);
    console.log(`${dev} ${t}: ${overflow ? 'OVERFLOWS' : 'fits'}`);
    await page.screenshot({ path: `${out}/theme-${t}-${dev}.png` });
  }
  await ctx.close();
}
await browser.close();
