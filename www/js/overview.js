if (perfTimer == undefined || perfTimer == null)
{
	var perfTimer = setInterval(function ()
	{
		let counters = document.getElementsByClassName("perf_counter");
		if (counters != null && counters.length > 0)
		{
			for (let i = 0; i < counters.length; i++)
			{
				let pElem = counters[i].innerHTML;
				pElem = pElem.substring(1, pElem.length - 1);
				if (!isNaN(pElem))
				{
					counters[i].innerHTML = `(${Math.max(Number(pElem) - 1, 0)})`;
				}
			}
		}
		else
		{			
			clearInterval(perfTimer);
			perfTimer = null;
		}
	}, 1000);
}

if (sysPerfTimer == undefined || sysPerfTimer == null)
{
	var sysPerfTimer = setInterval(function ()
	{
		let counters = document.getElementById("performance_counters_card");
		if (counters != null)
		{
			requestPerformanceCounter(false);
		}
		else
		{			
			clearInterval(sysPerfTimer);
			sysPerfTimer = null;
		}
	}, 1000);
}

$(document).ready(function ()
{
	let performance = [];

	performTranslation();

	putInstanceName(document.getElementById("compent_status_header"));

	function updateGrabber()
	{
		if (window.serverInfo.grabberstate != null)
		{
			$("#dash_current_video_device").html(window.serverInfo.grabberstate.device);
			$("#dash_current_video_mode").html(window.serverInfo.grabberstate.videoMode);
		}
	}

	function insertReport(report)
	{
		let inserted = false;

		for (var i = 0; i < performance.length; i++)
		{
			if (performance[i].type == report.type && performance[i].id == report.id)
			{
				if (report.remove == 0)
				{
					performance[i] = report;
					inserted = true;
				}
				else
				{
					performance.splice(i, 1);

					if (report.type == 1)
					{
						document.getElementById("perf_usb_data_holder").innerHTML = "";
						let grabberContainer = document.getElementById("perf_grabber_data");
						if (grabberContainer != null)
						{
							grabberContainer.classList.add("d-none");
						}
					}
					else if (report.type == 2 || report.type == 3)
					{
						let holder = document.getElementById("perf_per_instance_data_row" + report.id);

						if (!(holder === null))
						{
							let placer = (report == 2) ? holder.firstElementChild : holder.lastElementChild;

							if (!(placer === null))
								placer.parentNode.removeChild(placer);

							if (holder.childElementCount == 0)
								holder.parentNode.removeChild(holder);
						}
					}

					return;
				}
			}
		}

		if (!inserted && report.remove == 0)
		{
			performance.push(report);
		}
	}

	function updatePerformance(report)
	{
		if (document.getElementById("perf_per_instance_data_row") == null)
			return;

		if (report.hasOwnProperty("broadcast"))
		{
			for (var i = 0; i < report.broadcast.length; i++)
			{
				insertReport(report.broadcast[i]);
			}
		}
		else
			insertReport(report);

		renderReport();
	}

	function renderReport()
	{
		const waitingSpinner = '<svg data-src="svg/spinner_small.svg" fill="currentColor" class="svg4hyperhdr ms-1"></svg>' + $.i18n("perf_please_wait");
		const fpsTag = '<span class="card-tools"><span class="badge bg-secondary" style="font-weight: normal;">fps</span></span>';

		for (var i = 0; i < performance.length; i++)
		{
			if (performance[i].hasOwnProperty("rendered"))
				continue;

			const curElem = performance[i];

			curElem.rendered = true;

			if (curElem.type == 1)
			{
				let render = (curElem.token <= 0) ? waitingSpinner :
					`<span class="card-tools"><span class="badge bg-secondary" style="font-size: 1em;font-weight: normal;">${curElem.param1.toFixed(1)} fps</span></span>` +
					` <small>&nbsp;${curElem.param2}ms</small><svg data-src="svg/performance_clock.svg" fill="currentColor" class="svg4hyperhdr ms-1 me-2"></svg><small>${curElem.param3}</small><svg data-src="svg/performance_two_ways.svg" fill="currentColor" class="svg4hyperhdr ms-0 me-0"></svg>`+
					((curElem.param4 != 0)?`, ${$.i18n("perf_invalid_frames")}: <small>${curElem.param4}</small>`:``);
				render += ` <span class='perf_counter small text-muted'>(${curElem.refresh})</span>`;

				let content = document.getElementById("perf_usb_data_holder");

				if (content!=null)
					content.innerHTML = render;
				
				let grabberContainer = document.getElementById("perf_grabber_data");
				if (grabberContainer != null)
				{
					grabberContainer.classList.remove("d-none");
				}
			}
			else if (curElem.type == 2 || curElem.type == 3)
			{
				let idElem = "perf_per_instance_data_row" + curElem.id;
				let holder = document.getElementById(idElem);

				if (holder == null)
				{
					let hook = document.getElementById("perf_per_instance_data_holder");
					if (hook != null)
					{
						holder = document.getElementById("perf_per_instance_data_row").cloneNode(true);
						holder.id = idElem;
						holder.classList.add("border-bottom");
						hook.appendChild(holder);
					}
				}

				if (holder != null)
				{
					let placer = (curElem.type == 2) ? holder.firstElementChild : holder.lastElementChild;

					if (placer != null)
					{
						let warningM = "";
						if (curElem.param4 > 0)
						 	warningM = ` <small>${curElem.param4}</small><svg data-src="svg/trash.svg" fill="currentColor" class="svg4hyperhdr"></svg>`;
						if (curElem.param4 > 120)
							warningM = `<span style="color:red">${warningM}</span>`;
						let render = (curElem.token <= 0) ? ((curElem.type == 2) ? `<span class="card-tools"><span class="badge bg-danger" style="font-size: 1em;font-weight: normal;">${curElem.name}</span></span>&nbsp;` : "") + waitingSpinner : (curElem.type == 2) ?
							`<span class="card-tools"><span class="badge bg-danger" style="font-size: 1em;font-weight: normal;">${curElem.name}</span></span> <span class="card-tools me-1"><span class="badge bg-secondary" style="font-size: 1em;font-weight: normal;">${curElem.param1.toFixed(1)} fps</span></span> <small>${curElem.param2}</small><svg data-src="svg/performance_two_ways.svg" fill="currentColor" class="svg4hyperhdr ms-0 me-0"></svg>` :
							`<span class="card-tools"><span class="badge bg-success" style="font-size: 1em;font-weight: normal;">${curElem.name}</span></span> <span class="card-tools me-1"><span class="badge bg-secondary" style="font-size: 1em;font-weight: normal;">${curElem.param1.toFixed(1)} fps</span></span> <small>${curElem.param3}</small><svg data-src="svg/performance_in.svg" style="width:8px;top:0px;" fill="currentColor" class="svg4hyperhdr ms-0 me-0"></svg> <small>${curElem.param2}</small><svg data-src="svg/performance_out.svg" style="width:8px;top:-2.5px;" fill="currentColor" class="svg4hyperhdr ms-0 me-0"></svg>${warningM}`;
						render += ` <span class='perf_counter small text-muted'>(${curElem.refresh})</span>`;
						placer.innerHTML = render;
					}
				}
			}
			else if (curElem.type == 4)
			{
				let holderCPU = document.getElementById("perf_cpu_usage");
				if (holderCPU != null)
				{
					const objStat = JSON.parse(curElem.name);

					if (objStat.cores == null || objStat.total == null)
						continue;

					let resCore = "";
					let valCPU = objStat.total;
					let valCPUString = (Math.round(valCPU) > 99) ? "100" : (" " + Math.round(valCPU)).slice(-2);

					objStat.cores.forEach((val) => {
						let scale = Math.max(Math.min(Math.round(val * 20), 20), 1);
						let color = (val <= 0.5) ? "cpu_low_usage" : ((val <= 0.8) ? "cpu_medium_usage" : "cpu_high_usage");
						let box = `<rect x='0' y='${(20 - scale)}' width='12' height='${scale}' />`;
						resCore += `<svg width='12' height='20' viewBox='0 0 10 20' class='specialchar ${color}'>${box}</svg>`;
					});

					let retTotalCpu = (valCPU < 50) ? `<span class='cpu_low_usage'>${valCPUString}</span>` :
									  ((valCPU < 90) ? `<span class='cpu_medium_usage'>${valCPUString}</span>` :
										`<span class='cpu_high_usage'>${valCPUString}</span>`);
					holderCPU.innerHTML = `${resCore} (${retTotalCpu}%)`;
				}

				holderCPU = document.getElementById("perf_cell_cpu_usage");
				if (holderCPU != null)
				{
					holderCPU.classList.remove("d-none");
				}
				holderCPU = document.getElementById("perf_cell_hardware");
				if (holderCPU != null)
				{
					holderCPU.classList.remove("d-none");
				}
			}
			else if (curElem.type == 5)
			{
				let holderRAM = document.getElementById("perf_ram_usage");
				if (holderRAM != null)
				{
					const objStat = JSON.parse(curElem.name);

					if (objStat.aspect == null || objStat.takenMem == null || objStat.totalPhysMem == null)
						continue;

					let aspectVal = (objStat.aspect > 99) ? "100" : (" " + objStat.aspect).slice(-2);
					let color = (objStat.aspect < 50) ? "cpu_low_usage" : ((objStat.aspect < 90) ? "cpu_medium_usage" : "cpu_high_usage");

					holderRAM.innerHTML = `${objStat.takenMem} / ${objStat.totalPhysMem}MB (<span class='${color}'>${aspectVal}%</span>)`;
				}
				holderRAM = document.getElementById("perf_cell_ram_usage");
				if (holderRAM != null)
				{
					holderRAM.classList.remove("d-none");
				}
				holderRAM = document.getElementById("perf_cell_hardware");
				if (holderRAM != null)
				{
					holderRAM.classList.remove("d-none");
				}
			}
			else if (curElem.type == 6)
			{				
				let holderTEMP = document.getElementById("perf_temperature");
				if (holderTEMP != null)
				{
					holderTEMP.innerHTML = curElem.name + "℃";
				}
				holderTEMP = document.getElementById("perf_cell_temperature");
				if (holderTEMP != null)
				{
					holderTEMP.classList.remove("d-none");
				}
				holderTEMP = document.getElementById("perf_cell_linux");
				if (holderTEMP != null)
				{
					holderTEMP.classList.remove("d-none");
				}
			}
			else if (curElem.type == 7)
			{
				let holderVOLTAGE = document.getElementById("perf_undervoltage");
				if (holderVOLTAGE != null)
				{
					holderVOLTAGE.innerHTML = (curElem.name != "1") ? "<span class='stats-report-ok fw-bold'>" + $.i18n('perf_no') + "</span>" : "<span class='stats-report-error fw-bold'>" + $.i18n('general_btn_yes') + "</span>" + '<svg data-src="svg/performance_undervoltage.svg" class="svg4hyperhdr ms-1"></svg>';
				}
				holderVOLTAGE = document.getElementById("perf_cell_undervoltage");
				if (holderVOLTAGE != null)
				{
					holderVOLTAGE.classList.remove("d-none");
				}
				holderVOLTAGE = document.getElementById("perf_cell_linux");
				if (holderVOLTAGE != null)
				{
					holderVOLTAGE.classList.remove("d-none");
				}
			}
		}
	}

	function updateComponents()
	{
		var components = window.comps;
		var components_html = '<div class="row border-bottom hyperhdr-vcenter text-primary" style="height:3em;">'+
								'<div class="col-9 col-md-8 fw-bold ps-3" data-i18n="dashboard_componentbox_label_comp">Component</div>'+
								'<div class="col-3 col-md-4 fw-bold text-center" data-i18n="dashboard_componentbox_label_status">Status</div>'+
							  '</div>';
		for (var idx = 0; idx < components.length; idx++)
		{
			if (components[idx].name === "VIDEOGRABBER")
			{
				if (window.serverInfo.grabbers == null || Object.keys(window.serverInfo.grabbers).length === 0)
					continue;
			}
			else if (components[idx].name === "SYSTEMGRABBER")
			{
				if (window.serverInfo.systemGrabbers == null || Object.keys(window.serverInfo.systemGrabbers).length === 0)
					continue;
			}

			if (components[idx].name != "ALL" && components[idx].name != "GRABBER")
				components_html += `<div class="row border-bottom hyperhdr-vcenter" style="height:3em;"><div class="col-9 col-md-8 ps-4 ${(components[idx].enabled ? "" : "text-muted")}">${$.i18n('general_comp_' + components[idx].name)}</div><div class="col-3 col-md-4 text-center"><svg data-src="svg/overview_component_${(components[idx].enabled ? "on" : "off")}.svg" fill="currentColor" class="svg4hyperhdr top-0 ps-1"></svg></div></div>`;
		}
		$("#tab_components").html(components_html);

		//info
		var hyperhdr_enabled = true;

		components.forEach(function (obj)
		{
			if (obj.name == "ALL")
			{
				hyperhdr_enabled = obj.enabled
			}
		});

		var instancename = window.currentHyperHdrInstanceName;

		$('#dash_statush').html(hyperhdr_enabled ? '<span style="color:green">' + $.i18n('general_btn_on') + '</span>' : '<span style="color:red">' + $.i18n('general_btn_off') + '</span>');
		$('#btn_hsc').html(hyperhdr_enabled ? '<button class="btn btn-sm btn-danger" onClick="requestSetComponentState(\'ALL\',false)">' + $.i18n('dashboard_infobox_label_disableh', instancename) + '</button>' : '<button class="btn btn-sm btn-success" onClick="requestSetComponentState(\'ALL\',true)">' + $.i18n('dashboard_infobox_label_enableh', instancename) + '</button>');
	}

	function updateNetworkServices()
	{
		let networkSessions = window.serverInfo.sessions;
		if (networkSessions == null || networkSessions.length == 0)
		{
			$('#device_discovery_panel').addClass('d-none');
			return;
		}

		var networkSessions_html =
					'<div class="row border-bottom text-primary hyperhdr-vcenter" style="min-height:3em;">'+
						'<div class="col-4 col-md-3 fw-bold ps-1 ps-md-4 pe-2 pe-md-1" data-i18n="edt_conf_stream_device_title">Device</div>'+
						'<div class="col-4 col-md-4 fw-bold ps-0 pe-1 pe-md-2" data-i18n="device_address">Address</div>'+
						'<div class="col-4 col-md-5 fw-bold ps-0 pe-0 pe-md-1" data-i18n="edt_dev_spec_lights_name">Name</div>'+
					'</div>';

		for(var i = 0; i< networkSessions.length; i++)
		{
			let portName = (networkSessions[i].port >= 0) ? `:${networkSessions[i].port}` : "";

			networkSessions_html += `<div class="row border-bottom hyperhdr-vcenter" style="min-height:3em;">`+
										`<div class="col-4 col-md-3 ps-1 ps-md-4 pe-2 pe-md-1">${networkSessions[i].name}</div>`+
										`<div class="col-4 col-md-4 ps-0 pe-1 pe-md-2">${networkSessions[i].address}${portName}</div>`+
										`<div class="col-4 col-md-5 ps-0 pe-0 pe-md-1">${networkSessions[i].host}</div>`+
									`</div>`;
		}
		$("#device_discovery_container").html(networkSessions_html);

		$('#device_discovery_panel').removeClass('d-none');
	}



	// add more info
	$('#dash_leddevice').html(window.serverConfig.device.type);
	$('#dash_currv').html(window.currentVersion);
	$('#dash_instance').html(window.currentHyperHdrInstanceName);

	getReleases(function (callback)
	{
		if (callback)
		{
			$('#dash_latev').html(window.latestVersion.tag_name);

			if (compareHyperHdrVersion(window.latestVersion.tag_name, window.currentVersion))
				$('#versioninforesult').html('<div class="callout callout-warning" style="margin:0px"><a target="_blank" href="' + window.latestVersion.html_url + '">' + $.i18n('dashboard_infobox_message_updatewarning', window.latestVersion.tag_name) + '</a></div>');
			else
				$('#versioninforesult').html('<div class="callout callout-success" style="margin:0px">' + $.i18n('dashboard_infobox_message_updatesuccess') + '</div>');

		}
	});


	//determine platform
	var html = "";

	if (window.serverInfo.grabbers != null && window.serverInfo.grabbers != undefined &&
		window.serverInfo.grabbers.active != null && window.serverInfo.grabbers.active != undefined)
	{
		var grabbers = window.serverInfo.grabbers.active;
		if (grabbers.indexOf('Media Foundation') > -1)
			html += 'Windows (Microsoft Media Foundation)';
		else if (grabbers.indexOf('macOS AVF') > -1)
			html += 'macOS (AVF)';
		else if (grabbers.indexOf('V4L2') > -1)
			html += 'Linux (V4L2)';
		else
			html += 'Unknown';
	}
	else
	{
		html = 'None';
	}

	$('#dash_platform').html(html);


	//interval update
	updateComponents();
	updateNetworkServices();
	updateGrabber();

	$(window.hyperhdr).on("components-updated", updateComponents);
	$(window.hyperhdr).off("cmd-sessions-received").on("cmd-sessions-received", updateNetworkServices);
	$(window.hyperhdr).on("grabberstate-update", updateGrabber);

	sendToHyperhdr("serverinfo", "", '"subscribe":["performance-update"]');
	$(window.hyperhdr).off("cmd-performance-update").on("cmd-performance-update", function (event)
	{
		updatePerformance(event.response.data);
	});

	requestPerformanceCounter(true);

	removeOverlay();
});

