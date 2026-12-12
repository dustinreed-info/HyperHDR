// Browser regression for the preview controls using a local synthetic source.
const {chromium} = require('playwright-core');
const {readFileSync} = require('node:fs');
const assert = require('node:assert/strict');
const source = file => readFileSync(__dirname + '/../../www/' + file, 'utf8');

(async () => {
  const browser = await chromium.launch({executablePath: process.env.CHROMIUM});
  try {
    const page = await browser.newPage();
    const errors = [];
    page.on('pageerror', e => errors.push(e.message));
    const html = source('index.html');
    await page.setContent('<button id="btn_open_ledsim"></button><img id="left_top_hyperhdr_logo">' +
      html.slice(html.indexOf('<div id="live_preview_dialog"'), html.indexOf('<!-- Bootstrap Core JavaScript -->')));
    await page.addScriptTag({content:source('js/lib/jquery.min.js')});
    await page.evaluate(() => {
      window.hyperhdr = {};
      window.serverConfig = {device:{type:'wled', useDdp:true, ddp16bit:true, enable_ice_rgbw:true},
        leds:[{hmin:0, vmin:0, hmax:1, vmax:1}]};
      $.i18n = key => key;
      $.fn.dialog = function(opts) {
        this.prepend('<div data-role="header">Preview</div>');
        this.find("svg").width(14).height(14);
        return {open:()=>{ this.width(550).height(450).show(); opts.opened(); }};
      };
      window.getStorage = () => null;
      window.setClassByBool = () => {};
      window.requestLedColorsStart = rgbw => { window.ledStreamActive = true; window.wantOutput = rgbw; };
      window.requestLedImageStart = () => window.imageStreamActive = true;
      window.requestLedImageStop = () => window.imageStreamActive = false;
      window.urls = new Set();
      const create = URL.createObjectURL.bind(URL), revoke = URL.revokeObjectURL.bind(URL);
      URL.createObjectURL = blob => { const url = create(blob); urls.add(url); return url; };
      URL.revokeObjectURL = url => { urls.delete(url); revoke(url); };
    });
    await page.addScriptTag({content:source('js/live_preview.js')});
    await page.waitForFunction(()=> $.isReady);
    await page.click('#btn_open_ledsim');
    await page.waitForSelector('#leds_preview_canv');
    const feed = result => page.evaluate(result => {
      $(hyperhdr).trigger({type:'cmd-ledcolors-ledstream-update', response:{result}});
      return [...document.getElementById('leds_preview_canv').getContext('2d').getImageData(100,100,1,1).data];
    }, result);
    const ice = {rgbw:true, leds:[220,150,100], white:[48]};
    assert.equal(await page.evaluate(()=>wantOutput), false);
    await page.selectOption('#leds_stage','output');
    assert.equal(await page.evaluate(()=>wantOutput), true);
    assert.deepEqual(await feed(ice), [220,150,100,255]);
    assert.deepEqual(await feed({leds:[0,0,0]}), [220,150,100,255]);
    await page.selectOption('#leds_stage','white');
    assert.deepEqual(await feed(ice), [48,48,48,255]);
    assert.deepEqual(await feed({rgbw:true}), [0,0,0,0]);
    await page.selectOption('#leds_stage','input');
    assert.equal(await page.evaluate(()=>wantOutput), false);
    await page.evaluate(()=> document.getElementById('leds_toggle_live_video').click());
    await page.evaluate(()=>{
      for(let i=0;i<10;++i)
        $(hyperhdr).trigger({type:'cmd-image-stream-frame',response:new Blob(['invalid'])});
      if (urls.size !== 1) throw Error('unbounded decodes');
    });
    await page.waitForFunction(()=>urls.size===0);
    await page.evaluate(()=>{
      $(hyperhdr).trigger({type:'cmd-image-stream-frame',response:new Blob(['invalid'])});
      $('#leds_toggle_live_video').click();
    });
    assert.equal(await page.evaluate(()=>urls.size),0);
    assert.deepEqual(errors, []);
    console.log('Live preview passed: input, mixed output, white, missing and late samples, decode failures and stop');
  } finally { await browser.close(); }
})().catch(e=>{console.error(e);process.exitCode=1;});
