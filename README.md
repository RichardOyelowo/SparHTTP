# SparHTTP

[![CI](https://github.com/RichardOyelowo/SparHTTP/actions/workflows/ci.yml/badge.svg)](https://github.com/RichardOyelowo/SparHTTP/actions/workflows/ci.yml)

An HTTP/1.1 server in about 500 lines of C11 on POSIX sockets. No library, no framework: a bounded request parser, a small router, static files with path containment, and an end-to-end test suite that talks to it over TCP.

```
$ ./sparhttp -p 8080 -d ./tests/www
SparHTTP listening on http://127.0.0.1:8080, serving /static/ from ./tests/www
GET / 200 15
POST /echo 200 10240
GET /static/../run.sh 403 10
```

## What it does

| Route | Method | Response |
|---|---|---|
| `/` | GET, HEAD | `200`, plain text |
| `/health` | GET, HEAD | `200`, `{"status":"ok"}` |
| `/echo` | POST | `200`, the request body back with its `Content-Type` |
| `/static/<file>` | GET, HEAD | the file from the `-d` directory, typed by extension |
| anything else | | `404` |
| wrong method on a known path | | `405` with an `Allow` header |

Every response carries `Content-Length` and `Connection: close`. `HEAD` sends the headers of the matching `GET` and no body. Bodies up to 64 KiB are accepted; `Expect: 100-continue` is answered so clients send the body without waiting out their timeout.

## How it is built

**Reading.** `read_request` loops on `recv` until it sees the blank line that ends the headers and then until `Content-Length` bytes of body have arrived, or the buffer is full. `EINTR` restarts the read. Nothing is parsed from a half-read buffer.

**Parsing.** `parse_request` works in place: each line is NUL-terminated where its `\r\n` was, and the request struct holds copies with fixed maximums (method 16, path 1024, 32 headers of 64 by 1024). Every copy is preceded by a length check. A request line without exactly two spaces, a method that is not an RFC 9110 token, a path that does not start with `/`, a version that is not `HTTP/1.x`, a header without a colon, or a non-numeric or negative `Content-Length` is a `400`. Too many or too long headers is a `431`, a body over the limit a `413`. Header lookup is case-insensitive.

**Static files.** The requested path is joined to the configured directory and both are passed through `realpath`. The result has to begin with the directory's resolved path followed by `/`, otherwise `403`. `..` segments, encoded or not, cannot escape because the check runs on the resolved path, not the request string. Only regular files are served.

**Serving.** One connection at a time: accept, handle, close. The two large buffers (a 1 MiB file scratch and the serialized response) are allocated once at start. `SIGPIPE` is ignored so a client that disconnects mid-send cannot kill the process; `SIGINT` and `SIGTERM` set a flag and `accept` returns `EINTR`, so the loop ends and the socket is closed cleanly.

## Build and test

```bash
make
./sparhttp [-p port] [-d static-dir]
make test
```

`tests/run.sh` starts the server on a random port and checks 28 things with `curl` and raw bytes over `/dev/tcp`: every route and status above, `Allow` on 405, byte-exact static files and content types, a 10 KiB echo round trip, both traversal forms, four kinds of malformed request, the 431 path, 30 back-to-back connections, and a clean exit on `SIGTERM`. CI runs the build with `-Werror` and the tests on Ubuntu; the same suite passes on macOS with clang.

## Files

```
server.c   socket, bind, listen, accept
http.c     read_request, parse_request, serialize_response
router.c   routes and static file serving
main.c     arguments, signals, the accept loop
tests/     run.sh and the www fixtures
```

## Not there yet

- One connection at a time. No threads, no `poll`, no keep-alive.
- No request logging format beyond a line per request on stderr.
- No TLS, no chunked transfer encoding, no range requests.
