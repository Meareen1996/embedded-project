#define _POSIX_C_SOURCE 200809L
#include "sample.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static double monotonic_seconds(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) abort();
    return now.tv_sec + now.tv_nsec / 1000000000.0;
}

static int counter(const char *text, uint32_t *value)
{
    char *end;
    errno = 0;
    unsigned long number = strtoul(text, &end, 10);
    if (errno || end == text || *end || number > UINT32_MAX) return 0;
    *value = (uint32_t)number;
    return 1;
}

static int measurement(const char *text, double low, double high, double *value)
{
    char *end;
    errno = 0;
    *value = strtod(text, &end);
    return !errno && end != text && !*end && isfinite(*value) && low <= *value && *value <= high;
}

void sample_set_link(struct sample_store *store, int connected, int wrong_port)
{
    store->connected = connected;
    store->wrong_port = wrong_port;
    if (!connected) store->present = 0;
}

int sample_ingest(struct sample_store *store, const char *line)
{
    char seq_text[11], uptime_text[11], temperature_text[32], humidity_text[32];
    uint32_t sequence, uptime;
    double temperature = 0, humidity = 0;
    int end = 0;
    /* ponytail: fixed ESP32 format; use a JSON library if the protocol becomes flexible. */
    int fields = sscanf(line,
        "{\"type\":\"dht11\",\"seq\":%10[0-9],\"uptime_ms\":%10[0-9],\"ok\":true,"
        "\"temperature_c\":%31[-+0-9.eE],\"humidity_pct\":%31[-+0-9.eE]}%n",
        seq_text, uptime_text, temperature_text, humidity_text, &end);
    int ok = fields == 4 && end > 0 && !line[end] &&
        measurement(temperature_text, -40, 80, &temperature) &&
        measurement(humidity_text, 0, 100, &humidity);
    if (!ok) {
        end = 0;
        fields = sscanf(line,
            "{\"type\":\"dht11\",\"seq\":%10[0-9],\"uptime_ms\":%10[0-9],"
            "\"ok\":false,\"error\":\"DHT_READ_FAILED\"}%n", seq_text, uptime_text, &end);
        if (fields != 2 || end == 0 || line[end]) return 0;
    }
    if (!counter(seq_text, &sequence) || !counter(uptime_text, &uptime)) return 0;
    if (store->present && sequence == store->sequence && uptime == store->uptime_ms) return 0;
    store->sequence = sequence;
    store->uptime_ms = uptime;
    store->ok = ok;
    store->temperature = temperature;
    store->humidity = humidity;
    store->received_at = monotonic_seconds();
    store->present = 1;
    store->good += ok;
    store->bad += !ok;
    printf("seq=%lu ok=%d\n", (unsigned long)sequence, ok);
    return 1;
}

int sample_json(const struct sample_store *store, char *output, size_t capacity)
{
    double age = store->present ? monotonic_seconds() - store->received_at : 0;
    const char *state = store->wrong_port ? "wrong_port" : !store->connected ? "offline" :
        !store->present ? "waiting" : age > 6 ? "stale" : store->ok ? "ok" : "sensor_error";
    char temperature[32] = "null", humidity[32] = "null", sequence[16] = "null", elapsed[32] = "null";
    if (store->connected && store->present && store->ok && age <= 6 && !store->wrong_port) {
        snprintf(temperature, sizeof(temperature), "%.1f", store->temperature);
        snprintf(humidity, sizeof(humidity), "%.1f", store->humidity);
    }
    if (store->present) {
        snprintf(sequence, sizeof(sequence), "%lu", (unsigned long)store->sequence);
        snprintf(elapsed, sizeof(elapsed), "%.1f", age);
    }
    int length = snprintf(output, capacity,
        "{\"state\":\"%s\",\"temperature_c\":%s,\"humidity_pct\":%s,\"seq\":%s,"
        "\"sample_age_s\":%s,\"good\":%llu,\"bad\":%llu}\n",
        state, temperature, humidity, sequence, elapsed, store->good, store->bad);
    return length < 0 || (size_t)length >= capacity ? -1 : length;
}
