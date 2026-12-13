// Run the production scheduler against a deterministic clock and the C1's
// observed pattern of 120 ms gaps at half-second intervals. No TV required.
const fs = require('node:fs'), vm = require('node:vm'), assert = require('node:assert/strict');
const code = fs.readFileSync(__dirname + '/../../www/js/live_preview.js','utf8').split('$(document).ready(')[0];
// The viewer log is bounded, drops private metadata and separates skipped
// browser samples from server pacing. No wall clock is needed.
{
  const Timing = vm.runInNewContext(code + '\nPreviewTiming');
  const log = new Timing();
  for(let i=0;i<400;++i) {
    const r = log.receive({clockUs:i*10000, ageUs:2800, leds:[1,2,3], limit:30, skips:i}, i*11, 2);
    if (i%4) log.paint(r, i*11+15);
    else r.result = 'skipped';
  }
  const data = log.export();
  assert.equal(data.samples.length,360);
  assert.equal(data.samples[0].at,0);
  assert.equal(data.samples[1].serverGap,10);
  assert.equal(data.samples[1].serverSkipped,1);
  assert.equal(data.p95.arrival,11);
  assert.equal(data.p95.paint,22);
  assert.equal(data.p95.hold,15);
  assert.equal(data.p95.server,2.8);
  assert.equal(data.p95.decode,null);
  assert.equal(data.missed,90);
  assert(!/clock|leds|skips/.test(JSON.stringify(data)));
  const reset = log.receive({clockUs:0},4500,0);
  log.paint(reset,4550);
  assert.equal(log.rows.length,1);
  assert.equal(log.summary().paint,null);
}
let now = 0, seq = 0, alive = 0, peak = 0, bad = 0;
const callbacks = new Map(), draws = [];
const PreviewBuffer = vm.runInNewContext(code + '\nPreviewBuffer', {
  performance:{now:()=>now},
  requestAnimationFrame:fn=>{ callbacks.set(++seq,fn);return seq; },
  cancelAnimationFrame:key=>callbacks.delete(key)
});
const flush = () => new Promise(resolve=>setImmediate(resolve));

async function decode(blob) {
  if (blob.bad) {bad++;throw new Error('corrupt');}
  peak = Math.max(peak,++alive);
  let closed = false;
  return {id:blob.id,close(){assert(!closed);closed = true;--alive;}};
}

function present({bitmap,meta}) {
  assert.equal(bitmap.id,meta.id);
  draws.push({id:bitmap.id,now});
  bitmap.close();
}

const queue = new PreviewBuffer(decode,present);
function push(id, time, size = 25000, bad = false) {
  queue.push({blob:{size,id,bad},meta:{clockUs:time*1000,id}});
  assert(queue.queue.length <= 24 && queue.bytes <= 4194304);
}

async function tick() {
  await flush();
  assert(callbacks.size <= 1);
  const pending = [...callbacks.values()];
  callbacks.clear();
  for (const fn of pending) fn();
  await flush();
}

