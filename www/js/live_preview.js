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
	var lastFeedFrame = Date.now();
	var feedTimer, pendingImage;
	const stage = document.getElementById('leds_stage');

	let probe, videoReady = false;

	function outputStage() {
		return stage.value === 'output' || stage.value === 'white';
	}

	function configureStage(device = window.serverConfig?.device) {
		const rgbw = device?.type === 'wled' && device.useDdp && device.ddp16bit && device.enable_ice_rgbw;
		stage.hidden = false;
		stage.classList.add('d-inline-block');
		for (const option of stage.options) {
			if (option.value === 'output' || option.value === 'white')
				option.hidden = option.disabled = !rgbw;
		}
		if (!rgbw && outputStage()) {
			stage.value = 'input';
			if (modalOpened && window.ledStreamActive) startColors();
		}
	}

	function startColors() {
		ledsCanvasNodeCtx.clear();
		probe = null;
		ledsCanvasNodeCtx.canvas.style.cursor = stage.value === 'sampling' ? 'crosshair' : '';
		requestLedColorsStart(outputStage(), stage.value === 'sampling');
	}

	stage.addEventListener('change', function() {
		if (modalOpened && window.ledStreamActive) startColors();
	});
	var toggleLedsNum = false;

	CanvasRenderingContext2D.prototype.clear = function(){
		this.clearRect(0, 0, this.canvas.width, this.canvas.height)
	};

	function create2dPaths(){
		twoDPaths = [];
		for(var idx=0; idx<leds.length; idx++)
		{
			var led = leds[idx];
			twoDPaths.push( build2DPath(led.hmin * canvas_width, led.vmin * canvas_height, (led.hmax-led.hmin) * canvas_width, (led.vmax-led.vmin) * canvas_height, 5) );
		}
	};
	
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
		const compact = $('#live_preview_dialog').outerWidth() < (stage.hidden ? 550 : 680);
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

		if(getStorage('ledsim_width') != null)
		{
			ledsim_width = getStorage('ledsim_width');
			ledsim_height = getStorage('ledsim_height');
		}

		dialog = $("#live_preview_dialog").dialog({
			uiLibrary: 'bootstrap5',
			resizable: true,
			modal: false,
			minWidth: 330,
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
				stopFeed();
				requestLedColorsStop();
				requestLedImageStop();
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
	
	$(window.hyperhdr).one("ready",function(){
		getReady();		
	});

	// Boxes enclose the retained samples, including sparse and cone-trimmed regions.
	function drawSampling(map, colors) {
		const ctx = ledsCanvasNodeCtx;
		ctx.clear();
		ctx.save();
		ctx.font = '12px monospace';
		ctx.textAlign = 'left';
		const label = (line, y) => {
			const width = Math.min(canvas_width - 12, ctx.measureText(line).width + 16);
			ctx.fillStyle = 'rgba(8,15,24,.88)';
			ctx.fillRect(6, y, width, 21);
			ctx.fillStyle = '#fff';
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
		const x = probe?.x * map.width, y = probe?.y * map.height;
		let selected = -1, best = Infinity;
		ctx.strokeStyle = 'rgba(255,255,255,.5)';
		map.boxes.forEach((box, i) => {
			if (!box) return;
			const [bx, by, w, h] = box;
			ctx.strokeRect(bx * sx, by * sy, w * sx, h * sy);
			if (x >= bx && x < bx + w && y >= by && y < by + h) {
				const distance = (x - bx - w / 2) ** 2 + (y - by - h / 2) ** 2;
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
				ctx.fillRect(bx * sx, by * sy, w * sx, h * sy);
				ctx.strokeRect(bx * sx, by * sy, w * sx, h * sy);
			});
		}
		const base = probe?.y < .5 ? canvas_height - 72 : 6;
		label(map.unicolor ? 'Whole frame' : 'Crop (px)  T ' + top + '  B ' + bottom + '  L ' + left + '  R ' + right, base);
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

	function printLedsToCanvas(colors)
	{
		if(!window.ledStreamActive)
			return;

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
				ledsCanvasNodeCtx.fillText(((led.name) ? led.name : idx), (led.hmin * canvas_width) + ( ((led.hmax-led.hmin) * canvas_width) / 2), 3 + (led.vmin * canvas_height) + ( ((led.vmax-led.vmin) * canvas_height) / 2));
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

	$("#btn_open_ledsim").off().on("click", function(event) {
		
		if (dialog == null ||typeof dialog === 'undefined')
			getReady();
		
		if (window.innerWidth < 740)
		{
			$("#live_preview_dialog").width(330);
			$("#live_preview_dialog").height(320);
			
			$("#live_preview_dialog").css('top', '10px');
			$("#live_preview_dialog").css('left', '20px');			
		}
		else
		{
			var t = parseInt($('#live_preview_dialog').css('top'), 10);
			var l = parseFloat($('#live_preview_dialog').css('left'), 20);
			if ( !isNaN(t) && (t < 10 || t + 25 > window.innerHeight))
				$("#live_preview_dialog").css('top', '10px');
			if ( !isNaN(l) && (l < 20 || l + 50 > window.innerWidth))
				$("#live_preview_dialog").css('left', '20px');
		}
		$("#live_preview_dialog").css('position', 'fixed');
		
		takeCareButton();
		
		dialog.open();
		
		updateLedLayout();
	});

	function updateLedLayout()
	{
		canvas_height = $('#live_preview_dialog').outerHeight()-$('[data-role=footer]').outerHeight()-$('[data-role=header]').outerHeight()-20;
		canvas_width = $('#live_preview_dialog').outerWidth()-20;

		$('#leds_canvas').html("");
		var leds_html = '<canvas id="image_preview_canv" width="'+canvas_width+'" height="'+canvas_height+'"  style="position: absolute; left: 0; top: 0; z-index: 99998;"></canvas>';
		leds_html += '<canvas id="leds_preview_canv" width="'+canvas_width+'" height="'+canvas_height+'"  style="position: absolute; left: 0; top: 0; z-index: 99999;"></canvas>';

		$('#leds_canvas').html(leds_html);

		imageCanvasNodeCtx = document.getElementById("image_preview_canv").getContext("2d");
		ledsCanvasNodeCtx = document.getElementById("leds_preview_canv").getContext("2d");
		ledsCanvasNodeCtx.strokeStyle = "rgb(80,80,80)";
		const overlay = ledsCanvasNodeCtx.canvas;
		overlay.style.cursor = stage.value === 'sampling' ? 'crosshair' : '';
		overlay.onpointerdown = overlay.onpointermove = e => {
			if (stage.value === 'sampling' && window.ledStreamActive)
				probe = {x: e.offsetX / overlay.clientWidth, y: e.offsetY / overlay.clientHeight};
		};
		overlay.onpointerleave = e => { if (e.pointerType === 'mouse') probe = null; };
		create2dPaths();
		if (stage.value === "input") printLedsToCanvas();
		resetImage();
	};


	function stopFeed() {
		clearInterval(feedTimer);
		if (pendingImage) {
			URL.revokeObjectURL(pendingImage.src);
			pendingImage.onload = pendingImage.onerror = null;
			pendingImage = null;
		}
	}

	function feedWatcher() {
		clearInterval(feedTimer);
		feedTimer = setInterval(function() {
			if (!window.imageStreamActive || !modalOpened) return stopFeed();
			if (Date.now() - lastFeedFrame > 2000) resetImage();
		}, 2000);
	}

	$(window.hyperhdr).on("cmd-image-stream-frame", function(event) {
		if (!modalOpened) return requestLedImageStop();
		if (!window.imageStreamActive || pendingImage) return;

		// Bound decoding to one frame and release each blob on every exit path.
		const image = pendingImage = new Image();
		const url = URL.createObjectURL(event.response);
		image.onload = image.onerror = function(e) {
			URL.revokeObjectURL(url);
			pendingImage = null;
			if (e.type !== 'load' || !modalOpened || !window.imageStreamActive) return;
			lastFeedFrame = Date.now();
			imageCanvasNodeCtx.drawImage(image, 0, 0, canvas_width, canvas_height);
			videoReady = true;
		};
		image.src = url;
	});

	$(window.hyperhdr).on("cmd-ledcolors-ledstream-update",function(event){
		if (!modalOpened)
		{
			requestLedColorsStop();
		}
		else
		{
			const result = event.response.result;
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
			printLedsToCanvas(colors);
		}
	});

	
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
