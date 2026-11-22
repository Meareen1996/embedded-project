// 开发者工具在Mac上运行。ADB把Mac的18088端口转发到Linux板的8088。
// 手机里的127.0.0.1是手机自己，真机阶段必须替换为手机可访问的服务地址。
module.exports = {
  apiBaseUrl: "http://127.0.0.1:18088",
  refreshIntervalMs: 1000,
  requestTimeoutMs: 3000,
  staleAfterSeconds: 6
};
