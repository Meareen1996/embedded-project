#ifndef DHT11_SERIAL_H
#define DHT11_SERIAL_H
#include <event2/event.h>
#include <termios.h>
#include "sample.h"

struct serial_reader {
    struct event_base *base;
    struct event *input, *retry;
    struct sample_store *store;
    const char *path;
    int fd, dropping;
    struct termios saved;
    char line[513];
    size_t used;
};

int serial_start(struct serial_reader *reader, struct event_base *base,
                 struct sample_store *store, const char *path);
void serial_stop(struct serial_reader *reader);
#endif
