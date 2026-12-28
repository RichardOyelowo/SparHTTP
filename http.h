#ifndef HTTP_H
#define HTTP_H

#include <stddef.h>
#include <sys/types.h>

#define MAX_HEADERS 32
#define MAX_METHOD 16
#define MAX_PATH 1024
#define MAX_VERSION 16
#define MAX_HEADER_NAME 64
#define MAX_HEADER_VALUE 1024
#define MAX_BODY 65536
#define MAX_REQUEST (MAX_BODY + 16384)

typedef struct {
    char name[MAX_HEADER_NAME];
    char value[MAX_HEADER_VALUE];
} Header;

typedef struct {
    char method[MAX_METHOD];
    char path[MAX_PATH];
    char version[MAX_VERSION];
    int header_count;
    Header headers[MAX_HEADERS];
    const char *body;
    size_t body_length;
} Request;

typedef struct {
    int status;
    const char *content_type;
    const char *body;
    size_t body_length;
    const char *allow;   /* set for 405 */
} Response;

typedef enum {
    PARSE_OK = 0,
    PARSE_INCOMPLETE,    /* headers not finished yet, read more */
    PARSE_BAD_REQUEST,   /* 400 */
    PARSE_TOO_LARGE,     /* 431 or 413 */
} ParseStatus;

/* Reads from the socket until the blank line that ends the headers plus
 * Content-Length bytes of body, or until the buffer is full. Returns the
 * number of bytes read, 0 on a clean close, -1 on error. */
ssize_t read_request(int fd, char *buffer, size_t size);

/* Parses in place. The buffer is modified: lines are NUL-terminated. */
ParseStatus parse_request(char *buffer, size_t length, Request *request);

const char *header_value(const Request *request, const char *name);
const char *status_text(int status);

/* Writes the status line, headers, and body. Returns bytes written or -1. */
int serialize_response(const Response *response, char *out, size_t size);

#endif
