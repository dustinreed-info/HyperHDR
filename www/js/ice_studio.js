// The comparison is a pair of post-smoothing LED frames. It has its own
// sample clock and never substitutes video colors for a missing output.
$(document).ready(function() {
	const open = document.getElementById('ice_open');
	if (!open) return;
	const panel = document.createElement('dialog');
	panel.id = 'ice_studio';
	panel.setAttribute('aria-labelledby','ice_heading');
	panel.innerHTML = `
	<style>
	#ice_studio {color-scheme:dark;color:#edf3fc;background:#101824;border:1px solid #46576a;
		border-radius:16px;padding:18px;width:min(96vw,960px);max-height:94vh;overflow:auto;margin:auto;font-size:14px}
	#ice_studio::backdrop {background:#050b16bd}
	#ice_studio .ice_line {display:flex;flex-wrap:wrap;align-items:center;gap:8px;margin:8px 0}
	#ice_studio h2 {font-size:21px;margin:0 auto 0 0;color:#fff}
	#ice_studio label {font-size:12px;color:#c2d2e7;margin:0;font-weight:500}
	#ice_studio :is(input,select,button) {font:inherit;color:#f0f6ff;background:#1d2b3e;border:1px solid #445670;
		border-radius:6px;min-height:32px;padding:5px 8px;max-width:100%}
	#ice_studio button {cursor:pointer}
	#ice_studio button:hover {background:#354862}
	#ice_studio button:disabled {opacity:.5;cursor:default}
	#ice_studio input {width:72px;display:block}
	#ice_studio input[type=checkbox] {width:auto;display:inline;accent-color:#68dae3}
	#ice_studio .ice_action {background:#146c64;border-color:#50a79e}
	#ice_studio canvas {width:100%;display:block;border-radius:9px;background:#050910}
	#ice_studio .ice_pair {display:grid;grid-template-columns:1fr 1fr;gap:12px;margin:10px 0}
	#ice_studio .ice_pair section {min-width:0;background:#162235;padding:10px;border-radius:9px}
	#ice_studio .ice_reading {font-size:12px;color:#d5e6ff;min-height:3.5em;font-variant-numeric:tabular-nums}
	#ice_studio small {color:#b8c7db;display:block;font-size:12px}
	#ice_status {color:#8aead8}
	#ice_problem {color:#ffbfa9}
	#ice_studio summary {cursor:pointer;color:#c8def6}
	@media(max-width:640px){#ice_studio .ice_pair {grid-template-columns:1fr} #ice_studio {padding:10px}}
	</style>
	<div class="ice_line"><h2 id="ice_heading">ICE comparison</h2><button id="ice_exit">Close</button></div>
	<small>Calculated LED drive from one shared input. The device white point and intensity are the common reference. Estimates exclude controller dimming, dithering and the wall. Trials change the lights for 30 seconds.</small>
	<div class="ice_line"><span id="ice_status" role="status">Connecting…</span><span id="ice_problem" role="alert"></span></div>
	<div class="ice_line">
		<select id="ice_view" aria-label="Comparison"><option value="side">Side by side</option><option value="split">Split at center</option><option value="diff">Difference ×4</option></select>
		<select id="ice_signal" aria-label="Signal"><option value="mix">Combined estimate</option><option value="rgb">RGB drive</option><option value="w">White drive</option></select>
		<label>LED index <input id="ice_led" type="number" min="0" step="1" value="0" style="display:inline-block"></label>
		<button id="ice_report">Export readings</button>
	</div>
	<canvas id="ice_picture" width="1100" height="260" aria-label="Standard and Enhanced LED layouts"></canvas>
	<div class="ice_pair">
		<section><b>A · Standard ICE</b><div id="ice_standard" class="ice_reading"></div><button id="ice_a" class="ice_action">Try Standard</button></section>
		<section><b>B · Enhanced ICE</b><div id="ice_enhanced" class="ice_reading"></div><button id="ice_b" class="ice_action">Try Enhanced</button></section>
	</div>
	<canvas id="ice_graph" width="1100" height="135" aria-label="Selected LED RGB and white drive history"></canvas>
	<small>RGB and white drive, A solid and B dashed. ΔW and dark flips cover every paired output tick in this window. ΔW is the mean absolute white step. Dark flips count rounded changes below two drive units. The plot samples at a lower rate.</small>
	<div class="ice_line"><button id="ice_restore">Restore saved</button><button id="ice_undo">Undo last save</button><button id="ice_reload">Reload</button></div>
	<details id="ice_settings"><summary>Calibration profiles and engine settings</summary>
	<div class="ice_line"><label>Use <select id="ice_mode"></select></label><label>Edit <select id="ice_edit"></select></label>
		<label>Copy from <select id="ice_copyfrom"></select></label><button id="ice_copy">Copy pair</button>
		<button id="ice_reset">Reset pair</button></div>
	<div class="ice_pair"><section><b>Standard</b><div id="ice_controls_a" class="ice_line"></div>
		<small>Smaller white coefficients limit extraction. Any zero coefficient disables white.</small></section>
		<section><b>Enhanced</b><div id="ice_controls_b" class="ice_line"></div>
		<small>White coefficients model the emitter. Zero removes a channel constraint. All zero disables white. RGB reserve reduces white in tinted colors. Adaptive RGBW steadies near-black and white levels, keeps more tinted highlights on RGB and responds immediately to large changes. Try it with Full precision first.</small></section></div>
	<small>Mixer 1 bypasses the ramp. Adjust the white response to your own strip. A warmer die may contribute less blue. Auto uses the reported input, with Game taking priority. Missing mode information uses Base. Profiles override the device mixer once saved. Reset copies the current device values.</small>
	<div class="ice_line"><label>Saved engine <select id="ice_engine"><option value="standard">Standard</option><option value="enhanced">Enhanced</option></select></label>
	<button id="ice_save" class="ice_action">Save and apply</button>
	<button id="ice_export">Export profiles</button><button id="ice_import">Import draft</button><input id="ice_file" type="file" accept=".json" hidden></div>
	<small>Edits stay in the draft until you try or save. Trial buttons use the selected mode. Restore discards the draft. Save stores both engines for all modes on this HyperHDR instance.</small>
	</details>`;
	document.body.appendChild(panel);
	const el = key => panel.querySelector('#ice_' + key);
	const names = {base:'Base',sdr:'SDR',hdr10:'HDR10',dolby:'Dolby Vision',hlg:'HLG',game:'Game'};
	const engines = ['standard','enhanced'];
	const clone = value => JSON.parse(JSON.stringify(value));
	const fields = [['threshold','Mixer',0,1],['intensity','Intensity',.5,5],['r','White R',0,1],['g','White G',0,1],['b','White B',0,1],['reserve','RGB reserve',0,1]];
	let bank, defaults, current, instance, revision, timer, history = [], selected, busy, epoch = 0, tan = 7010;
	function enabled(value) {
		for (const control of panel.querySelectorAll('button, select, input'))
			if (control !== el('exit') && control !== el('reload')) control.disabled = !value;
	}
	const error = message => { el('problem').textContent = message; };
	el('mode').add(new Option('Auto','auto'));
	for (const [key,name] of Object.entries(names))
		for (const id of ['mode','edit','copyfrom']) el(id).add(new Option(name,key));
	const fieldsFor = engine => fields.slice(0, engine === 'standard' ? 5 : 6);

	function check(data) {
		if (data.version !== 1 || !engines.includes(data.engine) || !['auto',...Object.keys(names)].includes(data.mode)
				|| Object.keys(data).length !== 4 || Object.keys(data.profiles).length !== 6) throw Error();
		for (const key of Object.keys(names)) {
			const pair = data.profiles[key];
			if (Object.keys(pair).length !== 2) throw Error();
			for (const e of engines) {
				const v = pair[e];
				const adaptive = e === 'enhanced' && 'adaptive' in v;
				if (adaptive && typeof v.adaptive !== 'boolean') throw Error();
				if (Object.keys(v).length !== (e === 'enhanced' ? 5 + Number(adaptive) : 3) || !Array.isArray(v.white) || v.white.length !== 3) throw Error();
				if (e === 'enhanced' && ![0,1,2].includes(v.shadows)) throw Error();
				for (const [id,,lo,hi] of fieldsFor(e)) {
					const n = id.length === 1 ? v.white['rgb'.indexOf(id)] : v[id];
					if (!Number.isFinite(n) || n < lo || n > hi) throw Error();
				}
			}
		}
	}

	function edit() {
		selected = el('edit').value;
		el('mode').value = bank.mode;
		el('engine').value = bank.engine;
		for (const engine of engines) {
			const target = el(engine === 'standard' ? 'controls_a' : 'controls_b');
			const data = bank.profiles[selected][engine];
			target.replaceChildren();
			for (const [id, label, min, max] of fieldsFor(engine)) {
				const wrap = document.createElement('label'), field = document.createElement('input');
				wrap.textContent = label;
				const key = id.length === 1 ? 'rgb'.indexOf(id) : id;
				const holder = id.length === 1 ? data.white : data;
				Object.assign(field,{type:'number', min, max, step:'any', value:holder[key]});
				field.oninput = () => { holder[key] = field.valueAsNumber; };
				wrap.append(field);
				target.append(wrap);
			}
			if (engine === 'enhanced') {
				const guard = document.createElement('select');
				guard.setAttribute('aria-label','Shadow handling');
				['Full precision','Round first step','Steady first step'].forEach((v,i)=>guard.add(new Option(v,i)));
				guard.value = data.shadows;
				guard.onchange = () => { data.shadows = Number(guard.value); };
				const label = document.createElement('label'), adaptive = document.createElement('input');
				adaptive.type = 'checkbox';
				adaptive.checked = data.adaptive === true;
				adaptive.onchange = () => {
					if (adaptive.checked) data.adaptive = true;
					else delete data.adaptive;
				};
				label.append(adaptive, ' Adaptive RGBW (experimental)');
				target.append(guard, label);
			}
		}
	}

	// Hold the emitter estimate constant across A and B. The device's original
	// calibration is the reference even when comparing two different profiles.
	function stats(raw, index) {
		const d = raw.slice(4*index,4*index+4).map(x => x / 257);
		const emitter = defaults.profiles.base.enhanced;
		const white = emitter.white.map(x => x * d[3] * emitter.intensity);
		const mix = white.map((x,i) => x + d[i]);
		const luma = v => .2126*v[0] + .7152*v[1] + .0722*v[2];
		const brightness = luma(mix);
		return {d,mix,brightness:brightness/2.55,share:brightness ? 100*luma(white)/brightness : 0};
	}

	function draw() {
		if (!history.length) return;
		const frame = history.at(-1);
		const n = frame.standard.length / 4;
		const led = Math.min(n-1,Math.max(0,Math.trunc(Number(el('led').value)||0)));
		const view = el('view').value, signal = el('signal').value;
		const canvas = el('picture'), ctx = canvas.getContext('2d');
		const span = view === 'side' ? canvas.width/2 : canvas.width;
		ctx.clearRect(0,0,canvas.width,canvas.height);
		const display = s => signal === 'rgb' ? s.d.slice(0,3) : signal === 'w' ? Array(3).fill(s.d[3]) : s.mix;
		const shapes = window.serverConfig?.leds || [];
		const boxes = [];
		for (let i = 0; i < n; ++i) {
			const zone = shapes.length === n ? shapes[i] : null;
			const x = zone ? (zone.hmin + zone.hmax)/2 : (i+.5)/n;
			const y = zone ? (zone.vmin + zone.vmax)/2 : .5;
			const colors = engines.map(e=>display(stats(frame[e],i)));
			const w = zone ? Math.max(4,(zone.hmax-zone.hmin)*(span-30)) : (span-30)/n;
			const h = zone ? Math.max(4,(zone.vmax-zone.vmin)*192) : 100;
			const paint = (rgb,offset) => {
				const cx = offset + 15+x*(span-30), cy = 40+y*192;
				ctx.fillStyle = 'rgb('+rgb.map(v=>Math.round(Math.min(255,v))).join(',')+')';
				ctx.fillRect(cx-w/2,cy-h/2,w,h);
				boxes.push({cx,cy,w,h,i});
			};
			if (view === 'side') { paint(colors[0],0); paint(colors[1],span); }
			else if (view === 'diff') {
				const delta = colors[0].map((x,c)=>Math.abs(x-colors[1][c])*4);
				paint(delta,0);
			} else paint(colors[Number(x>=.5)],0);
		}
		ctx.strokeStyle='#fff';ctx.lineWidth=2;
		for (const p of boxes) if (p.i === led) ctx.strokeRect(p.cx-p.w/2,p.cy-p.h/2,p.w,p.h);
		canvas.onclick = event => {
			const rect = canvas.getBoundingClientRect();
			const x = (event.clientX-rect.left)*canvas.width/rect.width, y = (event.clientY-rect.top)*canvas.height/rect.height;
			const distance = p => (p.cx-x)**2+(p.cy-y)**2;
			el('led').value = boxes.reduce((a,b)=>distance(a)<distance(b)?a:b).i;
			draw();
		};
		ctx.font = canvas.clientWidth < 520 ? 'bold 30px system-ui' : 'bold 20px system-ui';ctx.fillStyle='#d8e7fc';
		ctx.fillText(view === 'diff' ? 'Absolute difference ×4' : 'A   Standard',16,25);
		if (view !== 'diff') ctx.fillText('B   Enhanced',566,25);
		if (view === 'split') ctx.fillRect(549,36,2,202);

		const graph = el('graph').getContext('2d');
		graph.clearRect(0,0,1100,135);
		const traces = engines.map(e=>history.map(row=>stats(row[e],led).d));
		let peak = 2;
		for (const rows of traces) for (const d of rows) peak = Math.max(peak,...d);
		const time = t => (t - history[0].timeMs) >>> 0;
		const duration = Math.max(1,time(frame.timeMs));
		for (let j=0;j<2;j++) {
			const engine = engines[j], s = stats(frame[engine],led), rows = traces[j];
			const ticks = frame.transitions - history[0].transitions;
			const change = n => (frame.totals[n][led] - history[0].totals[n][led]) >>> 0;
			const delta = change(j*2) / 257, flips = change(j*2+1);
			el(engine).textContent = 'RGBW '+s.d.map(x=>x.toFixed(2)).join(' / ')+
				' · White share '+s.share.toFixed(1)+'% · Estimated Y '+s.brightness.toFixed(1)+
				'% · ΔW '+(delta/Math.max(1,ticks)).toFixed(3)+' · Dark flips '+flips;
			graph.setLineDash(j ? [6,5] : []);
			graph.lineWidth = j ? 2 : 3;
			['#ff6666','#56e599','#689fff','#f8fafb'].forEach((color,k)=>{
				graph.strokeStyle=color; graph.beginPath();
				rows.forEach((d,i)=> graph.lineTo(58+1022*time(history[i].timeMs)/duration,114-d[k]*100/peak));
				graph.stroke();
			});
		}
		graph.font = graph.canvas.clientWidth < 520 ? '23px system-ui' : '16px system-ui';graph.fillStyle='#b3c3de';
		graph.fillText(peak.toFixed(1),4,20); graph.fillText('0',10,118);
		graph.fillText((duration/1000).toFixed(1)+' s  ·  '+history.length+' samples  ·  '+(frame.transitions-history[0].transitions)+' transitions',60,132);
	}

	function clearHistory() {
		history = [];
		for (const key of ['graph','picture']) el(key).getContext('2d').clearRect(0,0,1100,260);
		for (const key of engines) el(key).textContent = 'Waiting for RGBW64 output…';
	}

	function download(name, data) {
		const link = document.createElement('a');
		link.href = URL.createObjectURL(new Blob([JSON.stringify(data)],{type:'application/json'}));
		link.download = name+'.json';
		link.click();
		setTimeout(()=>URL.revokeObjectURL(link.href),1000);
	}

	async function request(action, engine) {
		if (busy && action !== 'compare') return;
		const token = ++epoch;
		clearTimeout(timer);
		if (Number(window.currentHyperHdrInstance) !== instance) return panel.close();
		const writing = action === 'try' || action === 'save';
		if (action !== 'compare') {
			busy = true;
			error('');
		}
		try {
			const query = {instance,action};
			if (writing) {
				check(bank);
				query.bank = JSON.stringify({...bank,engine:engine || bank.engine});
			}
			if (writing || action === 'undo') query.revision = revision;
			const result = await window.sendAsyncToHyperhdr('current-state','ice',query,++tan);
			if (!panel.open || token !== epoch) return;
			if (!result?.success || !result.info) throw Error('Check access and RGBW64 settings, then reload.');
			const data = result.info;
			const previous = revision;
			if (data.bank) {
				check(data.bank);
				enabled(true);
				defaults = data.defaults;
				if (action !== 'try') {
					bank = clone(data.bank);
					el('edit').value = data.profile;
					edit();
				}
				el('save').disabled = data.readOnly;
				el('undo').disabled = data.readOnly || !data.undo;
				current = data.bank;
			}
			if (action === 'compare' && data.revision !== previous) {
				// A profile changed, another client saved, or a timed trial ended.
				// Refresh the reference for the next report. Preserve unsaved edits.
				const fresh = await window.sendAsyncToHyperhdr('current-state','ice',{instance,action:'read'},++tan);
				if (!panel.open || token !== epoch) return;
				if (!fresh?.info?.bank || fresh.info.revision !== data.revision) throw Error('Profile changed. Reload to retry.');
				current = fresh.info.bank;
				if (JSON.stringify(current) !== JSON.stringify(bank)) error('Displayed settings are a draft. Reload for active settings.');
			}
			revision = data.revision;
			if (revision !== previous) clearHistory();
			el('status').textContent = (data.engine === 'standard' ? 'Standard' : 'Enhanced')+
				' on lights · '+names[data.profile]+' · Input '+names[data.source]+
				(data.remaining ? ' · Trial '+Math.ceil(data.remaining/1000)+' s' : ' · Saved');
			const frame = data.sample;
			if (frame?.serial && frame.standard.length && frame.standard.length === frame.enhanced.length) {
				if (history.length && (history.at(-1).standard.length !== frame.standard.length ||
					frame.transitions < history.at(-1).transitions ||
					frame.transitions - history.at(-1).transitions !== ((frame.serial-history.at(-1).serial) >>> 0))) clearHistory();
				if (history.at(-1)?.serial !== frame.serial) {
					el('led').max = frame.standard.length/4 - 1;
					history.push(frame);
					if (history.length > 100) history.shift();
					draw();
				}
			} else if (action === 'compare') clearHistory();
		} catch (e) {
			if (token === epoch) {
				error(e.message || 'Check profile values and ranges.');
				if (action === 'compare') clearHistory();
			}
		} finally {
			if (token === epoch) {
				busy = false;
				if (bank && panel.open && !document.hidden)
					timer = setTimeout(()=>request('compare'),125);
			}
		}
	}

	function apply(action,engine) {
		if (!busy && (bank || action === 'read')) request(action,engine);
	}
	el('view').onchange = el('signal').onchange = el('led').oninput = draw;
	el('edit').onchange = edit;
	el('mode').onchange = () => {
		bank.mode = el('mode').value;
		if (bank.mode !== 'auto') {
			el('edit').value = bank.mode;
			edit();
		}
	};
	el('engine').onchange = () => { bank.engine = el('engine').value; };
	el('copy').onclick = () => {
		bank.profiles[selected] = clone(bank.profiles[el('copyfrom').value]);
		edit();
		error('Copied to the draft. Try it before saving.');
	};
	el('reset').onclick = () => { bank.profiles[selected] = clone(defaults.profiles[selected]); edit(); };
	el('a').onclick = () => apply('try','standard');
	el('b').onclick = () => apply('try','enhanced');
	el('save').onclick = () => apply('save');
	el('restore').onclick = () => apply('restore');
	el('undo').onclick = () => apply('undo');
	el('reload').onclick = () => apply('read');
	el('report').onclick = () => {
		if (!history.length) return error('Wait for a live sample first.');
		download('ice-comparison',{units:'Calculated RGBW drive codes 0–65535, sampled before receiver dimming and dithering',
			active:current,reference:defaults.profiles.base.enhanced,status:el('status').textContent,
			led:Number(el('led').value),readings:engines.map(e=>el(e).textContent),history});
	};
	el('export').onclick = () => {
		try { check(bank); download('ice-profiles',bank); } catch (_) { error('Check all profile values.'); }
	};
	el('import').onclick = () => el('file').click();
	el('file').onchange = async () => {
		const file = el('file').files[0];
		if (!file) return;
		el('file').value = '';
		try {
			if (file.size > 16384) throw Error();
			const data = JSON.parse(await file.text());
			check(data);
			bank = data;
			edit();
			error('Imported as a draft. Try it before saving.');
		} catch (_) { error('Invalid profile file. Current values retained.'); }
	};
	el('exit').onclick = () => panel.close();
	panel.onclose = () => {
		++epoch;
		clearTimeout(timer);
		busy = false;
		bank = defaults = current = null;
		clearHistory();
	};
	document.addEventListener('visibilitychange', () => {
		clearTimeout(timer);
		if (!document.hidden && panel.open && !busy) apply(bank ? 'compare' : 'read');
	});
	open.onclick = () => {
		instance = Number(window.currentHyperHdrInstance);
		enabled(false);
		el('status').textContent = 'Connecting…';
		panel.showModal();
		clearHistory();
		apply('read');
	};
});
