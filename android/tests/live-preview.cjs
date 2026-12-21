// Run on an ADB-forwarded, idle HyperHDR instance. Read the password privately from stdin.
const assert = require('node:assert/strict');
const {readFileSync} = require('node:fs');
const {chromium} = require('playwright-core');

(async () => {
    const password = readFileSync(0, 'utf8').trimEnd();
    if (!password) throw new Error('Missing test password');
    const origin = 'http://127.0.0.1:18094';
    const expected = process.argv[2] || 'Server ready';
    const browser = await chromium.launch({executablePath:process.env.CHROMIUM});
    try {
        for (const viewport of [{width:1280,height:800}, {width:390,height:844}]) {
            const page = await browser.newPage({viewport});
            const errors = [];
            page.on('pageerror', e => errors.push(e.name));
            page.setDefaultTimeout(15000);
            await page.route('**/*', route => route.request().url().startsWith(origin + '/') ?
                route.continue() : route.abort());
            await page.goto(origin + '/?preview=1', {waitUntil:'domcontentloaded'});
            await page.locator('#password').waitFor({state:'visible'});
            assert.equal(await page.isVisible('#live_preview_dialog'), false);
            await page.locator('#password').pressSequentially(password);
            await page.click('#btn_password');
            if (expected === '--tree') {
                await page.waitForFunction(() => {
                    const tree = document.getElementById('tree_canvas');
                    if (!window.imageStreamActive || !tree || tree.hidden) return false;
                    const data = tree.getContext('2d').getImageData(0, 75, tree.width, tree.height-125).data;
                    return data.some((n,i) => i % 4 === 0 && n > 90);
                });
                const tree = await page.locator('#tree_canvas').boundingBox();
                const video = await page.locator('#image_preview_canv').boundingBox();
                assert.ok(tree && video && tree.width > 40 && video.width > 80 &&
                    video.x + video.width <= tree.x + 2 && tree.x + tree.width <= viewport.width);
                await page.click('#tree_toggle');
                assert.equal(await page.isVisible('#tree_canvas'), false);
                await page.click('#tree_toggle');
                assert.equal(await page.isVisible('#tree_canvas'), true);
            } else {
                await page.waitForFunction(text => window.imageStreamActive &&
                    document.getElementById('leds_rates')?.textContent.includes(text), expected);
            }
            const box = await page.locator('#live_preview_dialog').boundingBox();
            assert.ok(box && box.x >= 0 && box.y >= 0 && box.x + box.width <= viewport.width &&
                box.y + box.height <= viewport.height);
            assert.deepEqual(errors, []);
            console.log(viewport.width, 'px • sign-in, preview and bounds passed', expected);
            await page.close();
        }
    } finally {
        await browser.close();
    }
})().catch(e => {
    // Avoid printing the contents of credential-related Playwright calls.
    console.error('Preview test failed', e.name);
    process.exitCode = 1;
});
