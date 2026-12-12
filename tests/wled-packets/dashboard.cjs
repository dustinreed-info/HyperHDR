// Run with playwright-core available and CHROMIUM set to the browser executable.
const {chromium} = require('playwright-core');
const {readFileSync} = require('node:fs');
const assert = require('node:assert/strict');
const source = file => readFileSync(__dirname + '/../../www/' + file, 'utf8');

(async () => {
  const browser = await chromium.launch({executablePath: process.env.CHROMIUM});
  try {
    const page = await browser.newPage({viewport:{width:390, height:840}});
    const errors = [];
    page.on('pageerror', error => errors.push(error.message));
    await page.setContent(source('content/overview.html').match(/<details[^>]+id="ambilight"[\s\S]+?<\/details>/)[0]);
    await page.evaluate(() => {
      window.websocket = {readyState:1};
      window.currentHyperHdrInstance = 1;
      window.calls = 0;
      window.sendAsyncToHyperhdr = async (cmd, sub, {instance}) => {
        if (cmd !== 'current-state' || sub !== 'ambilight') return false;
        const k = ++window.calls;
        return {success:true, info: {instance, priority:150, configured:!!instance,
          input:{age:4,received:k*60,processed:k*60}, crop:{enabled:true,detected:[25,25,0,0],applied:[27,27,0,0]},
          capture:{age:450,format:'NV12',fps:60,width:384,height:216,source:'Video',restarts:0,errors:0},
          output:{sent:k*120,errors:0},
          controller:{uptime:50+k,sampleAge:window.stale?5000:400,active:true,rx:k*120,push:k*120,format:'RGBW64',fallback:true,fps:132}}};
      };
    });
    const js = source('js/overview.js');
    await page.addScriptTag({content:js.slice(js.indexOf(';(function ambilightDiagnostics'))});
    assert.equal(await page.evaluate(() => window.calls),0);
    await page.click('summary');
    await page.waitForFunction(() => calls >= 2);
    const panel = page.locator('details');
    for (const label of ['384 × 216','RGBW64','8-bit fallback','27 / 27','132 LED','PUSH/s']) assert.ok((await panel.innerText()).includes(label));
    await page.evaluate(() => window.stale = true);
    await page.getByText('Stale controller sample').waitFor();
    await page.evaluate(() => window.currentHyperHdrInstance = 0);
    await page.getByText('Unconfigured').waitFor();
    assert.ok(!(await panel.innerText()).includes('RGBW64'));
    await page.evaluate(() => window.websocket.readyState = 3);
    await page.getByText('Paused').waitFor();
    await page.click('summary');
    await page.evaluate(() => window.websocket.readyState = 1);
    const count = await page.evaluate(() => calls);
    await page.waitForTimeout(1200);
    assert.equal(await page.evaluate(() => calls),count);
    assert.deepEqual(errors, []);
    console.log('Dashboard passed: closed, live, fallback, stale, switch, disconnect and stop');
  } finally { await browser.close(); }
})().catch(error => { console.error(error); process.exitCode=1; });
