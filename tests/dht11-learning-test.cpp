// Check the actual learning sketch's sampling and output, without hardware.
#include <cassert>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <iostream>
#include <limits>
#include <string>

uint32_t clockMs = 0;
uint32_t millis() { return clockMs; }
void delay(int ms) { clockMs += ms; }
struct {
    std::string line;
    void begin(int baud) { assert(baud == 115200); }
    void printf(const char* format, ...) {
        char buffer[512];
        va_list args;
        va_start(args, format);
        vsnprintf(buffer, sizeof(buffer), format, args);
        va_end(args);
        line = buffer;
    }
} Serial0;

#include "../examples/dht11-learning/01_esp32/01_esp32.ino"
float DHT::humidity = 43.3f;
float DHT::temperature = 27.4f;
int DHT::reads = 0;

int main() {
    setup();
    loop();
    assert(clockMs == 2000 && DHT::reads == 1);
    assert(Serial0.line.find("\"ok\":true") != std::string::npos);
    std::cout << Serial0.line;
    DHT::humidity = std::numeric_limits<float>::quiet_NaN();
    loop();
    assert(clockMs == 4000 && DHT::reads == 2);
    assert(Serial0.line.find("\"ok\":false") != std::string::npos);
    assert(Serial0.line.find("temperature_c") == std::string::npos);
    std::cout << Serial0.line;
}
