#pragma once
// Host-only sensor double. The actual Arduino build uses Adafruit's library.
static const int DHT11 = 11;
class DHT {
public:
    static float humidity;
    static float temperature;
    static int reads;
    DHT(int, int) {}
    void begin() {}
    float readHumidity(bool force) { if (force) ++reads; return humidity; }
    float readTemperature() { return temperature; }
};
