#!/usr/bin/env bash
# End-to-end checks against a running server. Needs curl and bash (/dev/tcp).
set -u

BIN=${BIN:-./sparhttp}
PORT=$(( 20000 + RANDOM % 20000 ))
HERE=$(cd "$(dirname "$0")" && pwd)
fail=0

"$BIN" -p "$PORT" -d "$HERE/www" 2>"$HERE/server.log" &
SERVER=$!
trap 'kill $SERVER 2>/dev/null; rm -f "$HERE/server.log" "$HERE/out.bin"' EXIT

for _ in $(seq 1 50); do
    curl -s -o /dev/null "http://127.0.0.1:$PORT/health" && break
    sleep 0.1
done

status() { curl -s -o /dev/null -w '%{http_code}' "$@"; }
header() { curl -s -D - -o /dev/null "$@" | tr -d '\r' | grep -i "^$1:" | cut -d' ' -f2-; }

check() {  # label expected actual
    if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1: expected '$2', got '$3'"; fail=1; fi
}

check "GET / is 200"                    200 "$(status "http://127.0.0.1:$PORT/")"
check "GET / body"                      "SparHTTP is up" "$(curl -s "http://127.0.0.1:$PORT/")"
check "GET /health is json"             "application/json" "$(header Content-Type "http://127.0.0.1:$PORT/health")"
check "GET /health body"                '{"status":"ok"}' "$(curl -s "http://127.0.0.1:$PORT/health")"
check "Content-Length matches body"     "15" "$(header Content-Length "http://127.0.0.1:$PORT/health")"
check "Connection: close"               "close" "$(header Connection "http://127.0.0.1:$PORT/")"
check "unknown path is 404"             404 "$(status "http://127.0.0.1:$PORT/nope")"
check "POST / is 405"                   405 "$(status -X POST "http://127.0.0.1:$PORT/")"
check "405 carries Allow"               "GET, HEAD" "$(header Allow -X POST "http://127.0.0.1:$PORT/")"
check "GET /echo is 405 with Allow POST" "POST" "$(header Allow "http://127.0.0.1:$PORT/echo")"
check "POST /echo echoes the body"      "hello body" "$(curl -s -X POST --data-binary 'hello body' -H 'Content-Type: text/plain' "http://127.0.0.1:$PORT/echo")"
check "POST /echo keeps Content-Type"   "text/plain" "$(header Content-Type -X POST --data-binary 'x' -H 'Content-Type: text/plain' "http://127.0.0.1:$PORT/echo")"
check "HEAD / has no body"              "" "$(curl -s -I "http://127.0.0.1:$PORT/" | tr -d '\r' | sed '1,/^$/d')"
check "static html is served"           200 "$(status "http://127.0.0.1:$PORT/static/index.html")"
check "static html content type"        "text/html; charset=utf-8" "$(header Content-Type "http://127.0.0.1:$PORT/static/index.html")"
check "static css content type"         "text/css" "$(header Content-Type "http://127.0.0.1:$PORT/static/site.css")"
check "static body is byte exact"       "$(cat "$HERE/www/index.html")" "$(curl -s "http://127.0.0.1:$PORT/static/index.html")"
check "missing static file is 404"      404 "$(status "http://127.0.0.1:$PORT/static/missing.html")"
check "directory traversal is refused"  403 "$(status --path-as-is "http://127.0.0.1:$PORT/static/../run.sh")"
check "encoded traversal is refused"    404 "$(status --path-as-is "http://127.0.0.1:$PORT/static/..%2Frun.sh")"

# A 10 KiB body round-trips intact.
head -c 10240 /dev/urandom > "$HERE/out.bin"
echoed=$(curl -s -X POST --data-binary "@$HERE/out.bin" "http://127.0.0.1:$PORT/echo" | cksum | cut -d' ' -f1)
check "10 KiB body round-trips"         "$(cksum < "$HERE/out.bin" | cut -d' ' -f1)" "$echoed"

raw() {  # send a printf format of raw bytes, print the status line (5s limit)
    local line=""
    exec 3<>"/dev/tcp/127.0.0.1/$PORT"
    printf "$1" >&3
    IFS= read -r -t 5 line <&3 || line="(no response within 5s)"
    exec 3>&-
    printf '%s' "$line" | tr -d '\r'
}
check "garbage request line is 400"     "HTTP/1.1 400 Bad Request" "$(raw 'GARBAGE\r\n\r\n')"
check "HTTP/0.9 style line is 400"      "HTTP/1.1 400 Bad Request" "$(raw 'GET /\r\n\r\n')"
check "header without colon is 400"     "HTTP/1.1 400 Bad Request" "$(raw 'GET / HTTP/1.1\r\nBroken header\r\n\r\n')"
check "negative Content-Length is 400"  "HTTP/1.1 400 Bad Request" "$(raw 'POST /echo HTTP/1.1\r\nContent-Length: -5\r\n\r\n')"
many='GET / HTTP/1.1\r\n'
for i in $(seq 1 40); do many="${many}X-H$i: v\r\n"; done
many="${many}\r\n"
check "too many headers is 431"         "HTTP/1.1 431 Request Header Fields Too Large" "$(raw "$many")"

ok=0
for _ in $(seq 1 30); do
    [ "$(status "http://127.0.0.1:$PORT/")" = 200 ] && ok=$((ok + 1))
done
check "30 sequential connections all served" 30 "$ok"

kill -TERM $SERVER
wait $SERVER
check "clean exit on SIGTERM" 0 "$?"
trap - EXIT
rm -f "$HERE/server.log" "$HERE/out.bin"

exit $fail
