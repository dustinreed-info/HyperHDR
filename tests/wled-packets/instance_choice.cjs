// The page must keep the chosen instance over a restart and not open one whose LED output is off.
const assert = require('node:assert/strict');
const {readFileSync} = require('node:fs');
const vm = require('node:vm');
const source = readFileSync(__dirname + '/../../www/js/ui_utils.js', 'utf8');
const code = source.slice(source.indexOf('function instanceExists('), source.indexOf('function loadContent('));

function page(stored, running, output, current = 0) {
  const store = {value: stored}, switched = [];
  const window = {currentHyperHdrInstance: current, serverInfo: {
    instance: running.map((on, instance) => ({instance, running: on})), components: [{name: 'LEDDEVICE', enabled: output}]}};
  const context = vm.createContext({window, getStorage: () => store.value,
    instanceSwitch: inst => { switched.push(inst); store.value = String(inst); window.currentHyperHdrInstance = inst; }});
  vm.runInContext(code, context);
  return {window, switched, store, open: () => vm.runInContext('openPreferredInstance()', context), exists: i => vm.runInContext(`instanceExists(${i})`, context)};
}
let p = page(null, [true, true], false); p.open(); p.open(); assert.deepEqual(p.switched, [1]);      // no choice, output off
p = page(null, [true, true], true); p.open(); assert.deepEqual(p.switched, []);                       // no choice, output on
p = page('0', [true, true], false); p.open(); assert.deepEqual(p.switched, []);                       // chosen on purpose
p = page('1', [true, true], true); p.open(); p.open(); assert.deepEqual(p.switched, [1]);             // chosen earlier
p = page('1', [true, false], false); p.open(); assert.deepEqual(p.switched, []); assert.ok(p.exists(1)); // still starting
p.window.serverInfo.instance[1].running = true; p.open(); assert.deepEqual(p.switched, [1]);          // now it runs
p = page(null, [true], false); p.open(); assert.deepEqual(p.switched, []); assert.ok(!p.exists(1));   // only one instance
console.log('instance choice: all checks passed');
