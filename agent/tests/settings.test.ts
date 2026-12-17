import assert from 'node:assert/strict';
import { randomUUID } from 'node:crypto';
import test from 'node:test';
import { chromium } from 'playwright';

const origin = process.env.FOLLOW_SETTINGS_TEST_ORIGIN;
test('configure, test and reset AI settings without using mail or a cloud service', {
  skip: !origin,
}, async t => {
  assert.match(origin!, /^http:\/\/127\.0\.0\.1:\d+$/);
  const browser = await chromium.launch();
  t.after(() => browser.close());
  const page = await browser.newPage();
  page.setDefaultTimeout(5000);
  const button = (name: string) => page.getByRole('button', { name, exact: true });
  const provider = page.getByRole('combobox', { name: 'Provider' });
  const model = page.getByLabel('Model ID', { exact: true });
  const key = page.getByLabel('API key', { exact: true });
  for (const width of [1280, 320]) {
    await page.setViewportSize({ width, height: 720 });
    await page.goto(origin + '/#gmail');
    await button('AI settings').click();
    const filter = page.getByRole('combobox', { name: 'Email pre-filter' });
    assert.equal(await filter.inputValue(), 'balanced');
    await filter.selectOption('strict');
    await provider.selectOption('ollama');
    await model.fill('fixture');
    await button('Test connection').click();
    await page.getByText(/Connection successful/).waitFor();
    await button('Save settings').click();
    await page.getByText('AI settings saved.').waitFor();
    await page.reload();
    await button('AI settings').click();
    assert.equal(await provider.inputValue(), 'ollama');
    assert.equal(await filter.inputValue(), 'strict');
    assert.equal(await model.inputValue(), 'fixture');
    await provider.selectOption('openai');
    await model.fill('synthetic');
    await key.fill(randomUUID());
    await button('Save settings').click();
    await page.getByText('AI settings saved.').waitFor();
    await provider.selectOption('groq');
    assert.equal(await key.inputValue(), '');
    assert(await key.evaluate(el => el.hasAttribute('required')));
    assert.equal(await model.inputValue(), 'openai/gpt-oss-20b');
    await model.fill('openai/gpt-oss-120b');
    await key.fill(randomUUID());
    await button('Save settings').click();
    await page.getByText('AI settings saved.').waitFor();
    await page.reload();
    await button('AI settings').click();
    assert.equal(await provider.inputValue(), 'groq');
    assert.equal(await model.inputValue(), 'openai/gpt-oss-120b');
    assert.equal(await key.inputValue(), '');
    assert.equal(await key.getAttribute('required'), null);
    assert(await page.getByRole('dialog').evaluate(el => el.scrollWidth <= el.clientWidth));
    await button('Restore server defaults').click();
    await button('Confirm reset').click();
    await page.getByText('Server defaults restored.').waitFor();
    assert.equal(await provider.inputValue(), 'server');
    await page.keyboard.press('Escape');
    await page.getByRole('dialog').waitFor({ state: 'hidden' });
  }
});
