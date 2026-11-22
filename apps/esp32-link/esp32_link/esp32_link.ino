// ESP32-S3 UART0 → 板载 USB 转串口芯片 → Linux /dev/ttyACM0。
// 每2秒读取 DHT11，并用一行 JSON 上报；仍支持 PING/PONG。
#include <DHT.h>
#include <math.h>

DHT sensor(10, DHT11);
uint32_t lastSample = 0;
uint32_t sampleSequence = 0;
char command[16];
size_t used = 0;
bool overflow = false;

void setup() {
  // 当前连接的是 USB 转串口口，所以使用 UART0（Serial0）。
  Serial0.begin(115200);
  sensor.begin();
  Serial0.println("ESP32-LINK READY");
}

void loop() {
  while (Serial0.available()) {
    char c = Serial0.read();
    if (c == '\r') continue;
    if (c == '\n') {
      // 换行表示一条命令结束；超长命令整条拒绝，再等待下一条。
      command[used] = '\0';
      Serial0.println(!overflow && strcmp(command, "PING") == 0 ? "PONG" : "ERR");
      used = 0;
      overflow = false;
    } else if (used < sizeof(command) - 1) {
      command[used++] = c;
    } else {
      overflow = true;
    }
  }
  uint32_t now = millis();
  if (uint32_t(now - lastSample) >= 2000) {
    lastSample = now;
    ++sampleSequence;
    // force=true 发起新采样；温度随后取同一帧，避免把上次缓存当新数据。
    float humidity = sensor.readHumidity(true);
    float temperature = sensor.readTemperature();
    if (isnan(humidity) || isnan(temperature)) {
      Serial0.printf("{\"type\":\"dht11\",\"seq\":%lu,\"uptime_ms\":%lu,\"ok\":false,\"error\":\"DHT_READ_FAILED\"}\n",
                     (unsigned long)sampleSequence, (unsigned long)now);
    } else {
      Serial0.printf("{\"type\":\"dht11\",\"seq\":%lu,\"uptime_ms\":%lu,\"ok\":true,\"temperature_c\":%.1f,\"humidity_pct\":%.1f}\n",
                     (unsigned long)sampleSequence, (unsigned long)now, temperature, humidity);
    }
  }
  delay(1);
}