// Ambilight runs only on the visible dashboard. Each sample belongs to the
// selected instance and the input priority that actually reached its mapper.
;(function ambilightDiagnostics() {
	const panel = document.getElementById('ambilight');
	if (!panel || panel.dataset.bound) return;
	panel.dataset.bound = '1';
	const status = panel.querySelector('[data-status]');
	let previous, timer, busy = false, tan = 41000;
	const number = (n, digits = 0) => Number.isFinite(n) ? n.toFixed(digits) : '–';
	const borders = value => Array.isArray(value) ? value.join(' / ') : '–';
	function show(stage, ...lines) {
		const target = panel.querySelector('[data-stage="' + stage + '"]');
		target.style.whiteSpace = 'pre-line';
		target.textContent = lines.join('\n');
	}
	function reset(message) {
		status.textContent = message;
		for (const item of panel.querySelectorAll('[data-stage]')) item.textContent = '–';
		previous = null;
		for (const event of pending.values()) event.state = 'recovery unknown';
		pending.clear();
		firstQuery = null;
	}
	const samples = [], events = [];
	const pending = new Map();
	const download = panel.querySelector('[data-export]');
	const eventList = panel.querySelector('[data-events]');
	const summary = panel.querySelector('[data-history]');
	const range = panel.querySelector('[data-window]');
	const table = panel.querySelector('[data-timing]');
	const freshness = panel.querySelector('[data-freshness]');
	const labels = {capture:'PicCap', input:'HyperHDR input', output:'DDP output',
		callback:'WLED arrival', locked:'After lock', present:'Presentation'};
	const numeric = n => Number.isFinite(n) ? n : null;
	let historyInstance, firstQuery;

	function clearHistory() {
		samples.length = events.length = 0;
		pending.clear();
		firstQuery = null;
		download.disabled = true;
		eventList.replaceChildren();
		table.replaceChildren();
		freshness.textContent = '';
		summary.textContent = 'Collecting while open';
		for (const line of panel.querySelectorAll('[data-line]')) line.removeAttribute('d');
	}

	// Recompute maxima from retained samples so a single busy second cannot
	// evict a long interruption from the shorter, human-readable event list.
	function selected() {
		const windowSeconds = Number(range.value);
		const to = samples.length ? samples[samples.length - 1].time : Date.now();
		const from = to - windowSeconds * 1000;
		const visible = samples.filter(s => s.time > from);
		const worst = {};
		for (const s of visible) {
			for (const [key, peak] of Object.entries(s.peaks)) {
				if (peak.time > from && (!worst[key] || peak.ms > worst[key].ms)) worst[key] = peak;
			}
		}
		return {windowSeconds, from, to, worst, samples:visible, events:events.filter(e => e.time > from)};
	}

	range.addEventListener('change', drawHistory);
	// Export only local labels, timestamps and numbers. Never serialize raw API replies.
	download.addEventListener('click', () => {
		const blob = new Blob([JSON.stringify(selected(), null, 2)], {type:'application/json'});
		const link = document.createElement('a');
		link.href = URL.createObjectURL(blob);
		link.download = 'ambilight-diagnostics.json';
		link.click();
		setTimeout(() => URL.revokeObjectURL(link.href), 1000);
	});

	function drawHistory() {
		const {samples:visible, events:recent, worst, windowSeconds} = selected();
		download.disabled = !visible.length;
		const latest = visible[visible.length - 1];
		const rowsByStage = Object.entries(labels).map(([key, name]) => {
			const peak = worst[key], timing = latest?.timing[key];
			const row = document.createElement('tr');
			for (const text of [name, peak ? peak.ms + ' ms' : '–',
				peak ? new Date(peak.time).toLocaleTimeString() : '–',
				number(timing?.p95), number(timing?.p99), number(timing?.max)]) {
				const cell = document.createElement('td');
				cell.textContent = text;
				row.append(cell);
			}
			return row;
		});
		table.replaceChildren(...rowsByStage);
		freshness.textContent = !latest || latest.queryAge === null ? 'Controller timing unavailable'
			: latest.queryAge > 3000 ? 'Stale status · last reply ' + number(latest.queryAge) + ' ms ago'
			: latest.timing.callback ? number(latest.bursts) + ' bursts after pauses · ' + number(latest.waitMax) + ' ms longest guard wait'
			: 'Controller timing unavailable';
		const lines = panel.querySelectorAll('[data-line]');
		let top = 60;
		for (const sample of visible)
			for (const line of lines) top = Math.max(top, sample[line.dataset.line] || 0);
		top = Math.ceil(top / 10) * 10;
		for (const line of lines) {
			let path = '', move = true;
			visible.forEach((sample, n) => {
				if (n && sample.time - visible[n-1].time > 3500) move = true;
				const value = sample[line.dataset.line];
				if (value === null) { move = true; return; }
				path += (move ? 'M' : 'L') + (480 - 480 * (latest.time - sample.time) / (windowSeconds * 1000)).toFixed(1) + ' ' + (53 - 52 * value / top).toFixed(1);
				move = false;
			});
			line.setAttribute('d', path);
		}
		summary.textContent = visible.length + ' samples · 0–' + top + '/s · ' + recent.length + ' events';
		const rows = recent.reverse().map(event => {
			const row = document.createElement('li');
			const duration = event.ms === null ? '' : ' · ' + event.ms + ' ms';
			row.textContent = new Date(event.time).toLocaleTimeString() + ' · ' + event.stage + ' · ' +
				event.reason + (event.count > 1 ? ' ×' + event.count : '') + duration + ' · ' + event.state;
			return row;
		});
		eventList.replaceChildren(...rows);
	}

	function observe(data, last, rates, now) {
		const time = Date.now();
		const {capture:c, input:i, output:o, controller:w} = data;
		const fresh = w && w.sampleAge <= 3000;
		const peaks = {}, timing = {};
		function peak(key, source, delay = 0) {
			if (source?.peak > 50 && Number.isFinite(source.peak) && Number.isFinite(source.peakAge) &&
				source.peakAge >= 0 && Number.isFinite(delay) && delay >= 0)
				peaks[key] = {ms:source.peak, time:time - Math.round(source.peakAge + delay)};
		}
		if (c?.age <= 3000) peak('capture', c, c.age);
		peak('input', i);
		peak('output', o);
		if (fresh) {
			for (const key of ['callback','locked','present']) {
				const stage = w[key];
				if (!stage) continue;
				peak(key, stage, w.sampleAge);
				timing[key] = {};
				for (const name of ['n','p95','p99','max','over250','over1000'])
					timing[key][name] = numeric(stage[name]);
			}
		}
		samples.push({time, ...rates, peaks, timing, bursts:fresh ? numeric(w.bursts) : null,
			waitMax:fresh ? numeric(w.waitMax) : null, captureFps:c?.age <= 3000 ? numeric(c.fps) : null, inputAge:numeric(i?.age),
			outputAge:numeric(o?.age), pushAge:fresh ? numeric(w.age) : null, queryAge:numeric(w?.sampleAge)});
		if (samples.length > 120) samples.shift();

		function add(stage, reason, count, ms, state) {
			const event = {time, stage, reason, count, ms:numeric(ms), state};
			if (events.length === 60) events.shift();
			events.push(event);
			return event;
		}

		function stage(label, current, old, age, limit, reason, signals = {}) {
			const open = pending.get(label);
			const gaps = current?.gaps - old?.gaps;
			if (Number.isFinite(age) && age > limit) {
				if (open) open.ms = age;
				else pending.set(label, add(label, reason, 1, age, 'ongoing'));
			} else if (open && Number.isFinite(age)) {
				open.ms = gaps > 0 ? numeric(current.lastGap) : Math.max(0, Math.round(open.ms + now - last.time - age));
				open.state = 'recovered';
				pending.delete(label);
			}
			if (!current || !old) return;
			if (gaps > 0 && open?.state !== 'recovered')
				add(label, 'Frame interval · cause unknown', gaps, current.lastGap, 'recovered');
			for (const [key, message] of Object.entries(signals)) {
				if (current[key] > old[key])
					add(label, message, current[key] - old[key], key === 'waits' ? current.lastWait : null, 'observed');
			}
		}

		// Stale status replies give no evidence of a UDP interruption.
		if (firstQuery === null) firstQuery = now;
		const prev = last?.data;
		const reboot = fresh && (w.uptime < prev?.controller?.uptime || w.rx < prev?.controller?.rx);
		const sameInput = prev && data.priority === prev.priority;
		const restart = c?.session && prev?.capture?.session && c.session !== prev.capture.session;
		for (const [label, open] of pending) {
			if ((['PicCap','HyperHDR input'].includes(label) && (!sameInput || restart)) ||
				(['WLED','Status query'].includes(label) && !data.configured) ||
				(['WLED','Status query'].includes(label) && reboot)) {
				open.state = 'recovery unknown';
				pending.delete(label);
			}
		}
		if (reboot) add('WLED', 'Controller restarted or counters reset', 1, null, 'observed');
		if (data.configured) stage('Status query', null, null, w?.sampleAge ?? Math.round(now - firstQuery), 3000, 'No fresh reply');
		if (restart) add('PicCap', 'New capture session', 1, null, 'observed');
		if (c) stage('PicCap', c, sameInput && !restart ? prev.capture : null, c.age, 3000, 'No capture report',
			{waits:'Capture wait', skipped:'Skipped before registration', errors:'Send failed', restarts:'Backend restart'});
		if (i) stage('HyperHDR input', i, sameInput && !restart ? prev.input : null, i.age, 250, 'No arrival · cause unknown');
		if (o) stage('DDP output', o, prev?.output, o.age, 250, 'No submission · cause unknown', {errors:'Local send failed'});
		if (fresh) stage('WLED', w, reboot ? null : prev?.controller, w.age, 250,
			'No PUSH · cause unknown', {drop:'Sequence rejected', lockMiss:'Lock timeout', discard:'Staging discard'});
		drawHistory();
	}
	const stripToggle = panel.querySelector('[data-strip-toggle]');
	const detail = panel.querySelector('[data-strip-detail]');
	stripToggle.addEventListener('change', () => {
		detail.hidden = !stripToggle.checked;
		show('delivery', 'Waiting for the next controller sample…');
		show('strips', '');
	});

	// Compare adjacent, balanced snapshots only. DDP frames still pending
	// at either endpoint are included when they reach a final disposition.
	function deliveryWindow(w, old, ms) {
		if (!(w?.active && old?.active && w.sampleAge <= 3000 && old.sampleAge <= 3000)
			|| w.uptime < old.uptime || w.rx < old.rx || w.format !== old.format) return null;
		ms += old.sampleAge - w.sampleAge;
		const a = old.delivery, b = w.delivery;
		if (!a || !b || ms <= 250 || ms >= 3500) return null;
		const [ready, shown, replaced, cleared] = ['ready', 'shown', 'coalesced', 'cleared'].map(k => b[k] - a[k]);
		if (![ready, shown, replaced, cleared].every(n => Number.isSafeInteger(n) && n >= 0)
			|| ready + Number(a.pending) !== shown + replaced + cleared + Number(b.pending)) return null;
		const result = {ms:Math.round(ms), ready, shown, replaced, cleared, pending:Number(b.pending), p95UpperMs:null};
		for (const k of ['rapidReplacements', 'heldRepeats', 'pushAfterHold']) {
			const n = b[k] - a[k];
			if (Number.isSafeInteger(n) && n >= 0) result[k] = n;
		}
		if (!shown || !b.bounds || b.bounds.length !== a.bounds?.length ||
			!b.bounds.every((n, i) => n === a.bounds[i]) || b.ageBins?.length !== b.bounds.length + 1 ||
			a.ageBins?.length !== b.ageBins.length) return result;
		const bins = b.ageBins.map((n, i) => n - a.ageBins[i]);
		if (!bins.every(n => Number.isSafeInteger(n) && n >= 0) || bins.reduce((x, y) => x + y, 0) !== shown) return result;
		let rank = Math.ceil(shown * .95);
		const index = bins.findIndex(n => (rank -= n) <= 0);
		if (index >= 0 && index < b.bounds.length) result.p95UpperMs = numeric(b.bounds[index]);
		else result.p95OverMs = numeric(b.bounds[b.bounds.length - 1]);
		return result;
	}

	function renderOutputs(w, old, elapsed) {
		if (!stripToggle.checked) return {};
		if (!w || !(w.sampleAge <= 3000)) {
			show('delivery', w ? 'Stale controller sample' : 'Waiting for WLED…');
			show('strips', '');
			return {};
		}
		const delivery = deliveryWindow(w, old, elapsed);
		if (delivery) {
			const d = delivery, total = d.shown + d.replaced;
			const pct = total ? ' (' + number(100 * d.replaced / total, 1) + '%)' : '';
			const p95 = d.p95UpperMs !== null ? '≤ ' + d.p95UpperMs + ' ms'
				: Number.isFinite(d.p95OverMs) ? '> ' + d.p95OverMs + ' ms' : '–';
			show('delivery', d.shown + ' fresh · ' + d.replaced + ' replaced' + pct + ' · ' + d.cleared + ' cleared in ' + number(d.ms / 1000, 1) + ' s',
				'Arrival to LED bus p95 ' + p95 +
				(d.rapidReplacements == null ? '' : ' · ' + d.rapidReplacements + ' replaced within 2 ms') +
				(d.pushAfterHold == null ? '' : ' · ' + d.pushAfterHold + ' updates during deferred repeats'));
		} else show('delivery', !w.active ? 'No active DDP stream' : w.stripLegacy && !w.delivery
			? 'Delivery counters unavailable' : 'Waiting for consecutive frame counters…');

		const s = w.strips;
		if (!s || !(s.age <= 3500) || !s.buses?.length) {
			show('strips', w.stripLegacy ? 'This WLED build has no strip monitor.' : !s ? 'Waiting for a strip sample…'
				: s.age > 3500 ? 'No recent LED output' : 'No SK6812 or WS2805 outputs');
			return {delivery};
		}
		// Export numeric values only, even if a controller returns extra fields.
		const strips = s.buses.slice(0, 8).map(b => ({
			type:numeric(b.type), index:numeric(b.index), start:numeric(b.start), length:numeric(b.length),
			wireUs:numeric(b.wireUs), phases:numeric(b.phases), scale:numeric(b.scale),
			mean:Array.isArray(b.mean) ? b.mean.slice(0, 5).map(numeric) : null
		}));
		const prior = old?.strips;
		const dt = s.at - prior?.at;
		const stripHz = prior?.age <= 3500 && old.uptime <= w.uptime && dt > 250 && dt <= 5000 && s.shows >= prior.shows
			? numeric((s.shows - prior.shows) * 1000 / dt) : null;
		const rows = strips.map(b => {
			const cct = b.type === 32;
			const labels = cct ? ['R', 'G', 'B', 'WW', 'CW'] : ['R', 'G', 'B', 'W'];
			const levels = b.mean ? labels.map((k, i) => k + ' ' + number(b.mean[i], 1)).join(' · ') : 'Channel averages unavailable';
			const scale = b.scale === 255 ? 'No limiting' : 'Limited to ' + number(100 * b.scale / 255, 1) + '%';
			const phases = b.phases === 1 ? 'Dither off' : b.phases + ' phases';
			return (cct ? 'WS2805' : 'SK6812') + ' · LEDs ' + b.start + '–' + (b.start + b.length - 1) +
				' · ' + phases + ' · ' + scale +
				' · ~' + number(b.wireUs / 1000, 2) + ' ms wire\n' + levels;
		});
		if (s.more) rows.push('Showing the first eight supported outputs.');
		const rate = stripHz !== null ? number(stripHz, 1) + ' bus refreshes/s · ' : '';
		show('strips', rate + 'Sampled ' + number(s.age / 1000, 1) + ' s ago', ...rows);
		return {delivery, strips, stripAge:numeric(s.age), stripHz};
	}

	function render(data) {
		if (!data.configured) data = {...data, output:null, controller:null};
		const now = performance.now();
		const {capture: c, input: i, crop: b, output: o, controller: w} = data;
		if (historyInstance !== data.instance) {
			clearHistory();
			historyInstance = data.instance;
		}
		const last = previous && previous.data.instance === data.instance ? previous : null;
		function rate(group, key) {
			if (!last) return '–';
			const old = last.data[group];
			const current = data[group];
			let elapsed = now - last.time;
			const value = source => key === 'present' ? source?.present?.n : source?.[key];
			const before = value(old), after = value(current);
			if (!Number.isFinite(before) || !Number.isFinite(after) || after < before) return '–';
			if (group === 'input' && (last.data.priority !== data.priority ||
				last.data.capture?.session !== data.capture?.session)) return '–';
			if (group === 'controller') {
				if (!(old.sampleAge <= 3000 && current.sampleAge <= 3000) ||
					current.uptime < old.uptime || current.rx < old.rx) return '–';
				elapsed += old.sampleAge - current.sampleAge;
			}
			return elapsed > 250 && elapsed < 3500 ? number(1000 * (after - before) / elapsed, 1) : '–';
		}
		status.textContent = 'Instance ' + data.instance + ' · Priority ' + data.priority;
		// AI: below section was generated by an AI
		const tree = data.twinkly;
		const treePanel = panel.querySelector('[data-tree]');
		if (treePanel) {
			treePanel.hidden = !tree;
			if (tree) {
				const details = tree.leds ? ' · ' + number(tree.leds) + ' LEDs · ' +
					(tree.mapped ? 'Mapped' : 'Single color') + ' · ' + rate('twinkly', 'sent') +
					' sent/s · Limit ' + number(tree.fpsLimit) + ' FPS' : '';
				const missed = tree.missedReads ? ' · ' + number(tree.missedReads) + ' missed mode reads' : '';
				const reason = tree.lastError ? ' · Last error ' + tree.lastError : '';
				show('twinkly', tree.state + details + ' · ' + number(tree.errors || 0) + ' errors' + missed + reason);
			}
		}
		// AI: end
		if (!c || c.age > 3000) show('capture', c ? 'Stale capture sample' : 'No capture statistics');
		else show('capture', c.width + ' × ' + c.height + ' · ' + c.format, c.source + ' · ' + number(c.fps, 1) + ' FPS',
			number(c.restarts) + ' restarts · ' + number(c.errors) + ' send errors',
			number(c.skipped) + ' skipped · ' + number(c.waits) + ' long waits');
		if (!i) show('input', 'No active image');
		else show('input', i.age > 3000 ? 'Stale input' : rate('input', 'received') + ' in · ' + rate('input', 'processed') + ' processed FPS',
			'Last frame ' + number(i.age) + ' ms ago', b?.enabled ? 'Detected ' + borders(b.detected) : 'Crop disabled',
			b?.enabled ? 'Applied ' + borders(b.applied) + (b.pending ? ' · ' + b.pending + ' pending' : '') : '');
		if (o) show('output', rate('output', 'sent') + ' frames/s', number(o.errors) + ' local send errors' +
			(Number.isFinite(o.ipv4Tos) ? ' · IPv4 DSCP ' + (o.ipv4Tos >> 2) : ''),
			Number.isFinite(o.tight) && Number.isFinite(o.over16) ?
				'TX gaps ≤2 ms · ' + rate('output','tight') + '/s · >16 ms · ' + rate('output','over16') + '/s' : '',
			w?.active && w.sampleAge <= 3000 ? (w.format || 'Format unavailable') + (w.fallback ? ' · 8-bit fallback' : '') : '');
		else show('output', data.configured ? 'DDP disabled' : 'No WLED target');
		if (!data.configured || !w || w.sampleAge > 3000) show('controller', !data.configured ? 'Unconfigured' : w ? 'Stale controller sample' : 'Waiting for WLED',
			w && data.configured ? 'Last reply ' + number(w.sampleAge) + ' ms ago' : '');
		else show('controller', w.active ? rate('controller', 'rx') + ' packets/s · ' + rate('controller', 'push') + ' PUSH/s' : 'DDP inactive',
			rate('controller', 'present') + ' fresh frames/s · ' + number(w.fps) + ' LED refreshes/s', 'Last PUSH ' + number(w.age) + ' ms ago',
			'Last reply ' + number(w.sampleAge) + ' ms ago',
			number(w.drop) + ' rejected · ' + number(w.lockMiss) + ' lock timeouts · ' + number(w.discard) + ' discards',
			'Gaps >50 / 250 / 1000 ms in ~1 min: ' + [w.recent50, w.recent250, w.recent1000].map(v => number(v)).join(' / '),
			number(w.longestGap ?? w.maxgap) + ' ms largest gap');
		const measured = (group, key) => numeric(Number(rate(group, key)));
		observe(data, last, {...renderOutputs(w, last?.data.controller, now - last?.time), processed:measured('input','processed'), sent:measured('output','sent'),
			ipv4Tos:numeric(o?.ipv4Tos), txWithin2:measured('output','tight'), txOver16:measured('output','over16'),
			push:measured('controller','push'), presented:measured('controller','present'),
			refresh:w?.sampleAge <= 3000 ? numeric(w.fps) : null}, now);
		previous = {data, time: now};
	}
	async function sample() {
		if (!panel.isConnected || !panel.open) { clearInterval(timer); return; }
		if (busy) return;
		if (document.hidden || window.websocket?.readyState !== 1) { reset('Paused'); return; }
		const instance = Number(window.currentHyperHdrInstance);
		if (historyInstance !== undefined && historyInstance !== instance) {
			clearHistory();
			reset('Switching instance');
		}
		busy = true;
		try {
			const request = stripToggle.checked ? {instance, poll:'strips'} : {instance};
			const response = await sendAsyncToHyperhdr('current-state', 'ambilight', request, ++tan);
			if (!panel.isConnected || !panel.open || document.hidden || instance !== Number(window.currentHyperHdrInstance)) return;
			if (response?.success && response.info?.instance === instance) render(response.info);
			else reset('Diagnostics unavailable');
		} catch { reset('Disconnected'); }
		finally { busy = false; }
	}
	panel.addEventListener('toggle', () => {
		clearInterval(timer);
		reset(panel.open ? 'Connecting…' : 'Live when expanded');
		if (panel.open) { sample(); timer = setInterval(sample, 1000); }
	});
})();
