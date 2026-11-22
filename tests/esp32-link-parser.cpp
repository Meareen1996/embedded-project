// Host check for the actual firmware parser; no ESP32 or serial port needed.
// Run: c++ -std=c++11 -I tests/stubs tests/esp32-link-parser.cpp -o /tmp/esp32-parser-test && /tmp/esp32-parser-test
#include <cassert>
#include <cstddef>
#include <cstring>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <limits>
#include <iostream>
#include <string>
#include <vector>

struct FakeSerial {
    std::string input;
    std::vector<std::string> output;
    void begin(int) {}
    bool available() const { return !input.empty(); }
    int read() {
        char value = input.front();
        input.erase(0, 1);
        return value;
    }
    void println(const char* line) { output.emplace_back(line); }
    void printf(const char* format, ...) {
        char line[512];
        va_list args;
        va_start(args, format);
        vsnprintf(line, sizeof(line), format, args);
        va_end(args);
        output.emplace_back(line);
    }
} Serial0;
void delay(int) {}
uint32_t testTime = 0;
uint32_t millis() { return testTime; }

#include "../apps/esp32-link/esp32_link/esp32_link.ino"
float DHT::humidity = 48.0f;
float DHT::temperature = 25.0f;
int DHT::reads = 0;

int main() {
    setup();
    Serial0.output.clear();
    Serial0.input = "PI";
    loop();
    assert(Serial0.output.empty());
    Serial0.input = "NG\r\nBAD\n" + std::string(20, 'X') + "\nPING\n";
    loop();
    assert((Serial0.output == std::vector<std::string>{"PONG", "ERR", "ERR", "PONG"}));
    testTime = 2000;
    loop();
    assert(DHT::reads == 1);
    assert(Serial0.output.back().find("\"ok\":true") != std::string::npos);
    testTime = 3999;
    loop();
    assert(DHT::reads == 1);
    DHT::humidity = std::numeric_limits<float>::quiet_NaN();
    testTime = 4000;
    loop();
    assert(DHT::reads == 2);
    assert(Serial0.output.back().find("\"ok\":false") != std::string::npos);
    assert(Serial0.output.back().find("temperature_c") == std::string::npos);
    std::cout << "PASS: command framing, recovery, 2s sampling and explicit sensor failure\n";
}
