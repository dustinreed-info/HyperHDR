// Exercise the real dialog against deterministic post-mixer samples without changing any devices.
const {chromium} = require('playwright-core');
const assert = require('node:assert/strict');

(async () => {
  const browser = await chromium.launch({executablePath:process.env.CHROMIUM});
  try {
    for (const width of [1280,390]) {
      const page = await browser.newPage({viewport:{width,height:860}});
      const errors = [];
      page.on('pageerror', e=>errors.push(e.message));
      page.setDefaultTimeout(4500);
      await page.setContent('<button id="ice_open">ICE A/B</button>');
      await page.evaluate(()=>{
        window.$ = ()=>({ready:fn=>fn()});
        window.currentHyperHdrInstance = 3;
        window.serverConfig = {leds:[{hmin:0,hmax:.5,vmin:0,vmax:.15},{hmin:.5,hmax:1,vmin:0,vmax:.15}]};
        const common={white:[1,1,1],threshold:.2,intensity:1.8};
        const profiles={};
        for (const name of ['base','sdr','hdr10','dolby','hlg','game'])
          profiles[name]={standard:common, enhanced:{...common,shadows:1,reserve:0}};
        const defaults={engine:'enhanced',mode:'auto',version:1,profiles};
        let saved=defaults, active=defaults, undo, revision=1;
        window.count=0;
        window.sendAsyncToHyperhdr=async (cmd,sub,args)=>{
          if (cmd!=='current-state'||sub!=='ice'||args.instance!==3) throw Error('Wrong request');
          if (args.action==='save') { undo=saved; active=saved=JSON.parse(args.bank); }
          if (args.action==='undo') active=saved=undo;
          if (args.action==='try') active=JSON.parse(args.bank);
          if (args.action==='restore') active=saved;
          if (!['read','compare'].includes(args.action)) revision++;
          const info={source:'hdr10',profile:'hdr10',engine:active.engine,undo:!!undo,revision,remaining:active===saved?0:29800};
          if (args.action==='compare') {
            count++;
            info.sample={serial:count*15,timeMs:count*120,transitions:count*15,
              standard:[65535,0,0,0,65535,0,0,0],enhanced:[0,65535,0,0,0,0,65535,0],
              totals:[[count*257*15,0],[2*count,0],[0,0],[0,0]]};
          } else Object.assign(info,{bank:active,defaults});
          return {success:true,info:structuredClone(info)};
        };
      });
      await page.addScriptTag({path:__dirname+'/../../www/js/ice_studio.js'});
      await page.click('#ice_open');
      await page.waitForFunction(()=>ice_standard.textContent.includes('ΔW 1.000'));
      assert.ok(await page.evaluate(()=>ice_studio.scrollWidth<=ice_studio.clientWidth));
      for (const view of ['diff','split','side']) {
        await page.selectOption('#ice_view',view);
        await page.selectOption('#ice_signal','w');
        await page.selectOption('#ice_signal','rgb');
        await page.click('#ice_picture',{position:{x:10,y:10}});
      }
      await page.click('#ice_a');
      await page.waitForFunction(()=>ice_status.textContent.includes('Standard on lights'));
      await page.click('#ice_restore');
      await page.waitForFunction(()=>ice_status.textContent.includes('Enhanced on lights'));
      await page.click('#ice_settings summary');
      await page.selectOption('#ice_mode','game');
      assert.equal(await page.inputValue('#ice_edit'),'game');
      const adaptive=page.locator('#ice_controls_b input[type=checkbox]');
      assert.equal(await adaptive.isChecked(),false);
      await adaptive.check();
      const field=page.locator('#ice_controls_b input[type=number]').last();
      await field.fill('.65');
      await page.selectOption('#ice_edit','sdr');
      await page.selectOption('#ice_copyfrom','game');
      await page.click('#ice_copy');
      assert.equal(await adaptive.isChecked(),true);
      assert.equal(await field.inputValue(),'0.65');
      await page.click('#ice_reset');
      assert.equal(await adaptive.isChecked(),false);
      assert.equal(await field.inputValue(),'0');
      await page.selectOption('#ice_engine','standard');
      await page.click('#ice_save');
      await page.click('#ice_undo');
      assert.equal(await page.inputValue('#ice_engine'),'enhanced');
      await page.locator('#ice_file').setInputFiles({name:'bad.json',mimeType:'application/json',buffer:Buffer.from('{}')});
      await page.waitForFunction(()=>ice_problem.textContent.includes('Invalid'));
      const [download] = await Promise.all([page.waitForEvent('download'),page.click('#ice_export')]);
      assert.equal(download.suggestedFilename(),'ice-profiles.json');
      await page.click('#ice_exit');
      await page.waitForTimeout(250);
      const stopped=await page.evaluate(()=>count);
      await page.waitForTimeout(350);
      assert.equal(await page.evaluate(()=>count),stopped);
      assert.deepEqual(errors,[]);
      await page.close();
      console.log(width,'comparison, counters, controls, import validation, export and stop passed');
    }
  } finally { await browser.close(); }
})().catch(e=>{console.error(e);process.exitCode=1;});
