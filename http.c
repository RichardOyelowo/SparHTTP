#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include "http.h"

static const char *find_header_end(const char *buffer, size_t length) {
    for (size_t i = 3; i < length; i++) {
        if (buffer[i - 3] == '\r' && buffer[i - 2] == '\n' &&
            buffer[i - 1] == '\r' && buffer[i] == '\n')
            return buffer + i + 1;
    }
    return NULL;
}

/* Content-Length is scanned from the raw bytes here, before parsing, so the
 * read loop knows when the body is complete. */
static long raw_content_length(const char *buffer, size_t header_bytes) {
    const char *p = buffer;
    const char *end = buffer + header_bytes;
    while (p < end) {
        const char *eol = memchr(p, '\n', (size_t)(end - p));
        if (!eol)
            break;
        if (strncasecmp(p, "Content-Length:", 15) == 0) {
            char *stop;
            long n = strtol(p + 15, &stop, 10);
            return n < 0 ? -1 : n;
        }
        p = eol + 1;
    }
    return 0;
}

/* Case-insensitive substring search; strcasestr is not in POSIX. */
static int contains_icase(const char *haystack, size_t length, const char *needle) {
    size_t n = strlen(needle);
    for (size_t i = 0; i + n <= length; i++)
        if (strncasecmp(haystack + i, needle, n) == 0)
            return 1;
    return 0;
}

static int wants_continue(const char *buffer, size_t header_bytes) {
    const char *p = buffer;
    const char *end = buffer + header_bytes;
    while (p < end) {
        const char *eol = memchr(p, '\n', (size_t)(end - p));
        if (!eol)
            break;
        if (strncasecmp(p, "Expect:", 7) == 0 &&
            contains_icase(p, (size_t)(eol - p), "100-continue"))
            return 1;
        p = eol + 1;
    }
    return 0;
}

ssize_t read_request(int fd, char *buffer, size_t size) {
    size_t total = 0;
    int continued = 0;
    while (total < size - 1) {
        ssize_t n = recv(fd, buffer + total, size - 1 - total, 0);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            break;
        total += (size_t)n;
        buffer[total] = '\0';

        const char *body = find_header_end(buffer, total);
        if (body) {
            size_t header_bytes = (size_t)(body - buffer);
            long want = raw_content_length(buffer, header_bytes);
            if (want < 0)
                break;                       /* malformed, let the parser 400 it */
            if (total - header_bytes >= (size_t)want)
                break;                       /* headers and body are complete */
            /* curl and others hold the body back until told to go ahead.
             * Without this they wait a full second before sending it. */
            if (!continued && wants_continue(buffer, header_bytes)) {
                const char *go = "HTTP/1.1 100 Continue\r\n\r\n";
                send(fd, go, strlen(go), 0);
                continued = 1;
            }
        }
    }
    buffer[total] = '\0';
    return (ssize_t)total;
}

static int token_ok(const char *s) {
    for (; *s; s++)
        if (!isalnum((unsigned char)*s) && !strchr("!#$%&'*+-.^_`|~", *s))
            return 0;
    return 1;
}

ParseStatus parse_request(char *buffer, size_t length, Request *req) {
    memset(req, 0, sizeof(*req));

    const char *body = find_header_end(buffer, length);
    if (!body) {
        if (length >= MAX_REQUEST - 1)
            return PARSE_TOO_LARGE;
        return PARSE_INCOMPLETE;
    }

    char *line = buffer;
    char *eol = strstr(line, "\r\n");
    *eol = '\0';

    /* request line: METHOD SP PATH SP VERSION */
    char *sp1 = strchr(line, ' ');
    if (!sp1)
        return PARSE_BAD_REQUEST;
    char *sp2 = strchr(sp1 + 1, ' ');
    if (!sp2 || strchr(sp2 + 1, ' '))
        return PARSE_BAD_REQUEST;

    size_t method_len = (size_t)(sp1 - line);
    size_t path_len = (size_t)(sp2 - sp1 - 1);
    size_t version_len = strlen(sp2 + 1);
    if (method_len == 0 || method_len >= MAX_METHOD ||
        path_len == 0 || path_len >= MAX_PATH ||
        version_len >= MAX_VERSION)
        return PARSE_BAD_REQUEST;

    memcpy(req->method, line, method_len);
    memcpy(req->path, sp1 + 1, path_len);
    memcpy(req->version, sp2 + 1, version_len);

    if (!token_ok(req->method) || req->path[0] != '/' ||
        strncmp(req->version, "HTTP/1.", 7) != 0)
        return PARSE_BAD_REQUEST;

    /* headers: NAME ":" OWS VALUE, one per line, up to the blank line */
    line = eol + 2;
    while (line < body - 2) {
        eol = strstr(line, "\r\n");
        *eol = '\0';

        if (req->header_count >= MAX_HEADERS)
            return PARSE_TOO_LARGE;

        char *colon = strchr(line, ':');
        if (!colon || colon == line)
            return PARSE_BAD_REQUEST;
        *colon = '\0';
        if (!token_ok(line))
            return PARSE_BAD_REQUEST;

        char *value = colon + 1;
        while (*value == ' ' || *value == '\t')
            value++;
        char *vend = value + strlen(value);
        while (vend > value && (vend[-1] == ' ' || vend[-1] == '\t'))
            *--vend = '\0';

        if (strlen(line) >= MAX_HEADER_NAME || strlen(value) >= MAX_HEADER_VALUE)
            return PARSE_TOO_LARGE;

        Header *h = &req->headers[req->header_count++];
        strcpy(h->name, line);
        strcpy(h->value, value);
        line = eol + 2;
    }

    const char *cl = header_value(req, "Content-Length");
    size_t body_available = length - (size_t)(body - buffer);
    if (cl) {
        char *stop;
        long want = strtol(cl, &stop, 10);
        if (*stop != '\0' || want < 0)
            return PARSE_BAD_REQUEST;
        if ((size_t)want > MAX_BODY)
            return PARSE_TOO_LARGE;
        if (body_available < (size_t)want)
            return PARSE_INCOMPLETE;
        req->body_length = (size_t)want;
    } else {
        req->body_length = 0;
    }
    req->body = body;
    return PARSE_OK;
}

const char *header_value(const Request *req, const char *name) {
    for (int i = 0; i < req->header_count; i++)
        if (strcasecmp(req->headers[i].name, name) == 0)
            return req->headers[i].value;
    return NULL;
}

const char *status_text(int status) {
    switch (status) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 413: return "Payload Too Large";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    default:  return "Unknown";
    }
}

int serialize_response(const Response *r, char *out, size_t size) {
    int n = snprintf(out, size,
        "HTTP/1.1 %d %s\r\n"
        "Server: SparHTTP\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n"
        "%s%s%s"
        "\r\n",
        r->status, status_text(r->status),
        r->content_type ? r->content_type : "text/plain; charset=utf-8",
        r->body_length,
        r->allow ? "Allow: " : "", r->allow ? r->allow : "", r->allow ? "\r\n" : "");
    if (n < 0 || (size_t)n >= size)
        return -1;
    if (r->body_length > size - (size_t)n)
        return -1;
    memcpy(out + n, r->body, r->body_length);
    return n + (int)r->body_length;
}
