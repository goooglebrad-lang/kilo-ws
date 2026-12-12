"""Bounded host HTTP service, not deployment timing/safety qualification."""

from contextlib import ExitStack
import http.client
import json
import re
import socket
import sys
import tempfile
import time
from pathlib import Path

from test_host_persist_startup import running


def request(port, path, body=None, expected=200):
    connection = http.client.HTTPConnection("127.0.0.1", port, timeout=1)
    try:
        connection.request("GET" if body is None else "POST", path, body,
                           {} if body is None else {"Content-Type": "application/json"})
        response = connection.getresponse()
        data = response.read()
        assert response.status == expected, (path, response.status, data)
        return data
    finally:
        connection.close()


def connect(stack, port, payload):
    client = stack.enter_context(socket.create_connection(("127.0.0.1", port), timeout=1))
    client.sendall(payload)
    return client


def closed(client, timeout=3):
    client.settimeout(timeout)
    try:
        assert client.recv(1) == b"", "incomplete request unexpectedly dispatched"
    except ConnectionResetError:
        pass


def engine(port):
    return json.loads(request(port, "/api/v1/engine"))["now_us"]


def wait_until(predicate, timeout, message):
    deadline = time.monotonic() + timeout
    while not predicate():
        assert time.monotonic() < deadline, message
        time.sleep(0.01)


def progress(port, polling):
    started = time.monotonic()
    before = engine(port)
    count = 0
    if polling:
        while time.monotonic() - started < 0.4:
            engine(port)
            count += 1
    else:
        time.sleep(0.4)
    advanced = (engine(port) - before) / 1000000
    elapsed = time.monotonic() - started
    # Scheduling/measurement tolerance, not a target latency qualification.
    assert abs(advanced - elapsed) <= 0.08 + elapsed * 0.15, (polling, advanced, elapsed, count)
    if polling:
        assert count >= 50, ("insufficient HTTP load", count)
    return advanced / elapsed, advanced, elapsed, count


