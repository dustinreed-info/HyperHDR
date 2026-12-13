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
      window.setStorage = (key, value) => { window.stored = [key, value]; };
      window.setClassByBool = () => {};
      window.requestLedColorsStart = (rgbw, sampling) => { window.wantSampling = sampling; window.ledStreamActive = true; window.wantOutput = rgbw; };
      window.requestLedImageStart = () => window.imageStreamActive = true;
      window.requestLedImageStop = () => window.imageStreamActive = false;
      window.urls = new Set();
      const create = URL.createObjectURL.bind(URL), revoke = URL.revokeObjectURL.bind(URL);
      URL.createObjectURL = blob => { const url = create(blob); urls.add(url); return url; };
      URL.revokeObjectURL = url => { urls.delete(url); revoke(url); };
    });
    await page.addScriptTag({content:source('js/live_preview.js')});
    const rpc = source('js/hyperhdr.js');
    await page.addScriptTag({content:rpc.slice(rpc.indexOf('async function __sendAsync'), rpc.indexOf('// wrapped server commands'))});
    assert.equal(await page.evaluate(async () => {
      const ws = window.websocket = new EventTarget();
      ws.send = () => {};
      const request = {command:'current-state', subcommand:'ambilight', tan:7};
      const reply = __sendAsync(request);
      for (const data of [new Blob(['binary']), '{', 'null', '{"command":"other","tan":7}',
          '{"command":"current-state-ambilight","tan":7,"success":true}'])
        ws.dispatchEvent(new MessageEvent('message', {data}));
      return (await reply).success;
    }), true);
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
    await page.selectOption('#leds_stage','sampling');
    await page.mouse.move(1279,719);
    await page.evaluate(()=>new Promise(done=>requestAnimationFrame(()=>requestAnimationFrame(done))));
    assert.deepEqual(await page.evaluate(()=>[wantSampling,wantOutput]), [true,false]);
    await page.evaluate(async () => {
      window.labels = [];
      const canvas = document.getElementById('leds_preview_canv');
      // The footer can wrap when switching to Sampling. Observe the new
      // canvas too if ResizeObserver replaces the original element.
      const text = CanvasRenderingContext2D.prototype.fillText;
      CanvasRenderingContext2D.prototype.fillText = function(...args) {
        if (this.canvas.id==='leds_preview_canv') labels.push(args[0]);
        text.apply(this,args);
      };
      const tile = document.createElement('canvas');
      const paint = tile.getContext('2d');
      paint.fillStyle = '#fa6500';
      paint.fillRect(0,0,tile.width,tile.height);
      const blob = await new Promise(resolve => tile.toBlob(resolve));
      $(hyperhdr).trigger({type:'cmd-image-stream-frame', response:blob});
      canvas.onpointerdown({offsetX:canvas.clientWidth * .4, offsetY:canvas.clientHeight * .4});
    });
    await page.waitForFunction(()=>document.getElementById('image_preview_canv').getContext('2d').getImageData(5,5,1,1).data[0]===250);
    const sampling = {width:100,height:80,applied:[5,15,10,20],boxes:[[10,5,70,60,4200,0]]};
    await feed({sampling,leds:[249,101,0]});
    const labels = await page.evaluate(()=>window.labels);
    assert.ok(labels.includes('Crop (px)  T 5  B 15  L 10  R 20'));
    assert.ok(labels.includes('Preview RGB  250 101 0'));
    assert.ok(labels.includes('LED 0  RGB 249 101 0  · 4200 samples'));
    await feed({sampling:{...sampling,boxes:[null]},leds:[0,0,0]});
    assert.equal(await page.evaluate(()=>labels.filter(x=>x.startsWith('LED ')).length),1);
    const mapping = page.locator('#leds_mapping');
    assert.equal(await mapping.inputValue(), 'advanced');
    await page.evaluate(()=>{window.requestMappingType = mode => {window.requestedArea = mode;};});
    await mapping.selectOption('edge_focus');
    assert.equal(await page.evaluate(()=>window.requestedArea),'edge_focus');
    await feed({sampling:{...sampling,edgeFocus:true,boxes:[[10,5,70,60,400,0,'ffffcccc88884444']]},leds:[249,101,0]});
    assert.ok(await page.evaluate(()=>labels.some(label=>label.includes('Edge focus'))));
    const applied = {...sampling,edgeFocus:true,enabled:true};
    await feed({sampling:{...applied,detected:[0,0,1,0],pending:3},leds:[249,101,0]});
    assert.ok(await page.evaluate(()=>labels.includes('Edge focus · Applied (px)  T 5  B 15  L 10  R 20')));
    assert.ok(await page.evaluate(()=>labels.includes('Detected  T 0  B 0  L 1  R 0 · 3 pending')));
    await feed({sampling:applied,leds:[249,101,0]});
    assert.ok(await page.evaluate(()=>labels.includes('Detected  Uncertain')));
    await feed({sampling:{...applied,enabled:false},leds:[249,101,0]});
    assert.ok(await page.evaluate(()=>labels.includes('Detected  Disabled')));
    await feed({sampling:{},leds:[]});
    await feed(ice);
    assert.equal(await page.evaluate(()=>labels.at(-1)), 'Waiting for video samples');
    await page.selectOption('#leds_stage','input');
    assert.equal(await page.evaluate(()=>wantSampling),false);
    assert.equal(await mapping.isVisible(),false);
    await page.evaluate(()=>new Promise(done=>requestAnimationFrame(()=>requestAnimationFrame(done))));
    // Capture the actual composited pixel. Reading the canvas alone would miss
    // both a broken filter and accidentally applying the lift to ICE output.
    const shownPixel = async () => {
      const png = await page.locator('#image_preview_canv').screenshot();
      return page.evaluate(async data => {
        const image = await createImageBitmap(new Blob([new Uint8Array(data)], {type:'image/png'}));
        const c = document.createElement('canvas').getContext('2d');
        c.drawImage(image,100,100,1,1,0,0,1,1);
        return Array.from(c.getImageData(0,0,1,1).data).slice(0,3);
      }, [...png]);
    };
    const lift = page.locator('#leds_brighter');
    const switchLight = () => lift.evaluate(el => el.click());
    const snapshot = () => page.evaluate(()=>document.getElementById('image_preview_canv').toDataURL());
    const original = await snapshot();
    const amber = {leds:[230,152,0]};
    await feed(amber);
    const brighter = await shownPixel();
    await switchLight();
    const raw = await shownPixel();
    assert.ok(brighter[1] > raw[1]+6 && brighter[2]===0);
    assert.deepEqual(await page.evaluate(()=>stored), ['ledsim_brighter','false']);
    assert.equal(await snapshot(), original);
    await switchLight();
    assert.equal(await lift.getAttribute('aria-pressed'), 'true');
    await page.selectOption('#leds_stage','output');
    await feed(ice);
    assert.deepEqual(await shownPixel(),ice.leds);
    await page.selectOption('#leds_stage','input');
    // Render a known native frame and inspect the two canvases independently.
    // A single LED fills the applied picture, with transparent bars on all sides.
    const image = async (w,h) => {
      await page.evaluate(async ([w,h])=>{
        const tile = document.createElement('canvas');
        tile.width=w; tile.height=h;
        const blob = await new Promise(resolve => tile.toBlob(resolve));
        $(hyperhdr).trigger({type:'cmd-image-stream-frame',response:blob});
      },[w,h]);
      await page.waitForFunction(([w,h])=>{
        const canvas=document.getElementById('image_preview_canv');
        return Math.abs(canvas.width/canvas.height-w/h)<.025;
      },[w,h]);
      const [bg,fg]=await page.evaluate(()=>['image','leds'].map(key=>{
        const c=document.getElementById(key+'_preview_canv');
        return [c.width,c.height,c.offsetLeft,c.offsetTop,c.parentNode.offsetWidth,c.parentNode.offsetHeight];
      }));
      assert.deepEqual(bg,fg);
      assert.ok(Math.abs(bg[0]/bg[1]-w/h)<.01);
      assert.ok(Math.abs(2*bg[2]+bg[0]-bg[4])<=1 && Math.abs(2*bg[3]+bg[1]-bg[5])<=1);
    };
    const alpha = (x,y) => page.evaluate(([x,y])=>{
      const canvas=document.getElementById('leds_preview_canv');
      return canvas.getContext('2d').getImageData(x*canvas.width,y*canvas.height,1,1).data[3];
    },[x,y]);
    await image(384,216);
    const crop={width:384,height:216,applied:[4,4,57,56]};
    await feed({leds:ice.leds,crop});
    assert.equal(await alpha(.14,.5),0);
    assert.ok(await alpha(.16,.5)>0);
    assert.equal(await alpha(.87,.5),0);
    for(const key of ['output','white']){
      await page.selectOption('#leds_stage',key);
      await feed({...ice,crop});
      assert.equal(await alpha(.13,.5),0);
      assert.equal(await alpha(.85,.5),255);
      await feed({...ice,crop:{...crop,applied:[27,9,0,0]}});
      assert.equal(await alpha(.5,.1),0);
      assert.equal(await alpha(.5,.92),255);
      assert.equal(await alpha(.5,.98),0);
    }
    await page.selectOption('#leds_stage','input');
    await feed({leds:ice.leds});
    assert.ok(await alpha(.07,.5)>0);
    await image(320,240);
    await feed({leds:ice.leds,crop:{...crop,applied:[0,0,0,0]}});
    assert.ok(await alpha(.07,.5)>0);
    await image(384,216);
    await feed({leds:ice.leds,crop});
    assert.equal(await alpha(.07,.5),0);
    // Drive the combined protocol through a source change and a burst of
    // newer samples while the initial image is still decoding.
    const combined = async (generation, color, count=1) => page.evaluate(async ([generation, color, count])=>{
      const tile=document.createElement('canvas');
      tile.width=384; tile.height=216;
      const ctx=tile.getContext('2d');
      ctx.fillStyle=color;ctx.fillRect(0,0,384,216);
      const blob=await new Promise(resolve=>tile.toBlob(resolve));
      for(let i=0;i<count;i++){
        const result={overlay:'input',generation,leds:[i,60,150],capture:i+1,encoded:i+1,sent:i*2,clockUs:i*20000};
        $(hyperhdr).trigger({type:'cmd-ledcolors-preview-update',response:{result}});
        $(hyperhdr).trigger({type:'cmd-image-stream-frame',response:blob});
      }
    },[generation, color, count]);
    await page.evaluate(()=>{window.previewGeneration=7;});
    await combined(7,'#0b64fa',60);
    await page.waitForFunction(()=>document.getElementById('image_preview_canv').getContext('2d').getImageData(5,5,1,1).data[2]===250);
    await page.waitForFunction(()=>document.getElementById('leds_rates').textContent.includes('JPEG 50'));
    const valid=await snapshot();
    await combined(6,'#ffffff');
    await page.evaluate(()=>new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve))));
    assert.equal(await snapshot(),valid);
    await page.evaluate(()=>{
      const result={overlay:'input',generation:7,repeat:true,leds:[0,170,180],capture:61,encoded:60,sent:124,clockUs:1200000};
      $(hyperhdr).trigger({type:'cmd-ledcolors-preview-update',response:{result}});
    });
    await page.evaluate(()=>new Promise(resolve=>requestAnimationFrame(resolve)));
    assert.equal(await snapshot(),valid);
    assert.deepEqual(await page.locator('#leds_rate option').evaluateAll(opts=>opts.map(o=>o.value)),['0','30','60','120','144']);
    // A source change during the playout delay must release old bitmaps.
    await page.selectOption('#leds_pacing','smooth');
    assert.deepEqual(await page.evaluate(()=>stored), ['ledsim_pacing','smooth']);
    await combined(7,'#ff0000');
    await page.evaluate(()=>{
      window.previewGeneration=8;
      $(hyperhdr).trigger('preview-reset');
    });
    await page.waitForTimeout(210);
    assert.equal(await snapshot(),valid);
    await combined(8,'#00ff00');
    await page.waitForFunction(()=>document.getElementById('image_preview_canv').getContext('2d')
      .getImageData(5,5,1,1).data[1]===255);
    assert.equal(await page.locator('#leds_preview_canv').getAttribute('data-generation'),'8');
    // Repeated metadata should update the LEDs without decoding the still again.
    await page.evaluate(()=>{
      const decode = window.createImageBitmap;
      window.repeatedDecodes = 0;
      window.createImageBitmap = (...args) => { ++window.repeatedDecodes; return decode(...args); };
      const result={overlay:'input',generation:8,repeat:true,leds:[42,170,180],capture:10,encoded:1,
        sent:120,clockUs:1100000,bufferFps:0,skips:0,repeats:9};
      $(hyperhdr).trigger({type:'cmd-ledcolors-preview-update',response:{result}});
    });
    await page.waitForFunction(()=>leds_rates.textContent.includes('Buffers 0 · Input 8'));
    assert.equal(await page.evaluate(()=>window.repeatedDecodes),0);
    // Let the real no-signal timer expire. A still can then resume with just metadata.
    await page.waitForFunction(()=>leds_rates.textContent==='',null,{timeout:5500});
    await page.evaluate(()=>{
      const result={overlay:'input',generation:8,repeat:true,leds:[42,170,180],capture:11,encoded:1,
        sent:121,clockUs:6000000};
      $(hyperhdr).trigger({type:'cmd-ledcolors-preview-update',response:{result}});
    });
    await page.waitForFunction(()=>document.getElementById('image_preview_canv').getContext('2d')
      .getImageData(5,5,1,1).data[1]===255,null,{timeout:1500});
    assert.equal(await page.evaluate(()=>window.repeatedDecodes),1);
    // Record one paced sample and export only local timing values.
    await page.selectOption('#leds_pacing','paced');
    assert.deepEqual(await page.evaluate(()=>stored), ['ledsim_pacing','paced']);
    assert.equal(await page.isVisible('#leds_timing_panel'),false);
    await page.click('#leds_timing');
    await page.evaluate(()=>$(hyperhdr).trigger('preview-reset'));
    await combined(8,'#222266');
    await page.waitForFunction(()=>!leds_timing_export.disabled);
    assert.match(await page.textContent('#leds_timing_stats'),/p95 ms/);
    // Shrinking an open desktop window must leave the export control reachable.
    await page.setViewportSize({width:390, height:850});
    await page.waitForFunction(()=>{
      const rect = live_preview_dialog.getBoundingClientRect();
      return rect.left >= 0 && rect.right <= innerWidth && rect.bottom <= innerHeight;
    });
    const capture = page.waitForEvent('download');
    await page.click('#leds_timing_export');
    const saved = JSON.parse(readFileSync(await (await capture).path(),'utf8'));
    await page.waitForFunction(()=>urls.size===0);
    await page.setViewportSize({width:1280,height:720});
    assert.equal(saved.samples.length,1);
    assert.equal(saved.samples[0].result,'painted');
    assert(saved.samples[0].hold >= 105);
    assert.equal(saved.samples[0].bufferMs,120);
    assert.equal(saved.samples[0].at,0);
    assert(!/clockUs|generation|leds|blob|overlay|data:image/.test(JSON.stringify(saved)));
    await page.evaluate(()=>$(hyperhdr).trigger('preview-reset'));
    assert.equal(await page.isDisabled('#leds_timing_export'),true);
    await page.click('#leds_timing');
    assert.equal(await page.isVisible('#leds_timing_panel'),false);
    await page.selectOption('#leds_pacing','adaptive');
    assert.deepEqual(await page.evaluate(()=>stored), ['ledsim_pacing','adaptive']);
    await page.evaluate(()=>$(hyperhdr).trigger('preview-reset'));
    await combined(8,'#223355');
    await page.waitForFunction(()=>image_preview_canv.getContext('2d').getImageData(5,5,1,1).data[2]===85,null,{timeout:1800});
    await page.selectOption('#leds_pacing','live');
    assert.deepEqual(await page.evaluate(()=>stored), ['ledsim_pacing','live']);
    await page.evaluate(()=>{
      window.previewGeneration=0;
      window.createImageBitmap=undefined;
      for(let i=0;i<10;++i)
        $(hyperhdr).trigger({type:'cmd-image-stream-frame',response:new Blob(['invalid'])});
      if (urls.size !== 1) throw Error('unbounded decodes');
    });
    await page.waitForFunction(()=>urls.size===0);
    await page.evaluate(()=>{
      $(hyperhdr).trigger({type:'cmd-image-stream-frame',response:new Blob(['invalid'])});
      $('#leds_toggle_live_video').click();
    });
    await page.waitForFunction(()=>urls.size===0);
    assert.deepEqual(errors, []);
    console.log('Live preview passed: display-only brightness, input, mixed output, white, sampling, RGB probe, concurrent replies, missing and late samples, decode failures and stop');
  } finally { await browser.close(); }
})().catch(e=>{console.error(e);process.exitCode=1;});
