const config = require("../../config");
const device = require("../../services/device");

Page({
  data: Object.assign(device.presentation({ state: "connecting" }, null), {
    requesting: false,
    detail: "正在读取设备的最新采样"
  }),

  onShow() {
    this._active = true;
    this._generation = (this._generation || 0) + 1;
    this._pending = false;
    this._reading = null;
    this.setData(Object.assign(device.presentation({ state: "connecting" }, null), {
      requesting: false, detail: "正在读取设备的最新采样"
    }));
    clearInterval(this._timer);
    this.refresh();
    this._timer = setInterval(() => {
      this.updateAge();
      this.refresh();
    }, config.refreshIntervalMs);
  },

  onHide() { this.stop(); },
  onUnload() { this.stop(); },

  stop() {
    this._active = false;
    this._generation = (this._generation || 0) + 1;
    clearInterval(this._timer);
    this._timer = null;
    if (this._task) this._task.abort();
    this._task = null;
    this._pending = false;
    wx.stopPullDownRefresh();
  },

  onPullDownRefresh() { this.refresh(); },
  onRefreshTap() { this.refresh(); },

  updateAge() {
    if (!this._reading) return;
    const age = this._reading.sample_age_s === null ? null :
      this._reading.sample_age_s + Math.max(0, Date.now() - this._receivedAt) / 1000;
    this.setData(device.presentation(this._reading, age));
  },

  refresh() {
    if (!this._active || this._pending) {
      wx.stopPullDownRefresh();
      return;
    }
    this._pending = true;
    this.setData({ requesting: true });
    const generation = this._generation;
    this._task = device.fetchLatest({
      success: (reading) => {
        if (!this._active || generation !== this._generation) return;
        this._reading = reading;
        this._receivedAt = Date.now();
        this.setData({ detail: reading.state === "ok" ? "设备已连接，数据持续更新" : "等待设备恢复正常采样" });
        this.updateAge();
      },
      fail: (message) => {
        if (!this._active || generation !== this._generation) return;
        this._reading = null;
        this.setData(Object.assign(device.presentation({ state: "service_error" }, null), { detail: message }));
      },
      complete: () => {
        if (!this._active || generation !== this._generation) return;
        this._pending = false;
        this._task = null;
        this.setData({ requesting: false });
        wx.stopPullDownRefresh();
      }
    });
  }
});