def main():
    server = str(Path(sys.argv[1]).resolve())
    args = ["--ephemeral"]
    if len(sys.argv) > 2:
        args += ["--fixture", str(Path(sys.argv[2]).resolve())]
    with tempfile.TemporaryDirectory(prefix="irrigation-http-service-") as directory:
        with running(server, directory, *args) as (process, output):
            wc = int(re.search(r"WC UI \+ API listening on http://127\.0\.0\.1:(\d+)", output)[1])
            sim = int(re.search(r"Simulator UI \+ API listening on http://127\.0\.0\.1:(\d+)", output)[1])
            descriptors = Path(f"/proc/{process.pid}/fd")
            if descriptors.exists():
                # Startup's probe reads only a response prefix. Its accepted
                # socket may still be closing when running() yields.
                def only_listeners():
                    try:
                        return sum(fd.readlink().as_posix().startswith("socket:")
                                   for fd in descriptors.iterdir()) == 2
                    except FileNotFoundError:
                        return False
                wait_until(only_listeners, 1, "startup probe socket was not reclaimed")
            baseline_fds = len(list(descriptors.iterdir())) if descriptors.exists() else None
            idle = progress(sim, polling=False)
            busy = progress(sim, polling=True)
            assert abs(idle[0] - busy[0]) <= 0.25, (idle, busy)
            print(f"elapsed-time pacing: idle={idle}; HTTP-loaded={busy}")
            partials = (
                b"GET /api/v1/engine HTTP/1.1\r\nHost:",
                b"POST /not-a-route HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\n"
                b"Content-Length: 8\r\n\r\n{",
            )
            # Both incomplete headers and bodies on either listener must leave
            # the owner loop ticking and the other clients serviceable.
            with ExitStack() as stack:
                clients = [connect(stack, port, payload)
                           for port in (wc, sim) for payload in partials]
                before = engine(sim)
                time.sleep(0.15)
                assert engine(sim) - before >= 50000, "incomplete HTTP starved idle ticks"
                request(wc, "/api/v1/config/owner")
                request(sim, "/api/v1/world")
                for client in clients:
                    closed(client)
            request(wc, "/api/v1/config/owner")

            # Fragmentation is valid, and peer write shutdown still permits a
            # complete buffered request to receive its normal response.
            for port in (wc, sim):
                with ExitStack() as stack:
                    client = connect(stack, port, partials[1])
                    client.sendall(b'"x":1}')  # Seven total bytes, one still missing.
                    before = engine(sim)
                    time.sleep(0.05)
                    assert engine(sim) > before
                    client.sendall(b" ")
                    client.shutdown(socket.SHUT_WR)
                    response = http.client.HTTPResponse(client)
                    response.begin()
                    assert response.status == 404
                    response.read()

            # Absolute request deadline cannot be renewed by trickled bytes.
            with ExitStack() as stack:
                client = connect(stack, wc, partials[0])
                started = time.monotonic()
                time.sleep(1.2)
                client.sendall(b" localhost")
                closed(client, timeout=1.5)
                assert time.monotonic() - started < 2.8

            # All eight slots may be occupied, but excess peers are closed and
            # every original slot is reclaimed without completing its request.
            with ExitStack() as stack:
                clients = [connect(stack, (wc, sim)[i % 2], partials[i % 2]) for i in range(8)]
                time.sleep(0.15)  # Allow one bounded accept per listener/turn.
                excess = connect(stack, sim, b"GET / HTTP/1.1\r\n\r\n")
                closed(excess, timeout=1)
                if baseline_fds is not None:
                    assert len(list(descriptors.iterdir())) <= baseline_fds + 8
                for client in clients:
                    closed(client)
            request(wc, "/api/v1/config/owner")
            request(sim, "/api/v1/engine")

            # Use a sparse temporary fixture in the configured served root
            # (Debug may serve source directly). Force a response larger than
            # both peers' TCP buffers, so a
            # genuinely nonreading peer holds its slot until the send deadline.
            assets = (Path(sys.argv[3]) if len(sys.argv) > 3 else
                      Path(server).parent.parent / "webui" / "webui_dist")
            assert assets.is_dir(), f"missing built static asset directory: {assets}"
            with tempfile.NamedTemporaryFile(prefix="http-service-", suffix=".bin", dir=assets) as asset:
                asset.truncate(1900000)
                path = "/" + Path(asset.name).name
                assert len(request(wc, path)) == 1900000
                with socket.socket() as client:
                    client.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1024)
                    client.settimeout(1)
                    client.connect(("127.0.0.1", wc))
                    started = time.monotonic()
                    client.sendall(f"GET {path} HTTP/1.1\r\nHost: 127.0.0.1:{wc}\r\n\r\n".encode())
                    # Observe response dispatch without consuming any bytes.
                    assert client.recv(5, socket.MSG_PEEK) == b"HTTP/"
                    if baseline_fds is not None:
                        wait_until(lambda: len(list(descriptors.iterdir())) == baseline_fds + 1,
                                   1, "response did not backpressure")
                    before = engine(sim)
                    time.sleep(0.15)
                    assert 50000 <= engine(sim) - before <= 400000, "nonreader affected tick pacing"
                    request(wc, "/api/v1/config/owner")
                    if baseline_fds is not None:
                        # The preceding short response can be read before its
                        # server fd closes. Require that transient fd to leave
                        # while the nonreader still retains its own slot.
                        wait_until(lambda: len(list(descriptors.iterdir())) == baseline_fds + 1,
                                   1, "response did not remain backpressured")
                        wait_until(lambda: len(list(descriptors.iterdir())) == baseline_fds,
                                   max(0, started + 6 - time.monotonic()),
                                   "send deadline did not reclaim slot")
                        assert time.monotonic() - started >= 4.5, "nonreader closed before send deadline"
                    else:
                        time.sleep(max(0, started + 5.2 - time.monotonic()))
                    request(sim, "/api/v1/engine")
                asset.truncate(3 * 1024 * 1024)
                request(wc, path, expected=500)

            # Framing rejection is bounded and never waits for claimed bodies.
            invalid = (
                (b"Content-Length: 32769\r\n", 413),
                (b"Content-Length: 184467440737095516160\r\n", 400),
                (b"Content-Length: 2\r\nContent-Length: 2\r\n", 400),
                (b"Transfer-Encoding: chunked\r\n", 400),
                (b"X-Fill: " + b"x" * 1100 + b"\r\n", 431),
                (b"X-Fill: x\r\n" * 33, 431),
                ((b"X-Fill: " + b"x" * 900 + b"\r\n") * 10, 431),
            )
            for port in (wc, sim):
                for headers, expected in invalid:
                    with ExitStack() as stack:
                        client = connect(stack, port, b"POST /not-a-route HTTP/1.1\r\n" + headers + b"\r\n")
                        response = http.client.HTTPResponse(client)
                        response.begin()
                        assert response.status == expected, (response.status, expected)
                        response.read()
                request(port, "/not-a-route", b"{}", expected=404)
                request(port, "/not-a-route", b" " * 4096, expected=404)
                # Both normal and gzip-negotiated static roots remain usable.
                assert b"<html" in request(port, "/").lower()
                connection = http.client.HTTPConnection("127.0.0.1", port, timeout=1)
                try:
                    connection.request("GET", "/", headers={"Accept-Encoding": "gzip"})
                    response = connection.getresponse()
                    assert response.status == 200
                    assert response.read()
                finally:
                    connection.close()
            assert process.poll() is None
            request(sim, "/api/v1/engine")
            if baseline_fds is not None:
                # A client can read the final bytes before the owner closes its fd.
                wait_until(lambda: len(list(descriptors.iterdir())) <= baseline_fds,
                           2, "client descriptor leak after bounded reclamation")
    print("host control service: elapsed-time pacing, incomplete/nonreading clients, "
          "framing, slot/deadline reclaim, response cap, static routes passed")


if __name__ == "__main__":
    main()
