#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <sys/stat.h>
#include "router.h"

static void text(Response *r, int status, const char *body) {
    r->status = status;
    r->content_type = "text/plain; charset=utf-8";
    r->body = body;
    r->body_length = strlen(body);
}

static const char *content_type_for(const char *path) {
    const char *dot = strrchr(path, '.');
    if (!dot) return "application/octet-stream";
    if (strcmp(dot, ".html") == 0) return "text/html; charset=utf-8";
    if (strcmp(dot, ".css") == 0)  return "text/css";
    if (strcmp(dot, ".js") == 0)   return "text/javascript";
    if (strcmp(dot, ".json") == 0) return "application/json";
    if (strcmp(dot, ".txt") == 0)  return "text/plain; charset=utf-8";
    if (strcmp(dot, ".png") == 0)  return "image/png";
    if (strcmp(dot, ".svg") == 0)  return "image/svg+xml";
    return "application/octet-stream";
}

/* Serves static_dir/<rest of path>. The resolved path has to start with the
 * resolved static_dir, which is what stops "../" from leaving the directory. */
static void serve_file(const Request *req, Response *r, char *scratch, size_t scratch_size,
                       const char *static_dir) {
    if (!static_dir) {
        text(r, 404, "No static directory configured\n");
        return;
    }

    char root[PATH_MAX];
    if (!realpath(static_dir, root)) {
        text(r, 500, "Static directory is not readable\n");
        return;
    }

    char joined[PATH_MAX];
    const char *rel = req->path + strlen("/static/");
    if (snprintf(joined, sizeof joined, "%s/%s", root, rel) >= (int)sizeof joined) {
        text(r, 404, "Not found\n");
        return;
    }

    char resolved[PATH_MAX];
    if (!realpath(joined, resolved)) {
        text(r, 404, "Not found\n");
        return;
    }
    size_t root_len = strlen(root);
    if (strncmp(resolved, root, root_len) != 0 ||
        (resolved[root_len] != '/' && resolved[root_len] != '\0')) {
        text(r, 403, "Forbidden\n");
        return;
    }

    struct stat st;
    if (stat(resolved, &st) != 0 || !S_ISREG(st.st_mode)) {
        text(r, 404, "Not found\n");
        return;
    }
    if ((size_t)st.st_size > scratch_size) {
        text(r, 500, "File is larger than the response buffer\n");
        return;
    }

    FILE *fp = fopen(resolved, "rb");
    if (!fp) {
        text(r, 404, "Not found\n");
        return;
    }
    size_t n = fread(scratch, 1, scratch_size, fp);
    fclose(fp);

    r->status = 200;
    r->content_type = content_type_for(resolved);
    r->body = scratch;
    r->body_length = n;
}

void route(const Request *req, Response *r, char *scratch, size_t scratch_size,
           const char *static_dir) {
    memset(r, 0, sizeof(*r));
    int is_get = strcmp(req->method, "GET") == 0 || strcmp(req->method, "HEAD") == 0;

    if (strcmp(req->path, "/") == 0) {
        if (!is_get) { text(r, 405, "Method not allowed\n"); r->allow = "GET, HEAD"; return; }
        text(r, 200, "SparHTTP is up\n");
        return;
    }

    if (strcmp(req->path, "/health") == 0) {
        if (!is_get) { text(r, 405, "Method not allowed\n"); r->allow = "GET, HEAD"; return; }
        r->status = 200;
        r->content_type = "application/json";
        r->body = "{\"status\":\"ok\"}";
        r->body_length = strlen(r->body);
        return;
    }

    if (strcmp(req->path, "/echo") == 0) {
        if (strcmp(req->method, "POST") != 0) {
            text(r, 405, "Method not allowed\n"); r->allow = "POST"; return;
        }
        if (req->body_length > scratch_size) { text(r, 413, "Body too large\n"); return; }
        memcpy(scratch, req->body, req->body_length);
        const char *ct = header_value(req, "Content-Type");
        r->status = 200;
        r->content_type = ct ? ct : "application/octet-stream";
        r->body = scratch;
        r->body_length = req->body_length;
        return;
    }

    if (strncmp(req->path, "/static/", 8) == 0) {
        if (!is_get) { text(r, 405, "Method not allowed\n"); r->allow = "GET, HEAD"; return; }
        serve_file(req, r, scratch, scratch_size, static_dir);
        return;
    }

    text(r, 404, "Not found\n");
}
