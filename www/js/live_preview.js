// Keep only timings. Blobs, overlays and device identifiers never enter the log.
class PreviewTiming {
	constructor() {
		this.rows = [];
	}

	receive(meta, now, depth) {
		const last = this.rows[this.rows.length - 1];
		const clock = meta?.clockUs;
		if (clock < last?.clock) {
			this.rows.length = 0;
			this.lastPaint = null;
		}
		const prev = this.rows.length ? last : null;
		const row = {
			now, clock, depth, limit:Number.isFinite(meta?.limit) ? meta.limit : null,
			skips:meta?.skips,
			serverSkipped:prev && Number.isFinite(meta?.skips - prev.skips) ? Math.max(0, meta.skips - prev.skips) : null,
			serverGap:prev && Number.isFinite(clock - prev.clock) ? (clock - prev.clock) / 1000 : null,
			arrivalGap:prev ? now - prev.now : null,
			serverAge:Number.isFinite(meta?.ageUs) ? meta.ageUs / 1000 : null,
			repeat:!!meta?.repeat, result:'pending'
		};
		this.rows.push(row);
		if (this.rows.length > 360) this.rows.shift();
		return row;
	}

	paint(row, now) {
		if (!row) return;
		row.result = 'painted';
		row.hold = now - row.now;
		if (this.lastPaint != null) row.paintGap = now - this.lastPaint;
		this.lastPaint = now;
	}

	summary() {
		const p95 = key => {
			const v = this.rows.map(row => row[key]).filter(Number.isFinite).sort((a,b) => a-b);
			return v.length ? v[Math.ceil(v.length * .95) - 1] : null;
		};
		const missed = this.rows.filter(r => r.result === 'skipped' || r.result === 'error').length;
		return {arrival:p95('arrivalGap'), paint:p95('paintGap'), decode:p95('decode'),
			hold:p95('hold'), server:p95('serverAge'), depth:p95('depth'), missed};
	}

	export() {
		const start = this.rows[0]?.now;
		const {missed, ...p95} = this.summary();
		return {timeUnit:'ms', missed, p95, samples:this.rows.map(({now,clock,skips,...values}) =>
			({at:now-start,...values}))};
	}
}

// Align the WLED snapshot with the closest preview input on the server's
// monotonic clock. Network transit to the controller remains unmeasured.
class PreviewDelivery {
	sample(data, rows) {
		const old = this.previous;
		this.previous = null;
		const w = data?.controller, snap = data?.sampleClockUs;
		if (!Number.isFinite(snap) || !w?.active || !w.delivery)
			return 'Waiting for WLED delivery counters';
		if (!(w.sampleAge >= 0 && w.sampleAge < 2500 && w.age >= 0 && w.age < 500))
			return 'Stale controller sample';
		const time = snap / 1000 - w.sampleAge;
		const prev = old?.controller;
		this.previous = data;
		if (!prev || prev.format !== w.format || w.uptime < prev.uptime || data.instance !== old.instance ||
			data.priority !== old.priority || old.capture?.session !== data.capture?.session)
			return 'Measuring frame delivery…';
		const ms = time - (old.sampleClockUs / 1000 - prev.sampleAge);
		const local = (snap - old.sampleClockUs) / 1000;
		if (ms <= 250 || ms >= 3500 || local <= 250 || local >= 3500) {
			if (Math.abs(ms) < 5) this.previous = old;
			return 'Waiting for a new controller sample';
		}
		const diff = (a, b, k) => {
			const n = a?.[k] - b?.[k];
			return Number.isSafeInteger(n) && n >= 0 ? n : null;
		};
		const d = key => diff(w.delivery, prev.delivery, key);
		const [ready, shown, replaced, cleared] = ['ready', 'shown', 'coalesced', 'cleared'].map(d);
		if ([ready,shown,replaced,cleared].includes(null) ||
			ready + Number(prev.delivery.pending) !== shown + replaced + cleared + Number(w.delivery.pending))
			return 'Delivery counters reset';
		let nearest, offset = Infinity;
		for (const row of rows) {
			if (!Number.isFinite(row.clock) || !Number.isFinite(row.serverAge)) continue;
			const dt = row.clock / 1000 - row.serverAge - time;
			if (Math.abs(dt) < Math.abs(offset)) { offset = dt; nearest = row; }
		}
		if (!nearest || Math.abs(offset) > 150) return 'Waiting for a matching preview frame';
		const rate = (n, duration) => n === null ? null : Math.round(1000 * n / duration);
		const input = rate(diff(data.input,old.input,'received'), local);
		const sent = rate(diff(data.output,old.output,'sent'), local);
		const fresh = rate(shown, ms);
		const rapid = d('rapidReplacements'), guarded = d('pushAfterHold');
		const busy = diff(data.output,old.output,'queueBusy'), paced = diff(data.output,old.output,'paced');
		const queueRuns50 = diff(data.output,old.output,'queueRuns50');
		const priorityWrites = diff(data.output,old.output,'priorityWrites');
		const status = diff(data.output,old.output,'errors') > 0 ? 'Local send errors'
			: diff(w,prev,'drop') > 0 || diff(w,prev,'discard') > 0 ? 'Controller rejected updates'
			: diff(data.input,old.input,'gaps') > 0 ? 'Input gaps'
			: diff(data.output,old.output,'gaps') > 0 ? 'Sender gaps'
			: rapid > replaced / 2 && rapid >= 3 ? 'Updates arriving in bursts'
			: diff(w,prev,'gaps') > 0 ? 'Controller arrival gaps'
			: busy > 2 ? 'Sender queue busy'
			: replaced > shown / 4 ? 'Updates replaced before display' : 'No major gaps detected';
		nearest.delivery = {input, sent, fresh, replaced, rapid, guarded, busy, paced, priorityWrites, queueRuns50,
			sampleAgeMs:Math.round(w.sampleAge), offsetMs:Math.round(offset), durationMs:Math.round(ms)};
		return 'Input ' + (input ?? '–') + ' · TX ' + (sent ?? '–') + ' · Fresh ' + fresh + '/s · ' +
			replaced + ' replaced in ' + (ms/1000).toFixed(1) + ' s · Sample ' + Math.round(w.sampleAge) + ' ms old · ' + status +
			(queueRuns50 > 0 ? ' · TX queue ≥50 ms ×' + queueRuns50 : '') +
			(priorityWrites > 0 ? ' · ' + priorityWrites + ' pacing bypasses' : '');
	}
}

function skipPreview(frame, reason = 'skipped') {
	if (frame?.trace) frame.trace.result = reason;
}

// Absorb short delivery gaps on the viewer only. Up to 24 compressed samples
// cover 150 ms at 144 Hz. Decode serially and keep at most three bitmaps.
const previewDelayMs = 150, lateToleranceMs = 10;
// Adaptive permits one short catch-up draw after a burst. Fixed playback
// modes keep their usual drop threshold. This also bounds decode backlog.
const adaptiveLateMs = 24;
class PreviewBuffer {
	constructor(decode, present, alreadyDrawn) {
		this.delay = previewDelayMs;
		this.alreadyDrawn = alreadyDrawn;
		this.decode = decode;
		this.present = present;
		this.queue = [];
		this.reset();
	}

	// A pending decode owns its own frame, even after a source change.
	reset() {
		cancelAnimationFrame(this.animation);
		this.animation = 0;
		this.offset = Infinity;
		this.peakLag = 0;
		// Start between Live and Paced until the first few deliveries establish jitter.
		if (this.adaptive) this.delay = 80;
		this.last = -Infinity;
		this.bytes = 0;
		while (this.queue.length) this.discard();
	}

