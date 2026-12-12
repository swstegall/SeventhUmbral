"""Scripted HTTP and TLS server for api_tests. Usage: mock_server.py <certificate dir>."""

import json
import socket
import ssl
import sys
import threading
import time

SESSION_ID = "0123456789abcdef0123456789abcdef0123456789abcdef01234567"
PASSWORD = 'p@ss "word"\\ \u00e9\U0001f600'


def response(status, body, headers=(), length=True):
    lines = ["HTTP/1.1 %d X" % status, "Content-Type: application/json"]
    lines.extend(headers)
    if length:
        lines.append("Content-Length: %d" % len(body))
    return ("\r\n".join(lines) + "\r\n\r\n").encode() + body


def error(status, code, message, headers=()):
    body = json.dumps({"error": {"code": code, "message": message}}).encode()
    return response(status, body, headers)


def read_request(connection):
    data = b""
    while b"\r\n\r\n" not in data:
        block = connection.recv(4096)
        if not block:
            return None
        data += block
    head, body = data.split(b"\r\n\r\n", 1)
    lines = head.decode("ascii").split("\r\n")
    headers = dict(line.lower().split(": ", 1) for line in lines[1:])
    while len(body) < int(headers.get("content-length", "0")):
        block = connection.recv(4096)
        if not block:
            return None
        body += block
    method, path, _ = lines[0].split(" ")
    return method, path, headers, body


def serve(connection, port):
    request = read_request(connection)
    if request is None:
        return
    method, path, headers, body = request
    parts = path.strip("/").split("/")
    scenario, resource = parts[0], parts[-1]

    # A request the client built wrongly shows up as a 400 in the test.
    problem = None
    try:
        fields = json.loads(body.decode("utf-8"))
        if method != "POST" or parts[1:3] != ["api", "v1"]:
            problem = "bad request line"
        elif fields != {"username": "tester", "password": PASSWORD}:
            problem = "bad fields"
        elif headers.get("content-type") != "application/json":
            problem = "bad content type"
        elif headers.get("connection") != "close":
            problem = "bad connection header"
        elif headers.get("host", "").split(":")[-1] != str(port):
            problem = "bad host header"
    except ValueError:
        problem = "bad json"
    if problem:
        connection.sendall(error(400, "validation_error", problem))
        return

    if resource == "accounts":
        status, success = 201, {"username": "tester", "created_at": "2030-01-01T00:00:00Z"}
    else:
        status, success = 200, {
            "session_id": SESSION_ID,
            "username": "tester",
            "expires_at": "2030-01-01T00:00:00Z",
        }
    good = json.dumps(success).encode()

    if scenario == "ok":
        connection.sendall(response(status, good))
    elif scenario == "chunked":
        connection.sendall(
            response(status, b"", ["Transfer-Encoding: chunked"], length=False)
        )
        for offset in range(0, len(good), 7):
            piece = good[offset : offset + 7]
            connection.sendall(b"%x\r\n%s\r\n" % (len(piece), piece))
            time.sleep(0.005)
        connection.sendall(b"0\r\n\r\n")
    elif scenario in ("closedelim", "abrupt"):
        connection.sendall(response(status, good, length=False))
        if scenario == "closedelim" and isinstance(connection, ssl.SSLSocket):
            try:
                connection.unwrap()
            except (OSError, ValueError):
                pass
    elif scenario == "redirect":
        location = "Location: /ok/api/v1/" + resource
        connection.sendall(response(307, b"", [location]))
    elif scenario == "taken":
        connection.sendall(error(409, "username_taken", "username is already registered"))
    elif scenario == "locked":
        connection.sendall(
            error(429, "rate_limited", "account locked", ["Retry-After: 900"])
        )
    elif scenario == "huge":
        connection.sendall(response(status, b" " * (1 << 20) + good))
    elif scenario == "hugechunk":
        connection.sendall(
            response(status, b"", ["Transfer-Encoding: chunked"], length=False)
        )
        for _ in range(1024):
            connection.sendall(b"400\r\n" + b" " * 1024 + b"\r\n")
    elif scenario == "truncated":
        connection.sendall(response(status, good)[:-10])
    elif scenario == "garbage":
        connection.sendall(b"220 smtp.example ready\r\n\r\n")
    elif scenario == "hang":
        connection.sendall(b"HTTP/1.1 200 X\r\nContent-Length: 10\r\n\r\n")
        time.sleep(45)


def handle(connection, port, context):
    try:
        if context is not None:
            connection = context.wrap_socket(connection, server_side=True)
        serve(connection, port)
    except (OSError, ssl.SSLError):
        pass
    finally:
        connection.close()


def listen(port, context):
    listener = socket.socket()
    listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    listener.bind(("127.0.0.1", port))
    listener.listen(16)

    def accept():
        while True:
            connection, _ = listener.accept()
            threading.Thread(
                target=handle, args=(connection, port, context), daemon=True
            ).start()

    threading.Thread(target=accept, daemon=True).start()


def tls_context(directory, name, version=None):
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    if version is not None:
        context.set_ciphers("DEFAULT:@SECLEVEL=0")
        context.minimum_version = version
        context.maximum_version = version
    context.load_cert_chain(
        "%s/%s.pem" % (directory, name), "%s/%s.key" % (directory, name)
    )
    return context


def main():
    directory = sys.argv[1]
    listen(18080, None)
    listen(18443, tls_context(directory, "good"))
    listen(18444, tls_context(directory, "expired"))
    listen(18445, tls_context(directory, "wrongname"))
    listen(18446, tls_context(directory, "good", ssl.TLSVersion.TLSv1_1))
    print("ready", flush=True)
    threading.Event().wait()


if __name__ == "__main__":
    main()
