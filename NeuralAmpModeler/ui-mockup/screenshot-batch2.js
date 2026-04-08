const puppeteer = require('puppeteer');
const path = require('path');

const variants = ['M', 'N', 'O', 'P', 'Q', 'R'];

(async () => {
  const browser = await puppeteer.launch({ headless: true });

  for (const v of variants) {
    const htmlPath = path.resolve(__dirname, `volum-variant-${v}.html`);
    const page = await browser.newPage();
    await page.setViewport({ width: 960, height: 680, deviceScaleFactor: 2 });
    await page.goto('file:///' + htmlPath.replace(/\\/g, '/'), { waitUntil: 'networkidle0' });
    await new Promise(r => setTimeout(r, 1000));

    const outPath = path.resolve(__dirname, `variant-${v}.png`);
    await page.screenshot({ path: outPath, fullPage: false });
    console.log(`Saved ${outPath}`);
    await page.close();
  }

  await browser.close();
  console.log('All done!');
})();
