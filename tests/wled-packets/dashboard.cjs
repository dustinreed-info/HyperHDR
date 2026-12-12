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
        const n = window.stall ? 1 : 0;
        const timing = {n:k*120,p95:12,p99:75,max:2500,over250:1,over1000:1,
          peak:window.stale?9999:n?2500:0,peakAge:700,address:"private.invalid"};
        return {success:true, info: {instance, priority:150, configured:!!instance,
          address:"private.invalid", input:{age:4,gaps:n,lastGap:141,peak:n?2500:0,peakAge:700,received:k*60,processed:k*60}, crop:{enabled:true,detected:[25,25,0,0],applied:[27,27,0,0]},
          capture:{age:450,session:window.session || 7,skipped:n,waits:n,lastWait:91,gaps:n,lastGap:92,format:'NV12',fps:60,width:384,height:216,source:'Video',restarts:0,errors:0},
          output:{sent:k*120,errors:0,gaps:n,lastGap:250,age:window.paused ? 1400 : 2},
          controller:{uptime:window.reboot?1:50+k,callback:timing,locked:timing,present:window.legacy ? undefined : {...timing, n:k*63},
            gaps:n,lastGap:517,age:window.stale?9000:window.freeze?500:1,discard:n,lockMiss:n,drop:n,sampleAge:window.stale?5000:400,active:true,rx:k*120,push:k*120,format:'RGBW64',fallback:true,fps:132}}};
      };
    });
    const js = source('js/overview.js');
    await page.addScriptTag({content:js.slice(js.indexOf(';(function ambilightDiagnostics'))});
    assert.equal(await page.evaluate(() => window.calls),0);
    await page.click('summary');
    await page.waitForFunction(() => calls >= 2);
    const panel = page.locator('details');
    for (const label of ['384 × 216','RGBW64','8-bit fallback','27 / 27','132 LED','PUSH/s','fresh frames/s']) assert.ok((await panel.innerText()).includes(label));
    await page.evaluate(() => { window.stall = true; window.paused = true; });
    const events = page.locator('[data-events]');
    await page.waitForFunction(() => document.querySelector('[data-events]').innerText.includes('ongoing'));
    for (const label of ['PicCap','Capture wait','91 ms','HyperHDR input','141 ms','DDP output','WLED','517 ms',
      'Skipped before registration','Lock timeout','Staging discard','cause unknown']) assert.ok((await events.innerText()).includes(label),label);
    await page.evaluate(() => { window.stale = true; window.paused = false; });
    await page.getByText('Stale controller sample').waitFor();
    assert.ok((await events.innerText()).includes('Status query'));
    assert.ok(!(await events.innerText()).includes('No PUSH'));
    await page.evaluate(() => { window.stale = false; window.session = 9; });
    await page.waitForFunction(() => document.querySelector('[data-events]').innerText.includes('New capture session'));
    await page.selectOption('[data-window]', '30');
    assert.ok((await page.locator('[data-timing]').innerText()).includes('2500 ms'));
    const file = page.waitForEvent('download');
    await page.click('[data-export]');
    const report = readFileSync(await (await file).path(), 'utf8');
    assert.ok(!report.includes('private.invalid') && !report.includes('RGBW64'));
    const {samples, events:rows, windowSeconds, worst} = JSON.parse(report);
    assert.equal(windowSeconds, 30);
    assert.equal(worst.input.ms, 2500);
    assert.equal(worst.present.ms, 2500);
    assert.equal(samples.at(-2).timing.present, undefined);
    assert.equal(samples.at(-1).timing.callback.p99, 75);
    const measured = samples.find(s => s.peaks.present);
    assert.equal(measured.time - measured.peaks.present.time, 1100);
    assert.equal(samples[0].sent, null);
    assert.equal(samples.at(-2).pushAge, null);
    assert.equal(samples[0].presented, null);
    assert.equal(samples[1].refresh, 132);
    assert.ok(Math.abs(samples[1].presented / samples[1].push - 63/120) < 0.01);
    assert.equal(samples.at(-2).presented, null);
    assert.equal(samples.at(-2).refresh, null);
    assert.equal(samples.at(-1).presented, null);
    assert.ok((await page.locator('[data-line="presented"]').getAttribute('d')).includes('L'));
    assert.ok(rows.find(r => r.stage === 'Status query' && r.state === 'recovered'));
    assert.ok(rows.find(r => r.stage === 'DDP output' && r.state === 'recovered'));
    assert.ok((await page.locator('[data-line="sent"]').getAttribute('d')).includes('L'));
    await page.evaluate(() => window.freeze = true);
    await page.waitForFunction(() => document.querySelector('[data-events]').innerText.includes('No PUSH'));
    await page.evaluate(() => { window.reboot = true; window.freeze = false; });
    await page.waitForFunction(() => document.querySelector('[data-events]').innerText.includes('Controller restarted'));
    assert.match((await events.innerText()), /No PUSH[^\n]*recovery unknown/);
    assert.doesNotMatch((await events.innerText()), /No PUSH[^\n]*recovered/);
    const controller = page.locator('[data-stage="controller"]');
    assert.ok((await controller.innerText()).includes('– fresh frames/s'));
    await page.evaluate(() => window.legacy = true);
    await page.waitForFunction(() => document.querySelector('[data-timing] tr:last-child td:last-child').textContent === '–');
    assert.ok((await controller.innerText()).includes('– fresh frames/s'));
    await page.evaluate(() => window.currentHyperHdrInstance = 0);
    await page.getByText('Unconfigured').waitFor();
    assert.ok(!(await panel.innerText()).includes('RGBW64'));
    assert.equal(await events.innerText(), '');
    await page.evaluate(() => window.websocket.readyState = 3);
    await page.getByText('Paused').waitFor();
    await page.click('summary');
    await page.evaluate(() => window.websocket.readyState = 1);
    const count = await page.evaluate(() => calls);
    await page.waitForTimeout(1200);
    assert.equal(await page.evaluate(() => calls),count);
    assert.deepEqual(errors, []);
    console.log('Dashboard passed: closed, live, fallback, peak retention, window export, synthetic stalls, stale, restart, recovery, switch, disconnect and stop');
  } finally { await browser.close(); }
})().catch(error => { console.error(error); process.exitCode=1; });