	discard() {
		const old = this.queue.shift();
		skipPreview(old);
		this.bytes -= old.blob.size;
		old.bitmap?.close?.();
	}

	// The two clocks have unrelated origins. The lowest observed transit
	// offset gives a local deadline that doesn't drift later after a stall.
	push(frame) {
		const clock = frame.meta.clockUs / 1000;
		if (!Number.isFinite(clock) || frame.blob.size > 4194304) return skipPreview(frame, 'error');
		const now = performance.now();
		if (clock < this.last || clock - this.last > 500 || now - clock - this.offset > 500)
			this.reset();
		this.offset = Math.min(now - clock, this.offset);
		if (this.adaptive) {
			// Estimate excess network time without relying on synchronized clocks.
			// A late burst raises the reserve. Decay by 20 ms per clean second.
			const elapsed = Math.min(50, clock - this.last);
			const lag = Math.min(150, now - clock - this.offset);
			this.peakLag = Math.max(lag, this.peakLag - elapsed * 0.02);
			// Allow one short hitch to avoid holding every frame for the whole
			// worst-case transit delay. Slew gradually to avoid a visible jump.
			const target = Math.max(6, Math.min(120, this.peakLag - 16));
			this.delay += Math.max(-elapsed * 0.08, Math.min(elapsed * 0.3, target - this.delay));
		}
		if (frame.trace) frame.trace.bufferMs = Math.round(this.delay);
		this.last = clock;
		frame.time = clock;
		while (this.queue.length >= 24 || this.bytes + frame.blob.size > 4194304) this.discard();
		this.bytes += frame.blob.size;
		this.queue.push(frame);
		this.pump();
	}

	// Skip corrupt frames without losing the next JPEG or its matching LEDs.
	async pump() {
		if (this.decoding) return;
		const next = this.queue.findIndex(f => !f.ready);
		if (next < 0 || next >= 3) return;
		// Preserve decoded frames for paint. When decoding lags behind input,
		// skip directly to the last overdue JPEG instead of decoding a backlog.
		const overdue = performance.now() - this.offset - this.delay - (this.adaptive ? adaptiveLateMs : lateToleranceMs);
		while (this.queue[next + 1]?.time < overdue) {
			const old = this.queue.splice(next, 1)[0];
			skipPreview(old);
			this.bytes -= old.blob.size;
		}
		const frame = this.queue[next];
		this.decoding = true;
		try {
			// A still picture can carry new LEDs without a new JPEG. The full
			// viewer retains the image on its own canvas. A compositing viewer
			// needs the bitmap every time it paints an overlay.
			const start = frame.trace && performance.now();
			const bitmap = this.alreadyDrawn?.(frame.blob) ? null : await this.decode(frame.blob);
			if (frame.trace && bitmap) frame.trace.decode = performance.now() - start;
			if (this.queue.includes(frame)) {
				frame.ready = true;
				frame.bitmap = bitmap;
				if (!this.animation) this.animation = requestAnimationFrame(() => this.tick());
			} else bitmap?.close?.();
		} catch (_) {
			const index = this.queue.indexOf(frame);
			if (index !== -1) {
				skipPreview(frame, 'error');
				this.queue.splice(index, 1);
				this.bytes -= frame.blob.size;
			}
		} finally {
			this.decoding = false;
			this.pump();
		}
	}

	// Allow small variations around vsync. Drop overdue samples together
	// with their overlays if the tab or the display cannot keep up.
	tick() {
		this.animation = 0;
		const target = performance.now() - this.offset - this.delay;
		while (this.queue[1]?.ready && this.queue[1].time < target - (this.adaptive ? adaptiveLateMs : lateToleranceMs)) this.discard();
		if (this.queue[0]?.ready && this.queue[0].time <= target + 6) {
			const frame = this.queue.shift();
			this.bytes -= frame.blob.size;
			this.present(frame);
			this.pump();
		}
		if (!this.animation && this.queue[0]?.ready) this.animation = requestAnimationFrame(() => this.tick());
	}
}

