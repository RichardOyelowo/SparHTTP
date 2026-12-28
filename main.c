#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "http.h"
#include "router.h"
#include "server.h"

#define DEFAULT_PORT 8080
#define SCRATCH_SIZE (1 << 20)   /* 1 MiB, the largest static file served */

static volatile sig_atomic_t running = 1;

static void on_signal(int sig) {
    (void)sig;
    running = 0;
}

static void send_all(int fd, const char *data, size_t length) {
    while (length > 0) {
        ssize_t n = send(fd, data, length, 0);
        if (n <= 0)
            return;
        data += (size_t)n;
        length -= (size_t)n;
    }
}

static void respond(int fd, const Response *response, char *out, size_t out_size, int head_only) {
    int n = serialize_response(response, out, out_size);
    if (n < 0) {
        const char *fallback = "HTTP/1.1 500 Internal Server Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        send_all(fd, fallback, strlen(fallback));
        return;
    }
    if (head_only)
        n -= (int)response->body_length;
    send_all(fd, out, (size_t)n);
}

static void handle_client(int fd, const char *static_dir, char *scratch, char *out) {
    char buffer[MAX_REQUEST];
    Request request;
    Response response;

    ssize_t got = read_request(fd, buffer, sizeof buffer);
    if (got <= 0)
        return;

    ParseStatus st = parse_request(buffer, (size_t)got, &request);
    if (st != PARSE_OK) {
        memset(&response, 0, sizeof response);
        response.status = st == PARSE_TOO_LARGE ? 431 : 400;
        response.body = st == PARSE_TOO_LARGE ? "Request too large\n" : "Bad request\n";
        response.body_length = strlen(response.body);
        respond(fd, &response, out, SCRATCH_SIZE + 4096, 0);
        fprintf(stderr, "- %d (unparseable request, %zd bytes)\n", response.status, got);
        return;
    }

    route(&request, &response, scratch, SCRATCH_SIZE, static_dir);
    respond(fd, &response, out, SCRATCH_SIZE + 4096, strcmp(request.method, "HEAD") == 0);
    fprintf(stderr, "%s %s %d %zu\n", request.method, request.path, response.status, response.body_length);
}

static void usage(const char *argv0) {
    fprintf(stderr, "usage: %s [-p port] [-d static-dir]\n", argv0);
    exit(2);
}

int main(int argc, char **argv) {
    int port = DEFAULT_PORT;
    const char *static_dir = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
            port = atoi(argv[++i]);
            if (port <= 0 || port > 65535)
                usage(argv[0]);
        } else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) {
            static_dir = argv[++i];
        } else {
            usage(argv[0]);
        }
    }

    /* A client that disconnects mid-send must not kill the process. */
    signal(SIGPIPE, SIG_IGN);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;            /* no SA_RESTART, so accept() returns EINTR */
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    /* One scratch buffer for bodies and one for the serialized response,
     * allocated once; each connection is handled fully before the next. */
    char *scratch = malloc(SCRATCH_SIZE);
    char *out = malloc(SCRATCH_SIZE + 4096);
    if (!scratch || !out) {
        fprintf(stderr, "out of memory\n");
        return 1;
    }

    int server = create_server(port);
    fprintf(stderr, "SparHTTP listening on http://127.0.0.1:%d%s%s\n", port,
            static_dir ? ", serving /static/ from " : "", static_dir ? static_dir : "");

    while (running) {
        int client = accept_client(server);
        if (client < 0)
            continue;
        handle_client(client, static_dir, scratch, out);
        close(client);
    }

    close(server);
    free(scratch);
    free(out);
    fprintf(stderr, "SparHTTP stopped\n");
    return 0;
}
