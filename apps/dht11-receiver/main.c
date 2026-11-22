#include "http.h"
#include "serial.h"
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

static void stop_service(evutil_socket_t signal_number, short events, void *argument)
{
    (void)signal_number;
    (void)events;
    event_base_loopbreak(argument);
}

int main(int argc, char **argv)
{
    if (argc > 3) { fprintf(stderr, "Usage: %s [/dev/ttyACM0] [8088]\n", argv[0]); return 1; }
    const char *device = argc > 1 ? argv[1] : "/dev/ttyACM0";
    unsigned long port = 8088;
    if (argc > 2) {
        char *end;
        errno = 0;
        port = strtoul(argv[2], &end, 10);
        if (errno || end == argv[2] || *end || port == 0 || port > 65535) {
            fprintf(stderr, "Invalid HTTP port\n"); return 1;
        }
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) { perror("SIGPIPE"); return 1; }
    struct sample_store latest = {0};
    struct event_base *base = event_base_new();
    if (!base) return 1;
    struct evhttp *server = http_start(base, &latest, (unsigned short)port);
    if (!server) { fprintf(stderr, "Cannot bind local HTTP service\n"); event_base_free(base); return 1; }
    struct serial_reader serial;
    struct event *interrupt = evsignal_new(base, SIGINT, stop_service, base);
    struct event *terminate = evsignal_new(base, SIGTERM, stop_service, base);
    int result = 1;
    if (!interrupt || !terminate || event_add(interrupt, NULL) == -1 || event_add(terminate, NULL) == -1)
        goto cleanup;
    if (serial_start(&serial, base, &latest, device) == -1) goto cleanup;
    fprintf(stderr, "C collector listening on http://127.0.0.1:%lu/data\n", port);
    result = event_base_dispatch(base) == -1 ? 1 : 0;
    serial_stop(&serial);
cleanup:
    if (interrupt) event_free(interrupt);
    if (terminate) event_free(terminate);
    evhttp_free(server);
    event_base_free(base);
    return result;
}