$(document).ready(function() {

	var dialog;
	var modalOpened = false;
	var ledsim_width = 550;
	var ledsim_height = 489;

	var canvas_height;
	var canvas_width;
	var imageCanvasNodeCtx;
	var ledsCanvasNodeCtx;

	var leds;
	var lC = false;
	var twoDPaths = [];
	let viewportWidth, viewportHeight, imageWidth, imageHeight;
	let pathKey, ledCenters = [];
	var lastFeedFrame = Date.now();
	var feedTimer;
	const stage = document.getElementById('leds_stage');

	const area = document.getElementById('leds_mapping');
	area.addEventListener('change', () => {
		if (modalOpened && window.ledStreamActive && stage.value === 'sampling' &&
			['advanced', 'edge_focus', 'unicolor_mean'].includes(area.value))
			requestMappingType(area.value);
	});

	let probe, videoReady = false;
	const brighter = document.getElementById('leds_brighter');

	// AI: below section was generated by an AI
	// Fetch only the selected instance's last complete tree submission. The
	// preview never logs in to the tree or starts a second controller session.
	const treeButton = document.getElementById('tree_toggle');
	const treeCanvas = document.getElementById('tree_canvas');
	let treeWanted = new URLSearchParams(location.search).get('tree') !== '0';
	let treeTimer, treeBusy = false, treeTan = 920000, treeEpoch = 0, treeExpires = 0;
	function paintTree(frame) {
		const ctx = treeCanvas.getContext('2d');
		const w = treeCanvas.width, h = treeCanvas.height;
		const n = frame?.leds, stride = frame?.stride;
		const colors = atob(frame?.pixels || ''), xy = atob(frame?.xy || '');
		const simulated = frame?.state === 'Preview only';
		const valid = (frame?.state === 'Streaming' || simulated) && n > 0 && n <= 4096 &&
			(stride === 3 || stride === 4) && colors.length === n * stride &&
			(xy.length === n * 2 || !xy.length);
		ctx.fillStyle = '#0b111b';
		ctx.fillRect(0, 0, w, h);
		ctx.textAlign = 'center';
		ctx.fillStyle = '#93ebe0';
		ctx.font = '600 20px system-ui';
		ctx.fillText('Twinkly', w/2, 29, w-12);
		ctx.font = '16px system-ui';
		ctx.fillStyle = '#d7e3f4';
		const caption = n + ' · ' + frame?.style + (frame?.mirrored ? ' · Mirrored' : '');
		ctx.fillText(valid ? caption : frame?.state || 'Waiting for output', w/2, 54, w-12);
		if (!valid) return;
		const gain = Math.min(6, 100 / Math.max(1, frame.brightness || 100));
		const height = Math.max(1,h-115), radius = Math.max(1.8, Math.min(w, height) * .016);
		const cols = Math.ceil(Math.sqrt(n * w / height));
		for (let i=0; i<n; ++i) {
			const x = xy ? xy.charCodeAt(i*2)/255 : (i%cols+.5)/cols;
			const y = xy ? xy.charCodeAt(i*2+1)/255 : (Math.floor(i/cols)+.5)/Math.ceil(n/cols);
			const base = i*stride, white = stride === 4 ? colors.charCodeAt(base) : 0;
			const rgb = [0,1,2].map(k => Math.min(255, Math.round(gain*(white+colors.charCodeAt(base+stride-3+k)))));
			ctx.fillStyle = 'rgb(' + rgb.join(',') + ')';
			ctx.beginPath();
			ctx.arc(10+x*(w-20), 72+y*height, radius, 0, 2*Math.PI);
			ctx.fill();
		}
		ctx.fillStyle = '#aec2da';
		ctx.fillText((simulated ? 'Calculated' : 'Sent') + ' · ' + gain.toFixed(1) + '× view', w/2, h-12, w-12);
	}

	async function refreshTree() {
		if (document.hidden || !modalOpened || treeCanvas.hidden) return;
		if (treeExpires && performance.now() >= treeExpires) { paintTree(); treeExpires = 0; }
		if (treeBusy || window.websocket?.readyState !== 1) return;
		treeBusy = true;
		const instance = Number(window.currentHyperHdrInstance), epoch = treeEpoch;
		try {
			const start = performance.now();
			const response = await sendAsyncToHyperhdr('current-state','twinkly',{instance},++treeTan);
			if (epoch !== treeEpoch || instance !== Number(window.currentHyperHdrInstance) || document.hidden) return;
			const data = response?.info;
			treeExpires = start + 750 - (data?.ageMs || 0);
			paintTree(performance.now() < treeExpires ? data : null);
		} catch { paintTree(); }
		finally { treeBusy = false; }
	}

	function toggleTree() {
		++treeEpoch;
		clearInterval(treeTimer);
		const visible = modalOpened && !treeButton.hidden && treeWanted;
		treeButton.setAttribute('aria-pressed', String(visible));
		treeButton.classList.toggle('btn-success', visible);
		treeButton.classList.toggle('btn-secondary', !visible);
		treeCanvas.hidden = !visible;
		if (modalOpened) updateLedLayout();
		if (visible) {
			paintTree();
			refreshTree();
			treeTimer = setInterval(refreshTree, 100);
		}
	}
	treeButton.addEventListener('click', () => { treeWanted = !treeWanted; toggleTree(); });
	// AI: end

	// Apply the curve at composition time. The probe and screenshot read the
	// original canvas, and the ICE and white overlays keep their drive values.
	function updatePreviewLight() {
		const enabled = brighter.getAttribute('aria-pressed') === 'true';
		const filter = enabled ? 'url(#leds_midtone_lift)' : 'none';
		brighter.classList.toggle('btn-success', enabled);
		brighter.classList.toggle('btn-secondary', !enabled);
		if (imageCanvasNodeCtx) imageCanvasNodeCtx.canvas.style.filter = filter;
		if (ledsCanvasNodeCtx) ledsCanvasNodeCtx.canvas.style.filter = stage.value === 'input' ? filter : 'none';
	}

	brighter.addEventListener('click', () => {
		const enabled = brighter.getAttribute('aria-pressed') !== 'true';
		brighter.setAttribute('aria-pressed', String(enabled));
		setStorage('ledsim_brighter', String(enabled));
		updatePreviewLight();
	});

	function outputStage() {
		return stage.value === 'output' || stage.value === 'white';
	}

	function configureStage(device = window.serverConfig?.device) {
		treeButton.hidden = !(device?.type === 'wled' && device.twinklyEnabled ||
			device?.type === 'file' && device.output === '/dev/null' && device.twinklyPreviewOnly);
		toggleTree();
		const rgbw = device?.type === 'wled' && device.useDdp && device.ddp16bit && device.enable_ice_rgbw;
		const iceButton = document.getElementById('ice_open');
		if (iceButton) iceButton.hidden = !rgbw;
		stage.hidden = false;
		stage.classList.add('d-inline-block');
		for (const option of stage.options) {
			if (option.value === 'output' || option.value === 'white')
				option.hidden = option.disabled = !rgbw;
		}
		if (!rgbw && outputStage()) {
			stage.value = 'input';
			updatePreviewLight();
			if (modalOpened && window.ledStreamActive) startColors();
		}
	}

	function startColors() {
		ledsCanvasNodeCtx.clear();
		probe = null;
		area.hidden = true;
		ledsCanvasNodeCtx.canvas.style.cursor = stage.value === 'sampling' ? 'crosshair' : '';
		requestLedColorsStart(outputStage(), stage.value === 'sampling');
	}

	stage.addEventListener('change', function() {
		area.hidden = true;
		updatePreviewLight();
		if (modalOpened && window.ledStreamActive) startColors();
	});
	var toggleLedsNum = false;

	CanvasRenderingContext2D.prototype.clear = function(){
		this.clearRect(0, 0, this.canvas.width, this.canvas.height)
	};

	// Keep the full capture (including bars) at its native aspect ratio.
	// Both canvases share the same origin, so pointer coordinates, the JPEG
	// and the full-frame sample inspector use a single coordinate system.
	function fitFrame(width, height) {
		imageWidth = width;
		imageHeight = height;
		const scale = Math.min(viewportWidth / width, viewportHeight / height);
		canvas_width = Math.max(1, Math.round(width * scale));
		canvas_height = Math.max(1, Math.round(height * scale));
		for (const ctx of [imageCanvasNodeCtx, ledsCanvasNodeCtx]) {
			ctx.canvas.width = canvas_width;
			ctx.canvas.height = canvas_height;
			ctx.canvas.style.left = Math.floor((viewportWidth - canvas_width) / 2) + 'px';
			ctx.canvas.style.top = Math.floor((viewportHeight - canvas_height) / 2) + 'px';
		}
		ledsCanvasNodeCtx.strokeStyle = 'rgb(80,80,80)';
		pathKey = null;
	}

	function create2dPaths(crop) {
		let left = 0, top = 0, width = canvas_width, height = canvas_height;
		if (videoReady && window.imageStreamActive && crop?.width > 0 && crop?.height > 0 &&
			Array.isArray(crop.applied) && crop.applied.length === 4 &&
			crop.applied.every(v => Number.isFinite(v) && v >= 0)) {
			const [t, b, l, r] = crop.applied;
			if (t + b < crop.height && l + r < crop.width) {
				left = canvas_width * l / crop.width;
				top = canvas_height * t / crop.height;
				width = canvas_width * (crop.width - l - r) / crop.width;
				height = canvas_height * (crop.height - t - b) / crop.height;
			}
		}
		const key = [left, top, width, height].join(',');
		if (key === pathKey) return;
		pathKey = key;
		ledCenters = [];
		twoDPaths = leds.map(led => {
			const x = left + led.hmin * width, y = top + led.vmin * height;
			const w = (led.hmax - led.hmin) * width, h = (led.vmax - led.vmin) * height;
			ledCenters.push([x + w / 2, y + h / 2]);
			return build2DPath(x, y, w, h, Math.min(5, w / 2, h / 2));
		});
	}

	function build2DPath(x, y, width, height, radius) {

		if (typeof radius == 'number')
		{
			radius = {tl: radius, tr: radius, br: radius, bl: radius};
		}
		else
		{
			var defaultRadius = {tl: 0, tr: 0, br: 0, bl: 0};
			for (var side in defaultRadius)
			{
				radius[side] = radius[side] || defaultRadius[side];
			}
		}

		var path = new Path2D();

		path.moveTo(x + radius.tl, y);
		path.lineTo(x + width - radius.tr, y);
		path.quadraticCurveTo(x + width, y, x + width, y + radius.tr);
		path.lineTo(x + width, y + height - radius.br);
		path.quadraticCurveTo(x + width, y + height, x + width - radius.br, y + height);
		path.lineTo(x + radius.bl, y + height);
		path.quadraticCurveTo(x, y + height, x, y + height - radius.bl);
		path.lineTo(x, y + radius.tl);
		path.quadraticCurveTo(x, y, x + radius.tl, y);

		return path;
	};

	function takeCareButton() {
		const compact = $('#live_preview_dialog').outerWidth() < (stage.hidden ? 824 : 1060);
		$('#leds_brighter span').toggleClass('visually-hidden', compact);
		const labels = ['toggleleds', 'togglelednumber', 'togglelivevideo', 'screenshot'];
		labels.forEach((key, i) => {
			const text = $.i18n('main_ledsim_btn_' + key);
			const label = $('#vid_btn_' + (i + 1));
			label.text(text).toggleClass('visually-hidden', compact);
			label.parent().attr({'title': text, 'aria-label': text});
		});
	}

	function getReady()
	{
		leds = window.serverConfig.leds;
		configureStage();

		brighter.setAttribute('aria-pressed', String(getStorage('ledsim_brighter') !== 'false'));
		updatePreviewLight();
		if(getStorage('ledsim_width') != null)
		{
			ledsim_width = getStorage('ledsim_width');
			ledsim_height = getStorage('ledsim_height');
		}

		dialog = $("#live_preview_dialog").dialog({
			uiLibrary: 'bootstrap5',
			resizable: true,
			modal: false,
			minWidth: Math.min(330, window.innerWidth - 20),
			width: ledsim_width,
			minHeight: 320,
			height: ledsim_height,
			closeOnEscape: true,
			autoOpen: false,
			title: '<svg data-src="svg/live_preview.svg" fill="currentColor" class="svg4hyperhdr"></svg>' + $.i18n('main_ledsim_title'),
			resize: function (e) {
				updateLedLayout();
			},
			opened: function (e) {
				if(!lC)
				{
					updateLedLayout();
					lC = true;
				}
				modalOpened = true;
				const footer = document.getElementById('leds_rates').parentElement;
				footerResize?.observe(footer);
				configureStage();
				takeCareButton();

				if($('#leds_toggle').hasClass('btn-success'))
					startColors();

				if($('#leds_toggle_live_video').hasClass('btn-success')) {
					lastFeedFrame = Date.now();
					requestLedImageStart();
					feedWatcher();
				}
			},
			closed: function (e) {
				modalOpened = false;
				toggleTree();
				footerResize?.disconnect();
				stopFeed();
				hiddenStreams = null;
				requestLedImageStop();
				requestLedColorsStop();
			},
			resizeStop: function (e) {
				setStorage("ledsim_width", $("#live_preview_dialog").outerWidth());
				setStorage("ledsim_height", $("#live_preview_dialog").outerHeight());
				
				takeCareButton();
				updateLedLayout();
			}
		});

		var ua = window.navigator.userAgent;
		var iOS = !!ua.match(/iPad/i) || !!ua.match(/iPhone/i);
		var webkitDefined = !!ua.match(/WebKit/i);
		var iOSSafari = iOS && webkitDefined && !ua.match(/CriOS/i);

		if (navigator.maxTouchPoints > 0 || iOSSafari)
		{
			var btnn = $("#live_preview_dialog").find("button.btn-close");
			if (btnn.length == 1 && !$(btnn[0]).parent().is($("#live_preview_dialog")))
			{
				$(btnn[0]).css('position','absolute');
				$(btnn[0]).css('right','10px');
				$(btnn[0]).css('top','20px');
				$("#live_preview_dialog").append( $(btnn[0]) );
			}
		}
		
		$(window.hyperhdr).on("cmd-config-getconfig",function(event){
			leds = event.response.info.leds;
			configureStage(event.response.info.device);
			updateLedLayout();
		});

		$(window.hyperhdr).on("cmd-instance-switchTo", function (event) {
			setTimeout(function(){
				if($('#live_preview_dialog').is(':visible'))
				{
					if ( $('#leds_toggle_live_video').hasClass("btn-success"))
					{
						requestLedImageStart();					
					}
					if ( $('#leds_toggle').hasClass("btn-success"))
					{
						startColors();
					}
				}
			}, 500);
		});
	};

	function resetImage(){
		if (videoReady) fitFrame(viewportWidth, viewportHeight);
		videoReady = false;
		imageCanvasNodeCtx.fillStyle = "rgb(0,0,0)"
		imageCanvasNodeCtx.fillRect(0, 0, canvas_width, canvas_height);

		var image = new Image();
		var sourceImg = document.getElementById("left_top_hyperhdr_logo");
		if (sourceImg.naturalWidth > 0 && sourceImg.naturalHeight > 0)
		{
			var x = Math.max(canvas_width/2 - 130, 0);
			var y = Math.max(canvas_height/2 - 38, 0);
			imageCanvasNodeCtx.drawImage(sourceImg, x, y, 262, 83);

			imageCanvasNodeCtx.font = "16px monospace";
			imageCanvasNodeCtx.textAlign = "center";
			imageCanvasNodeCtx.fillStyle = "white";

			if (!window.imageStreamActive)
			{
				imageCanvasNodeCtx.fillText($.i18n('preview_live_video_is_paused'), x + 131, y + 100);
			}
			else
			{
				imageCanvasNodeCtx.fillText($.i18n('preview_no_signal'), x + 131, y + 100);
			}
		}
	};	
	
	// The TV QR link opts in to preview only after normal web authentication.
	$(window.hyperhdr).one("ready",function(){
		getReady();
		if (window.location?.search && new URLSearchParams(window.location.search).get('preview') === '1') {
			$('#leds_toggle_live_video').removeClass('btn-danger').addClass('btn-success');
			if (document.hidden) {
				const openVisible = () => {
					if (document.hidden) return;
					document.removeEventListener('visibilitychange', openVisible);
					$('#btn_open_ledsim').trigger('click');
				};
				document.addEventListener('visibilitychange', openVisible);
			} else $('#btn_open_ledsim').trigger('click');
		}
	});

	// Boxes enclose the retained samples, including sparse and cone-trimmed regions.
	function drawSampling(map, colors) {
		const ctx = ledsCanvasNodeCtx;
		ctx.clear();
		ctx.save();
		ctx.font = '12px monospace';
		ctx.textAlign = 'left';
		const label = (line, y, ink = '#fff') => {
			const width = Math.min(canvas_width - 12, ctx.measureText(line).width + 16);
			ctx.fillStyle = 'rgba(8,15,24,.88)';
			ctx.fillRect(6, y, width, 21);
			ctx.fillStyle = ink;
			ctx.fillText(line, 14, y + 15, width - 16);
		};
		if (!map.width || !map.height || map.applied?.length !== 4 ||
			map.boxes?.length !== (map.unicolor ? 1 : leds.length)) {
			label('Waiting for video samples', 6);
			ctx.restore();
			return;
		}
		const sx = canvas_width / map.width, sy = canvas_height / map.height;
		const [top, bottom, left, right] = map.applied;
		if (area.hidden) area.hidden = false;
		const current = map.unicolor ? 'unicolor_mean' : map.edgeFocus ? 'edge_focus' : 'advanced';
		if (area.value !== current && document.activeElement !== area) area.value = current;
		const x = probe?.x * map.width, y = probe?.y * map.height;
		let selected = -1, best = Infinity;
		ctx.strokeStyle = 'rgba(255,255,255,.5)';
		map.boxes.forEach((box, i) => {
			if (!box) return;
			const [bx, by, w, h] = box;
			ctx.strokeRect(bx * sx, by * sy, w * sx, h * sy);
			if (x >= bx && x < bx + w && y >= by && y < by + h) {
				let distance = (x - bx - w / 2) ** 2 + (y - by - h / 2) ** 2;
				if (box[6]?.length === 16) {
					const cell = Math.floor((y - by) * 4 / h) * 4 + Math.floor((x - bx) * 4 / w);
					const weight = parseInt(box[6][cell], 16);
					if (!weight) return;
					distance = distance / (w*w + h*h) - weight;
				}
				if (distance < best) { best = distance; selected = i; }
			}
			if (toggleLedsNum && !map.unicolor) {
				ctx.fillStyle = 'white';
				ctx.fillText(i, bx * sx, by * sy + 12);
			}
		});
		ctx.lineWidth = 2;
		ctx.strokeStyle = '#2ce9d2';
		ctx.strokeRect(left * sx, top * sy, (map.width - left - right) * sx, (map.height - top - bottom) * sy);
		const region = map.boxes[selected];
		const group = region?.[5];
		if (region) {
			ctx.strokeStyle = '#ffd452';
			ctx.fillStyle = 'rgba(255,212,82,.18)';
			map.boxes.forEach((box, i) => {
				if (!box || (i !== selected && !(group > 0 && box[5] === group))) return;
				const [bx, by, w, h] = box;
				if (box[6]?.length === 16) {
					for (let k = 0; k < 16; ++k) {
						const strength = parseInt(box[6][k], 16);
						if (!strength) continue;
						ctx.fillStyle = 'rgba(255,212,82,' + strength / 20 + ')';
						ctx.fillRect((bx + (k % 4)*w/4)*sx, (by + Math.floor(k/4)*h/4)*sy, w*sx/4, h*sy/4);
					}
				} else ctx.fillRect(bx * sx, by * sy, w * sx, h * sy);
				ctx.strokeRect(bx * sx, by * sy, w * sx, h * sy);
			});
		}
		// The outline follows the crop driving the LEDs. Keep the raw
		// reading in text so rejected detections never move the overlay.
		const details = !map.unicolor && typeof map.enabled === 'boolean';
		let base = probe?.y < .5 ? Math.max(6, canvas_height - (details ? 94 : 72)) : 6;
		const prefix = map.edgeFocus ? 'Edge focus · ' : '';
		const edges = ([t,b,l,r]) => 'T ' + t + '  B ' + b + '  L ' + l + '  R ' + r;
		if (details) {
			const scan = !map.enabled ? 'Disabled' : map.detected?.length === 4 ? edges(map.detected) : 'Uncertain';
			const pending = map.pending > 0 ? ' · ' + map.pending + ' pending' : '';
			label(prefix + 'Applied (px)  ' + edges(map.applied), base, '#2ce9d2');
			base += 22;
			label('Detected  ' + scan + pending, base);
		} else label(map.unicolor ? 'Whole frame' : prefix + 'Crop (px)  ' + edges(map.applied), base);
		if (probe && videoReady) {
			// Read the displayed JPEG, never the overlay. Mapped LED values arrive independently.
			const rgb = imageCanvasNodeCtx.getImageData(Math.floor(x * sx), Math.floor(y * sy), 1, 1).data;
			label('Preview RGB  ' + Array.from(rgb.slice(0, 3)).join(' '), base + 22);
		} else if (!probe) label('Point or tap to inspect', base + 22);
		if (region && colors?.length >= (selected + 1) * 3) {
			const target = map.unicolor ? 'All LEDs' : 'LED ' + selected + (group > 0 ? ' · Group ' + group : '');
			label(target + '  RGB ' + colors.slice(3 * selected, 3 * selected + 3).join(' ') + '  · ' + region[4] + ' samples', base + 44);
		}
		ctx.restore();
	}

	function printLedsToCanvas(colors, crop)
	{
		if(!window.ledStreamActive)
			return;

		create2dPaths(crop);
		var useColor = false;
		var cPos = 0;
		ledsCanvasNodeCtx.clear();

		if(typeof colors != "undefined")
			useColor = true;

		if(colors && colors.length/3 < leds.length)
			return;

		for(var idx=0; idx<leds.length; idx++)
		{
			var led = leds[idx];
			const opacity = stage.value === 'input' ? 0.75 : 1;
			ledsCanvasNodeCtx.fillStyle = (useColor) ? "rgba("+colors[cPos]+","+colors[cPos+1]+","+colors[cPos+2]+","+opacity+")"  : "hsla("+(idx*360/leds.length)+",100%,50%,0.75)";
			ledsCanvasNodeCtx.fill(twoDPaths[idx]);
			ledsCanvasNodeCtx.stroke(twoDPaths[idx]);

			if(toggleLedsNum)
			{
				ledsCanvasNodeCtx.fillStyle = "white";
				ledsCanvasNodeCtx.textAlign = "center";
				ledsCanvasNodeCtx.fillText(((led.name) ? led.name : idx), ledCenters[idx][0], ledCenters[idx][1] + 3);
			}

			cPos += 3;
		}
	};

	function leftPad(num, size) {
		num = num.toString();
		while (num.length < size) num = "0" + num;
		return num;
	};

	$('#leds_screenshot').off().on("click", function() {
		var link = document.createElement('a');
		var d = new Date();
		link.download = 'shot' + leftPad(d.getHours(),2) + leftPad(d.getMinutes(),2) + leftPad(d.getSeconds(),2) + '.png';
		link.href = document.getElementById("image_preview_canv").toDataURL()
		link.click();
		link.remove();
	});

	$('#leds_toggle').off().on("click", function() {		
		ledsCanvasNodeCtx.clear();
		setClassByBool('#leds_toggle', window.ledStreamActive, "btn-danger", "btn-success");
		if ( window.ledStreamActive )
		{
			area.hidden = true;
			requestLedColorsStop();
		}
		else
		{
			startColors();
		}
	});

	$('#leds_toggle_num').off().on("click", function() {
		toggleLedsNum = !toggleLedsNum;
		toggleClass('#leds_toggle_num', "btn-danger", "btn-success");
	});
	
	$('#leds_toggle_live_video').off().on("click", function() {
		setClassByBool('#leds_toggle_live_video', window.imageStreamActive, "btn-danger", "btn-success");
		if ( window.imageStreamActive )
		{
			stopFeed();
			requestLedImageStop();
			if (window.ledStreamActive) startColors();
			resetImage();
		}
		else
		{
			lastFeedFrame = Date.now();			
			requestLedImageStart();
			resetImage();
			feedWatcher();			
		}
	});

	// A browser resize can leave a fixed-position dialog outside the new
	// viewport. Fit it without saving over the user's desktop dimensions.
	function fitPreviewDialog() {
		const frame = $('#live_preview_dialog');
		const availableWidth = Math.max(1, window.innerWidth - 20);
		const availableHeight = Math.max(1, window.innerHeight - 20);
		const compact = window.innerWidth < 740;
		const width = Math.min(availableWidth, compact ? 540 : frame.outerWidth());
		const height = compact ? Math.round(width*9/16) + 268 + (timingPanel?.hidden === false ? (linkWled?.checked ? 202 : 150) : 0)
			: frame.outerHeight();
		const fitted = Math.min(availableHeight, Math.max(320, height));
		const clamp = (key, room) => Math.min(Math.max(parseFloat(frame.css(key)) || 10, 10), room + 10);
		frame.css({
			position:'fixed', width, height:fitted,
			minWidth:Math.min(330, availableWidth), minHeight:Math.min(320, availableHeight),
			top:compact ? 10 : clamp('top', availableHeight - fitted),
			left:compact ? Math.floor((window.innerWidth - width)/2) : clamp('left', availableWidth - width)
		});
		// A short landscape viewport may not fit the entire controls area.
		frame.find('[data-role=footer]').css({maxHeight:Math.max(72, fitted - 112), overflowY:'auto'});
		takeCareButton();
	}

	let resizeAnimation = 0;
	window.addEventListener('resize', () => {
		if (!modalOpened || resizeAnimation) return;
		resizeAnimation = requestAnimationFrame(() => {
			resizeAnimation = 0;
			if (!modalOpened) return;
			fitPreviewDialog();
			updateLedLayout();
		});
	});

	$("#btn_open_ledsim").off().on("click", function(event) {
		
		if (dialog == null ||typeof dialog === 'undefined')
			getReady();
		
		fitPreviewDialog();
		dialog.open();
		
		updateLedLayout();
	});

	function updateLedLayout()
	{
		const frame = $('#live_preview_dialog');
		viewportHeight = Math.max(1, Math.floor(frame.outerHeight() - frame.find('[data-role=footer]').outerHeight() -
			frame.find('[data-role=header]').outerHeight() - 20));
		viewportWidth = Math.max(1, Math.floor(frame.outerWidth() - 20));
		if (!treeCanvas.hidden) {
			const width = Math.floor(viewportWidth * .31);
			viewportWidth -= width;
			treeCanvas.style.width = width + 'px';
			treeCanvas.style.height = viewportHeight + 'px';
			treeCanvas.width = Math.max(1, width * 2);
			treeCanvas.height = viewportHeight * 2;
		}
		const container = $('#leds_canvas').css({width: viewportWidth, height: viewportHeight, background: 'black'});
		if (!imageCanvasNodeCtx?.canvas.isConnected) {
			container.html('<canvas id="image_preview_canv" style="position:absolute;z-index:99998"></canvas>' +
				'<canvas id="leds_preview_canv" style="position:absolute;z-index:99999"></canvas>');
			imageCanvasNodeCtx = document.getElementById("image_preview_canv").getContext("2d");
			ledsCanvasNodeCtx = document.getElementById("leds_preview_canv").getContext("2d");
			videoReady = false;
		}
		// The controls can wrap while the video is stationary. Preserve the
		// last image through a resize, even if the next sample reuses it.
		if (videoReady && window.imageStreamActive) {
			const copy = document.createElement('canvas');
			copy.width = canvas_width;
			copy.height = canvas_height;
			copy.getContext('2d').drawImage(imageCanvasNodeCtx.canvas, 0, 0);
			fitFrame(imageWidth, imageHeight);
			imageCanvasNodeCtx.drawImage(copy, 0, 0, canvas_width, canvas_height);
		} else {
			videoReady = false;
			fitFrame(viewportWidth, viewportHeight);
		}
		updatePreviewLight();
		const overlay = ledsCanvasNodeCtx.canvas;
		overlay.style.cursor = stage.value === 'sampling' ? 'crosshair' : '';
		overlay.onpointerdown = overlay.onpointermove = e => {
			if (stage.value === 'sampling' && window.ledStreamActive)
				probe = {x: e.offsetX / overlay.clientWidth, y: e.offsetY / overlay.clientHeight};
		};
		overlay.onpointerleave = e => { if (e.pointerType === 'mouse') probe = null; };
		if (stage.value === "input") printLedsToCanvas();
		if (!videoReady) resetImage();
	};


	// Keep one decode in flight, one newest input, and one animation callback.
	// A stream generation invalidates old images when changing stages or sources.
	let newest, ready, decoding = false, animation = 0, epoch = 0;
	let header, lastBlob, lastDrawn, stats, hiddenStreams, pendingOverlay, overlayAnimation;
	const meter = document.getElementById('leds_rates');
	const rate = document.getElementById('leds_rate');
	const pacing = document.getElementById('leds_pacing');
	const timingButton = document.getElementById('leds_timing');
	const timingPanel = document.getElementById('leds_timing_panel');
	const timingStats = document.getElementById('leds_timing_stats');
	const timingSave = document.getElementById('leds_timing_export');
	const timingPlot = document.getElementById('leds_timing_plot');
	const linkWled = document.getElementById('leds_link');
	const deliveryText = document.getElementById('leds_delivery');
	let timing, nextGraph = 0, delivery, nextPoll = 0, polling = false, deliveryTan = 83000;

	async function sampleDelivery(now) {
		if (!delivery || polling || now < nextPoll || document.hidden || !modalOpened) return;
		const instance = Number(window.currentHyperHdrInstance), current = delivery;
		if (!Number.isInteger(instance)) return;
		polling = true;
		nextPoll = now + 1000;
		try {
			const reply = await sendAsyncToHyperhdr('current-state', 'ambilight', {instance, poll:'strips'}, ++deliveryTan);
			if (current !== delivery || document.hidden || !modalOpened || instance !== Number(window.currentHyperHdrInstance)) return;
			const data = reply?.success && reply.info?.instance === instance ? reply.info : null;
			deliveryText.textContent = current.sample(data, timing.rows);
		} catch {
			if (current === delivery) {
				current.previous = null;
				deliveryText.textContent = 'Controller diagnostics unavailable';
			}
		} finally { polling = false; }
	}

	function resetDelivery() {
		if (!deliveryText) return;
		delivery = timing && linkWled?.checked ? new PreviewDelivery() : null;
		nextPoll = 0;
		deliveryText.hidden = !delivery;
		deliveryText.textContent = delivery ? 'Waiting for WLED…' : '';
	}
	linkWled?.addEventListener('change', () => {
		resetDelivery();
		fitPreviewDialog();
		updateLedLayout();
	});
	function resetTiming() {
		if (!timingPanel) return;
		timing = timingPanel.hidden ? null : new PreviewTiming();
		resetDelivery();
		nextGraph = 0;
		timingSave.disabled = true;
		timingStats.textContent = 'Waiting for preview samples';
		timingPlot.getContext('2d').clearRect(0,0,timingPlot.width,timingPlot.height);
	}
	timingButton?.addEventListener('click', () => {
		timingPanel.hidden = !timingPanel.hidden;
		timingButton.setAttribute('aria-expanded', String(!timingPanel.hidden));
		resetTiming();
		fitPreviewDialog();
		updateLedLayout();
	});
	timingSave?.addEventListener('click', () => {
		if (!timing?.rows.length) return;
		const data = new Blob([JSON.stringify(timing.export(), null, 2)], {type:'application/json'});
		const link = document.createElement('a');
		link.href = URL.createObjectURL(data);
		link.download = 'preview-timing.json';
		link.click();
		setTimeout(() => URL.revokeObjectURL(link.href), 1000);
	});

	// Redraw at most twice per second. Each column represents one received
	// sample. A missing paint is a gap in the trace, never a zero-duration draw.
	function drawTiming(now) {
		if (!timing || now < nextGraph) return;
		nextGraph = now + 500;
		const rows = timing.rows;
		const s = timing.summary();
		const ms = n => n == null ? '–' : n.toFixed(1);
		timingStats.textContent = 'p95 ms · Arrival ' + ms(s.arrival) + ' · Paint ' + ms(s.paint) +
			' · Decode ' + ms(s.decode) + ' · Browser ' + ms(s.hold) + ' · Queue ' + s.depth +
			' · Skipped ' + s.missed + '/' + rows.length;
		timingStats.title = 'Last 360 samples at most. Browser time includes buffering from receipt to canvas. ' +
			'Queue depth excludes the arriving sample. Skipped counts viewer replacements and errors.';
		timingSave.disabled = !rows.length;
		const w = Math.max(timingPlot.clientWidth, 210), h = 60;
		const scale = Math.min(window.devicePixelRatio || 1, 2);
		timingPlot.width = w*scale;
		timingPlot.height = h*scale;
		const ctx = timingPlot.getContext('2d');
		ctx.scale(scale,scale);
		ctx.font = '11px sans-serif';
		const top = Math.max(50, ...rows.map(r => Math.max(r.arrivalGap || 0, r.paintGap || 0, r.decode || 0)));
		const y = v => h - 4 - 37*v/top;
		ctx.fillStyle = '#c9d3dc';
		ctx.fillText(Math.ceil(top) + ' ms', 6, 13);
		ctx.fillStyle = '#354356';
		ctx.fillRect(5, y(top/2), w-10, 1);
		for (const [key,label,color,x] of [['arrivalGap','Arrival','#65deed',58],
			['paintGap','Paint','#ffbe69',112], ['decode','Decode','#b6a8ff',158]]) {
			ctx.strokeStyle = ctx.fillStyle = color;
			ctx.fillText(label,x,13);
			ctx.beginPath();
			let line = false;
			rows.forEach((r,i) => {
				if (!Number.isFinite(r[key])) { line = false; return; }
				const x = 5 + (w-10) * i / Math.max(rows.length-1,1);
				if (line) ctx.lineTo(x,y(r[key]));
				else ctx.moveTo(x,y(r[key]));
				line = true;
			});
			ctx.stroke();
		}
	}

	const buffered = new PreviewBuffer(decodeImage, presentFrame, blob => videoReady && blob === lastDrawn);
	if (pacing) {
		const saved = getStorage('ledsim_pacing');
		if (['adaptive','smooth','paced'].includes(saved)) pacing.value = saved;
		pacing.addEventListener('change', () => {
			setStorage('ledsim_pacing', pacing.value);
			if (window.imageStreamActive) requestLedImageStart();
		});
	}

	// Legacy streams have no timestamps and always display the latest sample.
	function receiveFrame(frame) {
		const adaptive = pacing?.value === 'adaptive';
		const paced = (adaptive || pacing?.value === 'smooth' || pacing?.value === 'paced') && Number.isFinite(frame.meta?.clockUs);
		if (timing) {
			const depth = paced ? buffered.queue.length : Number(!!ready) + Number(decoding) + Number(!!newest);
			frame.trace = timing.receive(frame.meta, performance.now(), depth);
		}
		if (paced) {
			if (buffered.adaptive !== adaptive) {
				buffered.adaptive = adaptive;
				buffered.reset();
			}
			if (!adaptive) buffered.delay = pacing.value === 'paced' ? 120 : previewDelayMs;
			buffered.push(frame);
			return;
		}
		skipPreview(newest);
		newest = frame;
		decodeNewest();
	}
	// The footer wraps when the dialog is narrow or the translated controls
	// change size. Refit against the settled height, also on the initial open.
	const footerResize = window.ResizeObserver && new ResizeObserver(() => {
		if (modalOpened) updateLedLayout();
	});
	const savedRate = getStorage('ledsim_fps');
	if (['0','30','60','120','144'].includes(savedRate)) rate.value = savedRate;

	function resetFrames() {
		++epoch;
		resetTiming();
		buffered.reset();
		cancelAnimationFrame(animation);
		if (overlayAnimation) cancelAnimationFrame(overlayAnimation);
		overlayAnimation = pendingOverlay = null;
		animation = 0;
		ready?.bitmap?.close?.();
		newest = ready = header = lastBlob = lastDrawn = stats = null;
		meter.textContent = '';
	}

	function stopFeed() {
		clearInterval(feedTimer);
		resetFrames();
	}

	// An idle server can be healthy while Android is waiting for screen sharing.
	let idleRequest = false, statusTan = 810000, hasAndroidStatus;
	async function explainIdle() {
		if (idleRequest || hasAndroidStatus === false || document.hidden ||
			!window.imageStreamActive || !modalOpened || window.websocket?.readyState !== 1) return;
		const current = window.previewGeneration;
		idleRequest = true;
		try {
			const result = await sendAsyncToHyperhdr('current-state', 'ambilight',
				{instance:Number(window.currentHyperHdrInstance),poll:'off'}, ++statusTan);
			if (!result?.success || !result.info) return;
			const status = result.info.androidCapture;
			hasAndroidStatus = Number.isInteger(status);
			if (!hasAndroidStatus || !modalOpened || !window.imageStreamActive ||
				current !== window.previewGeneration || videoReady) return;
			meter.textContent = [
				'Server ready · Open HyperHDR TV and approve screen sharing on the TV.',
				'Sharing active · Waiting for a picture.',
				'Screen off · Waiting for the TV to wake.',
				'No new frames · A static screen or a separate video layer can cause this.',
				'Dark picture · A protected or separate video layer may be missing.',
				'Sharing started · Waiting for the first frame.',
				'Sony HDMI diagnostic · Preview is paused.',
				'Sony · Waiting for HDMI 2.',
				'Sony HDMI 2 · Waiting for video.',
				'Sony HDMI 2 · Input or picture unavailable. Retrying.',
				'Sony HDMI 2 · Access refused. Check the TV dashboard.',
				'Sony HDMI 2 · No visible picture.',
				'Sony HDMI 2 · Video unavailable for this input session.',
				'Sony HDMI 2 detected · TV does not support this video request (error 15).',
				'HDMI 2 selected · Open Live Preview on the paired player.',
				'Player paused · Waiting for the TV to confirm HDMI 2.',
				'HDMI 2 selected · Waiting for the player’s first visible frame.',
				'HDMI 2 pairing unavailable · Check the TV dashboard.',
				'Waiting for the previous LED source to stop.',
				'Sharing is off · Open HyperHDR TV on the player and select Start Android sharing.',
				'HDMI 2 selected · Check the paired player and its sharing permission.',
				'Sony input unavailable · Checking again automatically.',
				'Only the sharing icon is visible · Video may be protected. Sync resumes when a picture returns.',
				'Video zones · Waiting for a color grid.',
				'HDMI lighting · Waiting for edge colors.',
				'HDMI lighting · No recent colors. Check the sender, address and input.'
			][status] || 'Waiting for capture.';
		} catch { /* Disconnection is handled by the existing client. */ }
		finally { idleRequest = false; }
	}

	function feedWatcher() {
		explainIdle();
		clearInterval(feedTimer);
		feedTimer = setInterval(function() {
			if (!window.imageStreamActive || !modalOpened) return stopFeed();
			if (Date.now() - lastFeedFrame > 2000) {
				// A silent interval does not reset the server's JPEG reference.
				// Retain it only within this generation for a metadata-only return.
				const retained = lastBlob;
				resetFrames();
				lastBlob = retained;
				resetImage();
				ledsCanvasNodeCtx.clear();
				explainIdle();
			}
		}, 2000);
	}

	rate.addEventListener('change', () => {
		setStorage('ledsim_fps', rate.value);
		if (window.imageStreamActive) requestLedImageStart();
		else if (window.ledStreamActive) startColors();
	});

	$(window.hyperhdr).on('preview-reset', resetFrames);
	document.addEventListener('visibilitychange', () => {
		if (!modalOpened) return;
		if (document.hidden) {
			++treeEpoch;
			if (!treeCanvas.hidden) paintTree();
			hiddenStreams = [window.imageStreamActive, window.ledStreamActive];
			if (window.imageStreamActive) requestLedImageStop();
			if (window.ledStreamActive) requestLedColorsStop();
			stopFeed();
		} else if (hiddenStreams) {
			const [video, colors] = hiddenStreams;
			hiddenStreams = null;
			if (colors) startColors();
			if (video) {
				lastFeedFrame = Date.now();
				requestLedImageStart();
				feedWatcher();
			}
		}
	});

	function valid(meta) {
		return modalOpened && window.imageStreamActive && (!meta ||
			(meta.generation === window.previewGeneration &&
			meta.overlay === (window.ledStreamActive ? stage.value : 'none')));
	}

	function measure(meta, drawn) {
		if (!meta) return;
		const now = performance.now();
		if (!stats || meta.clockUs < stats.base.clockUs || meta.capture < stats.base.capture || meta.sent < stats.base.sent) {
			stats = {base:meta, start:now, drawn:0, painted:0};
			return;
		}
		stats.drawn += Number(drawn);
		if (drawn || window.ledStreamActive) stats.painted++;
		const seconds = (meta.clockUs - stats.base.clockUs) / 1000000;
		if (seconds < 1 || now <= stats.start) return;
		const delta = key => Number.isFinite(meta[key]) && Number.isFinite(stats.base[key])
			? Math.round((meta[key] - stats.base[key]) / seconds) : '–';
		const browser = n => Math.round(n * 1000 / (now - stats.start));
		const buffers = Number.isFinite(meta.bufferFps) ? 'Buffers ' + Math.round(meta.bufferFps) + ' · ' : '';
		const input = buffers + 'Input ' + delta('capture');
		const source = meta.androidCapture === 24 ? 'HDMI edge color estimate · ' :
			meta.androidCapture === 23 ? 'Video color grid · ' : '';
		meter.textContent = source + input + ' · JPEG ' + delta('encoded') +
			' · Video ' + browser(stats.drawn) + ' · Render ' + browser(stats.painted) +
			' · LED TX ' + delta('sent') + ' fps';
		if (pacing?.value === 'adaptive' && Number.isFinite(buffered.last))
			meter.textContent += ' · Buffer ' + Math.round(buffered.delay) + ' ms';
		if (meta.limit < (Number(rate.value) || 144)) meter.textContent += ' · Limited to ' + meta.limit;
		meter.title = 'Instance ' + window.currentHyperHdrInstance + ' · ' + leds.length + ' addresses. ' +
			'Buffers measures video buffer changes. Input includes repeated pictures. ' +
			'JPEG encodes · new video draws · preview paints · LED submissions. ' +
			'Repeats ' + delta('repeats') + '/s. Skips ' + delta('skips') + '/s. Server ' + (meta.ageUs / 1000).toFixed(1) +
			' ms. JPEG ' + (meta.jpegUs / 1000).toFixed(1) + ' ms.' +
			(meta.outputAgeMs == null ? '' : ' ICE sample age ' + meta.outputAgeMs + ' ms.');
		stats = {base:meta, start:now, drawn:0, painted:0};
	}

	function paintPreview() {
		animation = 0;
		const frame = ready;
		ready = null;
		if (frame) presentFrame(frame);
	}

	// Each bitmap stays paired with its own metadata in both timing modes.
	function presentFrame(frame) {
		const {bitmap, meta, blob} = frame;
		try {
			if (!valid(meta)) return;
			const draw = !!bitmap && (!videoReady || blob !== lastDrawn);
			if (draw) {
				const w = bitmap.naturalWidth || bitmap.width, h = bitmap.naturalHeight || bitmap.height;
				if (imageWidth !== w || imageHeight !== h) fitFrame(w, h);
				imageCanvasNodeCtx.drawImage(bitmap, 0, 0, canvas_width, canvas_height);
				lastDrawn = blob;
				videoReady = true;
			}
			lastFeedFrame = Date.now();
			if (meta && window.ledStreamActive) drawOverlay(meta);
			if (meta) ledsCanvasNodeCtx.canvas.dataset.generation = String(meta.generation);
			if (timing && frame.trace && timing.rows.includes(frame.trace)) {
				const now = performance.now();
				timing.paint(frame.trace, now);
				if (delivery) sampleDelivery(now);
				drawTiming(now);
			}
			measure(meta, draw);
		} finally {
			bitmap?.close?.();
			decodeNewest();
		}
	}

	async function decodeImage(blob) {
		if (window.createImageBitmap) {
			try { return await createImageBitmap(blob); } catch (_) { /* fall through to the image element */ }
		}
		const url = URL.createObjectURL(blob);
		try {
			const image = new Image();
			await new Promise((resolve, reject) => {
				image.onload = resolve;
				image.onerror = reject;
				image.src = url;
			});
			return image;
		} finally {
			URL.revokeObjectURL(url);
		}
	}

	async function decodeNewest() {
		if (!newest || decoding) return;
		// Repeated samples can update an already decoded frame before paint.
		if (ready && ready.blob === newest.blob) {
			skipPreview(ready);
			ready.trace = newest.trace;
			ready.meta = newest.meta;
			newest = null;
			return;
		}
		const frame = newest;
		newest = null;
		const token = epoch;
		decoding = true;
		try {
			if (!videoReady || frame.blob !== lastDrawn) {
				const start = frame.trace && performance.now();
				frame.bitmap = await decodeImage(frame.blob);
				if (frame.trace) frame.trace.decode = performance.now() - start;
			}
			if (token !== epoch || !valid(frame.meta)) {
				frame.bitmap?.close?.();
				return;
			}
			// Decode while a paint is pending. A later completed image replaces
			// its predecessor together with its own synchronized metadata.
			skipPreview(ready);
			ready?.bitmap?.close?.();
			ready = frame;
			if (!animation) animation = requestAnimationFrame(paintPreview);
		} catch (_) {
			// Skip malformed frames. The next valid JPEG can resume immediately.
			skipPreview(frame, 'error');
		} finally {
			decoding = false;
			decodeNewest();
		}
	}

	// The WebSocket sends the snapshot immediately before its JPEG. A repeat
	// references the previous JPEG and can carry a newer physical output.
	$(window.hyperhdr).on('cmd-ledcolors-preview-update', event => {
		const meta = event.response.result;
		header = meta.repeat ? null : meta;
		if (!valid(meta)) return;
		// A burst may replace the first image before its animation callback.
		// Start server deltas at receipt while counting browser draws at paint.
		if (!stats) stats = {base:meta, start:performance.now(), drawn:0, painted:0};
		if (!meta.repeat || !lastBlob) return;
		receiveFrame({blob:lastBlob, meta});
	});

	$(window.hyperhdr).on("cmd-image-stream-frame", event => {
		const meta = header;
		header = null;
		if (!modalOpened) return requestLedImageStop();
		if (!valid(meta) || (!meta && window.previewGeneration)) return;
		lastBlob = event.response;
		receiveFrame({blob:lastBlob, meta});
	});

	$(window.hyperhdr).on("cmd-ledcolors-ledstream-update", event => {
		if (!modalOpened) return requestLedColorsStop();
		if (!window.imageStreamActive && window.previewGeneration) {
			pendingOverlay = event.response.result;
			if (!overlayAnimation) overlayAnimation = requestAnimationFrame(() => {
				overlayAnimation = 0;
				if (modalOpened && !window.imageStreamActive && window.ledStreamActive) drawOverlay(pendingOverlay);
				pendingOverlay = null;
			});
		} else if (!window.previewGeneration) drawOverlay(event.response.result);
	});

	function drawOverlay(result) {
		if (!window.ledStreamActive || !!result.rgbw !== outputStage() ||
			!!result.sampling !== (stage.value === 'sampling')) return;
		if (result.sampling) return drawSampling(result.sampling, result.leds);
		if (result.rgbw && (!result.leds || result.white?.length !== leds.length)) {
			ledsCanvasNodeCtx.clear();
			ledsCanvasNodeCtx.fillStyle = '#333';
			ledsCanvasNodeCtx.fillRect(5, 5, 172, 24);
			ledsCanvasNodeCtx.fillStyle = 'white';
			ledsCanvasNodeCtx.textAlign = 'left';
			ledsCanvasNodeCtx.fillText('Waiting for RGBW64 output', 12, 21);
			return;
		}
		const colors = stage.value === 'white' ? result.white.flatMap(w => [w, w, w]) : result.leds;
		printLedsToCanvas(colors, result.crop);
	}

	
	$(window.hyperhdr).on("cmd-settings-update",function(event){
		var obj = event.response.data
		Object.getOwnPropertyNames(obj).forEach(function(val, idx, array) {
			window.serverInfo[val] = obj[val];
	  	});
		leds = window.serverConfig.leds;
		configureStage();
		updateLedLayout();
	});
	
});
