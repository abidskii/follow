// Called by the isolated Compose smoke test after its fixture survives a restart.
import assert from 'node:assert/strict';
import puppeteer from 'puppeteer-core';

const base = process.argv[2];
assert.match(base, /^http:\/\/127\.0\.0\.1:\d+$/);
const executablePath = process.env.SMOKE_BROWSER;
assert(executablePath, 'Set SMOKE_BROWSER to the path to Firefox or Chrome');
const browser = await puppeteer.launch({
  executablePath,
  browser: executablePath.includes('firefox') ? 'firefox' : 'chrome',
  headless: true,
});
try {
  const page = await browser.newPage();
  page.setDefaultTimeout(10000);
  const errors = [];
  page.on('pageerror', error => errors.push(error.name));
  page.on('response', response => {
    if (response.status() >= 400) errors.push(response.status());
  });
  for (const width of [1280, 320]) {
    await page.setViewport({ width, height: 720 });
    await page.goto(base + '/?status=saved#dashboard');
    await page.waitForSelector('.record-link');
    assert.equal(await page.$eval('.record-link', el => el.textContent), 'Engineer');
    assert.equal(await page.$('.metric-grid'), null);
    await page.click('.record-link');
    await page.waitForSelector('dialog .history li');
    await page.click('[aria-label="Close dialog"]');
    await page.click('a[href="#analytics"]');
    await page.waitForSelector('.history-chart li');
    assert.equal(await page.$$eval('.history-chart li', rows => rows.length), 6);
    assert.equal(await page.$('.pipeline'), null);
    await page.click('a[href="#gmail"]');
    await page.waitForSelector('.mailbox');
    await page.click('.mast button');
    const theme = await page.evaluate(() => document.documentElement.dataset.theme);
    assert.equal(theme, width === 1280 ? 'light' : 'dark');
    await page.reload();
    await page.waitForSelector('.mailbox');
    assert.equal(await page.evaluate(() => getComputedStyle(document.documentElement).colorScheme), theme);
    await page.click('a[href="#dashboard"]');
    await page.waitForSelector('.tile.saved[aria-pressed="true"]');
    await page.waitForSelector('.record-link');
    assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
  }
  assert.deepEqual(errors, []);
  console.log('Release browser checks passed');
} finally {
  await browser.close();
}
