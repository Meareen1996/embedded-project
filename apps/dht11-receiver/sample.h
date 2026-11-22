#ifndef DHT11_SAMPLE_H
#define DHT11_SAMPLE_H
#include <stddef.h>
#include <stdint.h>

/* Only the event-loop thread accesses this state: no cross-thread writes. */
struct sample_store {
    int connected, wrong_port, present, ok;
    uint32_t sequence, uptime_ms;
    double temperature, humidity, received_at;
    unsigned long long good, bad;
};

void sample_set_link(struct sample_store *store, int connected, int wrong_port);
int sample_ingest(struct sample_store *store, const char *line);
int sample_json(const struct sample_store *store, char *output, size_t capacity);
#endif
