const assert = require("node:assert/strict");
const device = require("../apps/wechat-dht11/services/device");

const reading = {
  state: "ok", temperature_c: 24.9, humidity_pct: 49.0,
  seq: 7, sample_age_s: 0.2, good: 7, bad: 0
};
assert.equal(device.parseReading(reading), reading);
assert.throws(() => device.parseReading({ ...reading, temperature_c: "24.9" }));
assert.throws(() => device.parseReading({ ...reading, humidity_pct: 101 }));
assert.throws(() => device.parseReading({ ...reading, temperature_c: NaN }));
assert.throws(() => device.parseReading({ ...reading, state: "unknown" }));
assert.equal(device.presentation(reading, 0.2).temperatureText, "24.9");
assert.equal(device.presentation(reading, 7).status, "stale");
assert.equal(device.presentation(reading, 7).temperatureText, "—");
assert.equal(device.presentation({ ...reading, state: "sensor_error" }, 1).humidityText, "—");

let definition;
global.Page = (page) => { definition = page; };
require("../apps/wechat-dht11/pages/index/index");
const intervals = new Map();
const actualSetInterval = global.setInterval;
const actualClearInterval = global.clearInterval;
global.setInterval = (callback) => { const id = Symbol(); intervals.set(id, callback); return id; };
global.clearInterval = (id) => { intervals.delete(id); };
const requests = [];
global.wx = {
  stopPullDownRefresh() {},
  request(options) {
    const task = { abort() { options.fail(); options.complete(); } };
    requests.push(options);
    return task;
  }
};
const page = Object.assign({}, definition, {
  data: { ...definition.data },
  setData(data) { Object.assign(this.data, data); }
});
try {
  page.onShow();
  assert.equal(requests.length, 1);
  assert.equal(intervals.size, 1);
  page.refresh();
  assert.equal(requests.length, 1, "overlapping request");
  requests[0].success({ statusCode: 200, data: reading });
  requests[0].complete();
  assert.equal(page.data.temperatureText, "24.9");
  assert.equal(page.data.requesting, false);
  page._receivedAt -= 7000;
  page.updateAge();
  assert.equal(page.data.status, "stale");
  assert.equal(page.data.temperatureText, "—");
  page.refresh();
  requests[1].fail();
  requests[1].complete();
  assert.equal(page.data.status, "service_error");
  assert.equal(page.data.humidityText, "—");
  page.refresh();
  const old = requests[2];
  page.onHide();
  assert.equal(intervals.size, 0);
  page.onShow();
  const current = requests[3];
  old.success({ statusCode: 200, data: reading });
  old.complete();
  assert.equal(page.data.status, "connecting", "late response changed new page");
  assert.equal(page.data.requesting, true);
  current.success({ statusCode: 200, data: { ...reading, state: "sensor_error", temperature_c: null, humidity_pct: null } });
  current.complete();
  assert.equal(page.data.status, "sensor_error");
  assert.equal(page.data.temperatureText, "—");
  page.refresh();
  requests[4].success({ statusCode: 500 });
  requests[4].complete();
  assert.equal(page.data.status, "service_error");
  page.refresh();
  requests[5].success({ statusCode: 200, data: {} });
  requests[5].complete();
  assert.equal(page.data.status, "service_error");
  page.onUnload();
  assert.equal(intervals.size, 0);
} finally {
  global.setInterval = actualSetInterval;
  global.clearInterval = actualClearInterval;
}
console.log("PASS: payload validation, display states, freshness, non-overlapping requests, page lifecycle and late-response cancellation");
