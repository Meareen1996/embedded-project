#ifndef DHT11_HTTP_H
#define DHT11_HTTP_H
#include <event2/event.h>
#include <event2/http.h>
#include "sample.h"

struct evhttp *http_start(struct event_base *base, struct sample_store *store, unsigned short port);
#endif
