// 学习版：DHT11 → ESP32 → USB转串口 → Linux。
// 接线：模块3V3→3V3，GND→GND，DATA→IO10，NC不接。
#include <DHT.h>
#include <math.h>

DHT sensor(10, DHT11);  // 使用IO10上的DHT11。
uint32_t sequence = 0; // 给每一次采样编号。

void setup() {
  Serial0.begin(115200); // 启动连接USB转串口芯片的UART0。
  sensor.begin();       // 准备与DHT11通信。
}

void loop() {
  delay(2000); // 这一版每轮等待2秒，先只学习采样和上报。

  float humidity = sensor.readHumidity(true); // true：发起一次新测量。
  float temperature = sensor.readTemperature(); // 取同一帧中的温度。
  ++sequence;

  if (isnan(humidity) || isnan(temperature)) {
    Serial0.printf("{\"type\":\"dht11\",\"seq\":%lu,\"uptime_ms\":%lu,\"ok\":false,\"error\":\"DHT_READ_FAILED\"}\n",
                   (unsigned long)sequence, (unsigned long)millis());
  } else {
    Serial0.printf("{\"type\":\"dht11\",\"seq\":%lu,\"uptime_ms\":%lu,\"ok\":true,\"temperature_c\":%.1f,\"humidity_pct\":%.1f}\n",
                   (unsigned long)sequence, (unsigned long)millis(), temperature, humidity);
  }
}