(async () => {
  // Adapt to recurring pauses, then shed the reserve on a clean link.
  const auto = new PreviewBuffer(decode,present);
  auto.adaptive = true;
  const inputs = [];
  for (let i=0;i<450;i++) {
    const stamp = i*1000/30, phase = stamp%500;
    inputs.push({id:i,stamp,arrival:i<180 && phase>=380 ? stamp+500-phase : stamp});
  }
  let peakReserve = 0;
  for (let n=0;n<920;++n) {
    now = n*1000/60;
    while (inputs[0]?.arrival <= now+.01) {
      const {id,stamp}=inputs.shift();
      const trace={};
      auto.push({blob:{id,size:14000},meta:{clockUs:stamp*1000,id},trace});
      assert(trace.bufferMs>=6 && trace.bufferMs<=120);
      peakReserve=Math.max(peakReserve,trace.bufferMs);
    }
    await tick();
  }
  assert(peakReserve>=80 && auto.delay===6);
  assert(draws.length>=435);
  assert(draws.every((p,i)=>i===0||p.id>draws[i-1].id));
  assert(draws.filter((p,i)=>i>0 && p.now-draws[i-1].now>100.1).length<=1);
  assert(draws.slice(-20).every(p=>p.now-p.id*1000/30<31));
  assert.equal(alive,0);
  auto.reset();
  assert.equal(auto.delay,80);
  assert.equal(auto.peakLag,0);
  console.log('Adaptive preview recovered to 6 ms after bursts, painted',draws.length,'of 450 frames');
  draws.length=0;
  now=0;
  const arrivals = [];
  for (let i=0;i<600;i++) {
    const time = i*1000/60;
    const phase = time%500;
    arrivals.push({id:i,time,arrival:phase < 380 ? time : time+500-phase});
  }
  for (let i=0;i<620;i++) {
    now = i*1000/60;
    while (arrivals[0]?.arrival <= now+.01) {
      const f = arrivals.shift();
      push(f.id,f.time);
    }
    await tick();
  }
  assert.deepEqual(draws.map(f=>f.id),Array.from({length:600},(_,i)=>i));
  assert(draws.every(f=>Math.abs(f.now-f.id*1000/60-150)<.01));
  assert(peak<=3);
  assert.equal(alive,0);
  // Keep a single decoder even when a tab stalls and the queue overflows.
  for(let i=0;i<100;i++) push(i,now+i,400000);
  assert(queue.queue.length<=10);
  queue.reset();
  await tick();
  assert.equal(alive,0);
  assert.equal(draws.length,600);
  push(1,now,4194305);
  assert.equal(queue.queue.length,0);
  push(2,now,32000,true);
  push(3,now+20);
  await tick();
  now+=180;
  await tick();
  assert.equal(bad,1);
  assert.equal(draws.at(-1).id,3);
  push(4,now);
  await flush();
  push(5,10); // remote restart
  now+=160;
  await tick();
  assert.equal(draws.at(-1).id,5);
  assert.equal(draws.length,602);
  queue.reset();
  assert.equal(alive,0);
  assert.equal(callbacks.size,0);
  // A reuse can complete synchronously as tick refills the queue. It must
  // never arm a second animation callback or decode an already shown still.
  const still = {size:30000,id:8};
  let shown, painted = 0, decodes = 0;
  const reuse = new PreviewBuffer(async blob => {++decodes;return decode(blob);}, frame => {
    assert.equal(frame.meta.serial, ++painted);
    frame.bitmap?.close();
    shown = frame.blob;
  }, blob => blob === shown);
  for (let i = 1; i <= 70; ++i) {
    now += 1000/60;
    if (i <= 60) reuse.push({blob:still,meta:{serial:i,clockUs:now*1000}});
    await tick();
  }
  assert.equal(painted,60);
  assert.equal(decodes,3);
  assert.equal(alive,0);
  assert.equal(callbacks.size,0);
  // A decoder that needs three refreshes per JPEG should skip compressed
  // samples before doing the work, without starving the canvas under load.
  let finish, slowDecodes = 0;
  const slowDraws = [];
  const slow = new PreviewBuffer(blob=>new Promise(resolve=>{
    ++slowDecodes;
    finish = () => { finish = null;resolve({id:blob.id}); };
  }), ({bitmap,meta})=>{
    assert.equal(bitmap.id,meta.id);
    slowDraws.push({now,delay:now-meta.clockUs/1000});
  });
  for (let i=0; i<300; ++i) {
    now += 1000/60;
    if (i%3 === 0 && finish) { finish();await flush(); }
    slow.push({blob:{id:i,size:16000},meta:{id:i,clockUs:now*1000}});
    await tick();
  }
  slow.reset();
  if (finish) finish();
  await flush();
  console.log("50 ms decoder",slowDraws.length,"paints, worst delay",Math.round(Math.max(...slowDraws.map(f=>f.delay))),"ms");
  assert(slowDraws.length>85 && slowDecodes<=101);
  assert(Math.max(...slowDraws.map(f=>f.delay))<235);
  assert.equal(callbacks.size,0);
  console.log('Smooth preview passed 600 timed samples, 60 still overlays, bounded overload, reset, decoder failure and clock restart');
})().catch(e=>{console.error(e);process.exitCode=1;});

// Link a controller window to the nearest preview input, including JPEG age.
{
  const Delivery = vm.runInNewContext(code + '\nPreviewDelivery');
  const link = new Delivery();
  const packet = n => ({instance:1, priority:100, sampleClockUs:n*1000000, input:{received:n*60, gaps:0},
    output:{sent:n*125, errors:0, gaps:0, queueBusy:n*8, paced:0,priorityWrites:n*2,queueRuns50:n*3},
    controller:{active:true, uptime:n, sampleAge:900, age:5, format:'RGBW64', drop:0, discard:0, gaps:n,
      delivery:{ready:n*125, shown:n*72, coalesced:n*53, rapidReplacements:n*36, cleared:0, pending:false}}});
  const rows = [{clock:1080000,serverAge:0},{clock:1110000,serverAge:10},{clock:1112000,serverAge:0}];
  assert.match(link.sample(packet(1),rows),/Measuring/);
  assert.match(link.sample(packet(2),rows),/Input 60 .*TX 125 .*Fresh 72.*bursts/);
  assert.equal(rows[1].delivery.offsetMs,0);
  assert.equal(rows[1].delivery.rapid,36);
  assert.equal(rows[1].delivery.priorityWrites,2);
  assert.equal(rows[1].delivery.queueRuns50,3);
  const older = new Delivery();
  const legacy = packet(1);
  delete legacy.output.queueRuns50;
  older.sample(legacy,rows);
  older.sample(packet(2),rows);
  assert.equal(rows[1].delivery.queueRuns50,null);
  assert.equal(rows[2].delivery,undefined);
  assert.match(link.sample(packet(2),rows),/new controller/);
  assert.match(link.sample(packet(3),rows),/matching/);
  const stale=packet(4);
  stale.controller.sampleAge=2500;
  assert.match(link.sample(stale,rows),/Stale/);
  assert.match(link.sample(packet(5),rows),/Measuring/);
  assert.match(link.sample(packet(1),rows),/Measuring/);
  assert.match(link.sample({},rows),/Waiting/);
}
