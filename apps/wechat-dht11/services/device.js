const config = require("../config");

const statusLabels = {
  ok: "采集正常",
  waiting: "等待传感器数据",
  offline: "串口未连接",
  wrong_port: "USB接口不匹配",
  stale: "采样已超时",
  sensor_error: "传感器读取失败",
  connecting: "正在连接设备",
  service_error: "采集服务未连接"
};

function uint32(value) {
  return Number.isInteger(value) && value >= 0 && value <= 0xffffffff;
}

function parseReading(body) {
  const states = ["ok", "waiting", "offline", "wrong_port", "stale", "sensor_error"];
  if (!body || typeof body !== "object" || states.indexOf(body.state) < 0 ||
      !Number.isSafeInteger(body.good) || body.good < 0 ||
      !Number.isSafeInteger(body.bad) || body.bad < 0 ||
      !(body.seq === null || uint32(body.seq)) ||
      !(body.sample_age_s === null || (Number.isFinite(body.sample_age_s) && body.sample_age_s >= 0))) {
    throw new Error("接口数据格式不正确");
  }
  if (body.state === "ok" &&
      (!uint32(body.seq) || !Number.isFinite(body.sample_age_s) ||
       !Number.isFinite(body.temperature_c) || body.temperature_c < -40 || body.temperature_c > 80 ||
       !Number.isFinite(body.humidity_pct) || body.humidity_pct < 0 || body.humidity_pct > 100)) {
    throw new Error("温湿度数据无效");
  }
  return body;
}

function fetchLatest(handlers) {
  return wx.request({
    url: config.apiBaseUrl + "/data",
    method: "GET",
    timeout: config.requestTimeoutMs,
    dataType: "json",
    success(response) {
      if (response.statusCode !== 200) {
        handlers.fail("服务响应异常（" + response.statusCode + "）");
        return;
      }
      try {
        const reading = parseReading(response.data);
        handlers.success(reading);
      } catch (error) {
        handlers.fail(error.message);
      }
    },
    fail() { handlers.fail("连接失败，正在自动重试"); },
    complete() { handlers.complete(); }
  });
}

function presentation(reading, age) {
  const state = reading.state === "ok" && age > config.staleAfterSeconds ? "stale" : reading.state;
  const valid = state === "ok";
  return {
    status: state,
    statusText: statusLabels[state] || statusLabels.service_error,
    temperatureText: valid ? reading.temperature_c.toFixed(1) : "—",
    humidityText: valid ? reading.humidity_pct.toFixed(1) : "—",
    humidityWidth: valid ? reading.humidity_pct : 0,
    sequenceText: reading.seq === null || reading.seq === undefined ? "—" : String(reading.seq),
    ageText: Number.isFinite(age) ? age.toFixed(1) + " 秒前" : "等待上报",
    good: reading.good || 0,
    bad: reading.bad || 0
  };
}

module.exports = { fetchLatest, parseReading, presentation };
