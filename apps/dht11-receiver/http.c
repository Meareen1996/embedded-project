#include "http.h"
#include <event2/buffer.h>
#include <string.h>

static void answer_request(struct evhttp_request *request, void *argument)
{
    const struct sample_store *store = argument;
    if (strcmp(evhttp_request_get_uri(request), "/data") != 0) {
        evhttp_send_error(request, HTTP_NOTFOUND, "Not Found");
        return;
    }
    char json[512];
    int length = sample_json(store, json, sizeof(json));
    struct evbuffer *body = evbuffer_new();
    if (length < 0 || !body) {
        if (body) evbuffer_free(body);
        evhttp_send_error(request, HTTP_INTERNAL, "Internal Server Error");
        return;
    }
    struct evkeyvalq *headers = evhttp_request_get_output_headers(request);
    if (evhttp_add_header(headers, "Content-Type", "application/json; charset=utf-8") != 0 ||
        evhttp_add_header(headers, "Cache-Control", "no-store") != 0 ||
        evhttp_add_header(headers, "Connection", "close") != 0 ||
        evbuffer_add(body, json, (size_t)length) != 0) {
        evbuffer_free(body);
        evhttp_send_error(request, HTTP_INTERNAL, "Internal Server Error");
        return;
    }
    evhttp_send_reply(request, HTTP_OK, "OK", body);
    evbuffer_free(body);
}

struct evhttp *http_start(struct event_base *base, struct sample_store *store, unsigned short port)
{
    struct evhttp *server = evhttp_new(base);
    if (!server) return NULL;
    evhttp_set_timeout(server, 3);
    evhttp_set_max_headers_size(server, 4096);
    evhttp_set_max_body_size(server, 1024);
    evhttp_set_allowed_methods(server, EVHTTP_REQ_GET);
    evhttp_set_gencb(server, answer_request, store);
    if (evhttp_bind_socket(server, "127.0.0.1", port) == -1) {
        evhttp_free(server);
        return NULL;
    }
    return server;
}
