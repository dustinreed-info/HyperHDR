// Run the production scheduler against a deterministic clock and the C1's
// observed pattern of 120 ms gaps at half-second intervals. No TV required.
const fs = require('node:fs'), vm = require('node:vm'), assert = require('node:assert/strict');
const code = fs.readFileSync(__dirname + '/../../www/js/live_preview.js','utf8').split('$(document).ready(')[0];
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
  console.log('Smooth preview passed 600 timed samples, bounded overload, reset, decoder failure and clock restart');
})().catch(e=>{console.error(e);process.exitCode=1;});
