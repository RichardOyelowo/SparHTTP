# Changelog

## [0.2.0] - 2026-12-28

### Added

- Accept loop: the server runs until `SIGINT` or `SIGTERM` and closes its socket cleanly.
- Router with `/`, `/health`, `POST /echo`, and `/static/<file>` from a `-d` directory; `404` for unknown paths and `405` with `Allow` for the wrong method. `HEAD` is answered without a body.
- Static files are served only from inside the configured directory, checked on `realpath` results, so `..` segments cannot escape.
- `-p port` and `-d dir` arguments.
- `Expect: 100-continue` is answered so clients send large bodies without waiting.
- `tests/run.sh`: 28 end-to-end checks over TCP with curl and raw bytes. CI runs them on Ubuntu and macOS with `-Werror`.

### Fixed

- The parser copied the method, path, version, and every header with no length checks. Every copy is now bounded, and malformed input is a `400`, too many or too long headers a `431`, an oversize body a `413`.
- Bodies are read to `Content-Length`; partial reads and `EINTR` are handled.
- `SIGPIPE` is ignored so a client that disconnects mid-send cannot kill the process.
- Every response carries `Content-Length` and `Connection: close`.

## [0.1.0] - 2026-09-30

Accepts one client, parses the request line and headers, answers `200 OK`, exits.
