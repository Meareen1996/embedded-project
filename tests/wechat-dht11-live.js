// Optional simulator integration check. Dependencies stay in ignored build/.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const automator = require("../build/wechat-tools/node_modules/miniprogram-automator");
const root = path.resolve(__dirname, "..");

(async () => {
  let mini;
  try {
    mini = await automator.connect({ wsEndpoint: "ws://127.0.0.1:9431" });
  } catch (_) {
    mini = await automator.launch({
      cliPath: "/Applications/wechatwebdevtools.app/Contents/MacOS/cli",
      projectPath: path.join(root, "apps/wechat-dht11"),
      trustProject: true,
      timeout: 30000
    });
  }
  try {
    const page = await mini.currentPage();
    assert.equal(page.path, "pages/index/index");
    const readings = [];
    for (let i = 0; i < 3; ++i) {
      const deadline = Date.now() + 6000;
      let data;
      do {
        data = await page.data();
        if (data.status === "ok" && (!i || Number(data.sequenceText) > Number(readings[i - 1].sequenceText))) break;
        await new Promise(resolve => setTimeout(resolve, 200));
      } while (Date.now() < deadline);
      assert.equal(data.status, "ok");
      if (i) assert(Number(data.sequenceText) > Number(readings[i - 1].sequenceText));
      assert(Number.isFinite(Number(data.temperatureText)));
      assert(Number.isFinite(Number(data.humidityText)));
      readings.push(data);
    }
    const values = await page.$$(".metric-value");
    assert.equal(values.length, 2);
    const texts = await Promise.all(values.map(value => value.text()));
    assert(texts.every(text => /^-?\d+\.\d$/.test(text)));
    fs.mkdirSync(path.join(root, "build/wechat-dht11"), { recursive: true });
    fs.writeFileSync(path.join(root, "build/wechat-dht11/live-validation.json"), JSON.stringify({ readings, texts }, null, 2) + "\n");
    await mini.screenshot({ path: path.join(root, "build/wechat-dht11/simulator.png") });
    console.log("PASS: actual mini-program simulator displayed three advancing real sensor samples");
    console.log(JSON.stringify(readings.map(({ sequenceText, temperatureText, humidityText }) => ({ sequenceText, temperatureText, humidityText }))));
  } finally {
    // Leave the simulator running for the user.
    await mini.disconnect();
  }
})().catch(error => { console.error(error); process.exitCode = 1; });
