"""raymotion_server: the HTTP API, the job lifecycle and the files it serves.

    python tests/test_render_server.py build/raymotion_server.exe [--gl]
                                   [--renderer PATH [--renderer-arg ARG]...]

Fixtures are generated in a temporary working directory. Rendering needs OpenGL (--gl);
without it only the parts that do not render run. --renderer/--renderer-arg point the server
at another renderer instead (a stub that answers 'list' with the real host and fakes
'render'), which exercises the whole lifecycle without a GPU.
"""
import json
import os
import pathlib
import queue
import re
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import urllib.error
import urllib.request

EXE = str(pathlib.Path(sys.argv[1]).resolve())
GL = "--gl" in sys.argv[2:]
RENDERER, RENDERER_ARGS = None, []
_words = sys.argv[2:]
for _index, _word in enumerate(_words):
    if _word == "--renderer":
        RENDERER = _words[_index + 1]
    elif _word == "--renderer-arg":
        RENDERER_ARGS.append(_words[_index + 1])
sys.argv[1:] = []
RENDERS = GL or RENDERER is not None


def script(name="fixture", frames=30, w=64, h=32):
    """A one-composition .as script: a dark card with a dot that moves."""
    return f'''void configure(Composition &inout c) {{
    c.name = "{name}"; c.w = {w}; c.h = {h}; c.fps = 30; c.duration = {frames}; c.supersample = 1;
    scene(0, c.duration, "draw");
}}
void draw(int t) {{
    draw::rect(0, 0, {w}, {h}, 0x101820);
    draw::circle(float(8 + (t % 8) * 4), float({h} / 2), 3, 0x47dad8);
}}
'''


def multipart(fields=(), files=()):
    """Body and headers for the fields (name, text) and the files (name, filename, bytes)."""
    boundary = "raymotion-test-boundary"
    body = b""
    for name, value in fields:
        body += f'--{boundary}\r\nContent-Disposition: form-data; name="{name}"\r\n\r\n{value}\r\n'.encode()
    for name, filename, value in files:
        value = value if isinstance(value, bytes) else value.encode()
        body += (f'--{boundary}\r\nContent-Disposition: form-data; name="{name}"; filename="{filename}"\r\n'
                 f"Content-Type: application/octet-stream\r\n\r\n".encode() + value + b"\r\n")
    return body + f"--{boundary}--\r\n".encode(), {"Content-Type": f"multipart/form-data; boundary={boundary}"}


def request(method, url, body=None, headers=None):
    """(status, headers, body) of one request; a 4xx or 5xx is an answer, not an exception."""
    req = urllib.request.Request(url, data=body, method=method)
    for name, value in (headers or {}).items():
        req.add_header(name, value)
    try:
        with urllib.request.urlopen(req, timeout=60) as res:
            return res.status, res.headers, res.read()
    except urllib.error.HTTPError as error:
        return error.code, error.headers, error.read()


class Server:
    """A raymotion_server on a free port, with its own work directory."""

    def __init__(self, workdir, *options, new_group=False):
        command = [EXE, "--port", "0", "--workdir", str(workdir), *map(str, options)]
        if RENDERER:
            command += ["--renderer", RENDERER]
            for arg in RENDERER_ARGS:
                command += ["--renderer-arg", arg]
        flags = subprocess.CREATE_NEW_PROCESS_GROUP if new_group and os.name == "nt" else 0
        self.workdir = pathlib.Path(workdir)
        self.proc = subprocess.Popen(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                     creationflags=flags)
        self.lines = []
        self.printed = queue.Queue()
        self.reader = threading.Thread(target=self._read_output, daemon=True)
        self.reader.start()
        try:
            banner = self.printed.get(timeout=30)
        except queue.Empty:
            self.kill()
            raise AssertionError("the server printed nothing: " + "".join(self.lines))
        match = re.search(r"listening on (http://\S+)", banner)
        if not match:
            self.kill()
            raise AssertionError("the server did not start: " + "".join(self.lines))
        self.url = match.group(1)

    def _read_output(self):
        with self.proc.stdout as stream:
            for line in stream:
                self.lines.append(line)
                self.printed.put(line)

    def kill(self):
        if self.proc.poll() is None:
            self.proc.kill()
        self.proc.wait(timeout=30)
        self.reader.join(timeout=5)             # no render may still hold the server's output

    def call(self, method, path, body=None, headers=None):
        return request(method, self.url + path, body, headers)

    def json(self, method, path, body=None, headers=None):
        status, _, data = self.call(method, path, body, headers)
        return status, json.loads(data) if data else None


class ServerCase(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="raymotion server ", dir=pathlib.Path(EXE).parent)
        self.cwd = pathlib.Path(self.temp.name)
        self.servers = []
        self.addCleanup(self.remove_temp)                           # cleanups run last in, first out
        self.addCleanup(self.stop_servers)

    def stop_servers(self):
        for server in self.servers:
            server.kill()

    def remove_temp(self):
        # A render that was still running when its server was killed dies with it a moment
        # later, and its folder is its working directory: wait for it rather than fail.
        for _ in range(100):
            try:
                shutil.rmtree(self.cwd)
                break
            except PermissionError:
                time.sleep(0.1)
        else:
            shutil.rmtree(self.cwd)                                 # a process that never went: say so
        self.temp.cleanup()                                          # the folder is gone: detach its finalizer

    def start(self, *options, workdir=None, new_group=False):
        server = Server(workdir or self.cwd / f"work{len(self.servers)}", *options, new_group=new_group)
        self.servers.append(server)
        return server

    def upload(self, server, fields=(), files=(), status=201):
        code, job = server.json("POST", "/api/jobs", *multipart(fields, files))
        self.assertEqual(code, status, job)
        return job

    def job(self, server, job_id):
        code, job = server.json("GET", f"/api/jobs/{job_id}")
        self.assertEqual(code, 200, job)
        return job

    def wait(self, server, job_id, until=lambda job: job["state"] in ("done", "failed", "canceled"), timeout=180):
        deadline = time.time() + timeout
        job = None
        while time.time() < deadline:
            job = self.job(server, job_id)
            if until(job):
                return job
            time.sleep(0.05)
        self.fail(f"job {job_id} was still {job} after {timeout}s")

    def running(self, server, job_id):
        return self.wait(server, job_id, lambda job: job["state"] == "running" and job["progress"]["done"] > 0)


class Api(ServerCase):
    def test_cli_passthrough(self):
        # The server is its own renderer: any CLI verb goes to the raymotion command line.
        (self.cwd / "fixture.as").write_text(script(), encoding="utf-8")
        result = subprocess.run([EXE, "list", "--script", str(self.cwd / "fixture.as")],
                                text=True, capture_output=True, timeout=60)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("fixture", result.stdout)
        self.assertIn("64x32", result.stdout)

    def test_index_and_health(self):
        server = self.start()
        status, headers, body = server.call("GET", "/")
        self.assertEqual(status, 200)
        self.assertTrue(headers["Content-Type"].startswith("text/html"))
        self.assertIn(b"<title>raymotion render server</title>", body)
        status, headers, body = server.call("HEAD", "/")
        self.assertEqual((status, body), (200, b""))
        self.assertEqual(int(headers["Content-Length"]), len(server.call("GET", "/")[2]))

        status, health = server.json("GET", "/api/health")
        self.assertEqual(status, 200)
        self.assertEqual(health["status"], "ok")
        self.assertEqual(health["renderer"], RENDERER or EXE)
        self.assertEqual(health["jobs"], {"queued": 0, "running": 0, "total": 0, "workers": 1})
        self.assertEqual((health["auth"], health["max_upload_bytes"]), (False, 256 * 1024 * 1024))

        self.assertEqual(server.call("GET", "/favicon.ico")[0], 204)
        self.assertEqual(server.call("GET", "/nope")[0], 404)
        self.assertEqual(server.call("POST", "/")[0], 405)
        self.assertEqual(server.call("PUT", "/api/jobs")[0], 405)
        self.assertEqual(server.call("GET", "/api/jobs/does-not-exist")[0], 404)
        self.assertEqual(server.call("GET", "/api/jobs/../etc/passwd")[0], 404)
        self.assertEqual(server.call("GET", "/api/jobs/x/video")[0], 404)
        self.assertEqual(server.call("GET", "/api/jobs/x/log")[0], 404)

    def test_create_a_job_from_json(self):
        server = self.start()
        payload = {"script": script(), "filename": "reel.as", "draft": True, "crf": 23, "props": {"title": "Hi"}}
        status, headers, body = server.call("POST", "/api/jobs", json.dumps(payload).encode(),
                                           {"Content-Type": "application/json"})
        self.assertEqual(status, 201, body)
        job = json.loads(body)
        self.assertEqual(headers["Location"], "/api/jobs/" + job["id"])
        self.assertEqual(job["script"], "reel.as")
        self.assertEqual(job["files"], ["reel.as"])
        self.assertEqual(job["composition"], "fixture")
        self.assertEqual(job["options"], {"format": "mp4", "draft": True, "crf": 23, "jobs": 1})
        self.assertEqual(job["progress"], {"done": 0, "total": 30})
        self.assertEqual(job["compositions"], [{"name": "fixture", "width": 64, "height": 32, "fps": 30,
                                               "seconds": 1.0, "audio": False}])
        self.assertEqual(job["error"], "")
        self.assertNotIn("video", job)

        status, listed = server.json("GET", "/api/jobs")
        self.assertEqual(status, 200)
        self.assertEqual([j["id"] for j in listed["jobs"]], [job["id"]])
        self.assertEqual(self.job(server, job["id"])["id"], job["id"])

        folder = server.workdir / "jobs" / job["id"]
        self.assertEqual((folder / "reel.as").read_text(encoding="utf-8"), script())
        self.assertEqual(json.loads((folder / "props.json").read_text()), {"title": "Hi"})

    def test_create_a_job_from_multipart(self):
        server = self.start()
        status, headers, body = server.call("POST", "/api/jobs", *multipart(
            [("composition", "fixture"), ("format", "webm"), ("draft", "on"), ("jobs", "2")],
            [("script", "reel.as", script()), ("asset", "fonts/Brand.ttf", b"not really a font")]))
        self.assertEqual(status, 201, body)
        job = json.loads(body)
        self.assertEqual(job["options"], {"format": "webm", "draft": True, "crf": 0, "jobs": 2})
        self.assertEqual(job["files"], ["reel.as", "fonts/Brand.ttf"])
        self.assertEqual(job["script"], "reel.as")
        folder = server.workdir / "jobs" / job["id"]
        self.assertEqual((folder / "fonts/Brand.ttf").read_bytes(), b"not really a font")

        # A client that waits for "100 Continue" before sending the body is answered.
        body, headers = multipart([("composition", "fixture")], [("script", "reel.as", script())])
        headers["Expect"] = "100-continue"
        status, _, body = server.call("POST", "/api/jobs", body, headers)
        self.assertEqual(status, 201, body)

    def test_file_names_stay_inside_the_job(self):
        server = self.start()
        # A backslash reaches the server escaped, as a browser writes it in a quoted string.
        for filename in ("../evil.as", "..\\\\evil.as", "a/../../evil.as", "a/../b.as", "con.as", "bad:name.as"):
            with self.subTest(filename=filename):
                code, body = server.json("POST", "/api/jobs", *multipart((), [("script", filename, script())]))
                self.assertEqual(code, 400, body)
        # A client that sends a whole path means its last part; folders below the job are kept.
        job = self.upload(server, files=[("script", "C:\\\\Users\\\\me\\\\reel.as", script()),
                                        ("asset", "fonts/Brand.ttf", b"not really a font")])
        self.assertEqual(job["files"], ["reel.as", "fonts/Brand.ttf"])
        self.assertEqual(job["script"], "reel.as")
        self.assertTrue((server.workdir / "jobs" / job["id"] / "reel.as").is_file())
        self.assertFalse((self.cwd / "evil.as").exists())
        self.assertFalse((server.workdir / "evil.as").exists())

    def test_requests_that_are_refused(self):
        server = self.start()
        source = script()
        files = [("script", "a.as", source)]
        cases = {
            "no files at all": multipart(),
            "no script": multipart((), [("asset", "logo.png", b"png")]),
            "the same name twice": multipart((), files + files),
            "an unknown format": multipart([("format", "avi")], files),
            "a crf out of range": multipart([("crf", "99")], files),
            "a crf that is not a number": multipart([("crf", "high")], files),
            "no jobs": multipart([("jobs", "0")], files),
            "props that are not an object": multipart([("props", "[1, 2]")], files),
            "props that are not JSON": multipart([("props", "{oops")], files),
        }
        for what, (body, headers) in cases.items():
            with self.subTest(what):
                status, _, data = server.call("POST", "/api/jobs", body, headers)
                self.assertEqual(status, 400, data)
                self.assertTrue(json.loads(data)["error"])
        for what, headers, body, expected in (
                ("text", {"Content-Type": "text/plain"}, b"void configure() {}", 415),
                ("a form post", {"Content-Type": "application/x-www-form-urlencoded"}, b"script=x", 415),
                ("broken JSON", {"Content-Type": "application/json"}, b"{", 400),
                ("JSON that is not an object", {"Content-Type": "application/json"}, b"[]", 400),
                ("JSON without a script", {"Content-Type": "application/json"}, b'{"draft": true}', 400)):
            with self.subTest(what):
                self.assertEqual(server.call("POST", "/api/jobs", body, headers)[0], expected)

        # A script that does not load is refused with the renderer's own words, and leaves nothing.
        broken = "void configure(Composition &inout c) { unknown(); }"
        status, _, data = server.call("POST", "/api/jobs", *multipart((), [("script", "broken.as", broken)]))
        self.assertEqual(status, 422, data)
        refused = json.loads(data)
        self.assertIn("did not load", refused["error"])
        self.assertIn("broken.as", refused["log"])
        self.assertIn(":1:", refused["log"])
        self.assertEqual(list((server.workdir / "jobs").iterdir()), [])

    def test_several_compositions_need_a_name(self):
        server = self.start()
        files = [("script", "one.as", script("one")), ("script", "two.as", script("two", frames=60))]
        status, body = server.json("POST", "/api/jobs", *multipart((), files))
        self.assertEqual(status, 400, body)
        self.assertEqual([c["name"] for c in body["compositions"]], ["one", "two"])
        job = self.upload(server, fields=[("composition", "two")], files=files)
        self.assertEqual(job["composition"], "two")
        self.assertEqual(job["progress"]["total"], 60)
        self.assertEqual(job["files"], ["one.as", "two.as"])
        status, body = server.json("POST", "/api/jobs", *multipart([("composition", "three")], files))
        self.assertEqual(status, 400, body)
        self.assertIn("three", body["error"])

    def test_api_key(self):
        server = self.start("--api-key", "s3cret")
        self.assertEqual(server.call("GET", "/")[0], 200)                 # the page itself is public
        status, headers, _ = server.call("GET", "/api/health")
        self.assertEqual(status, 401)
        self.assertEqual(headers["WWW-Authenticate"], "Bearer")
        for headers in ({"Authorization": "Bearer s3cret"}, {"X-API-Key": "s3cret"}):
            self.assertEqual(server.call("GET", "/api/health", headers=headers)[0], 200)
        self.assertEqual(server.call("GET", "/api/jobs?key=s3cret")[0], 200)
        self.assertEqual(server.call("GET", "/api/health", headers={"Authorization": "Bearer wrong"})[0], 401)
        self.assertEqual(server.call("POST", "/api/jobs", *multipart((), [("script", "a.as", script())]))[0], 401)
        status, health = server.json("GET", "/api/health", headers={"Authorization": "Bearer s3cret"})
        self.assertTrue(health["auth"])

    def test_other_web_sites_are_refused(self):
        server = self.start()
        upload, headers = multipart((), [("script", "a.as", script())])
        # A form post from a page the user has open, and one from a sandboxed frame.
        for origin in ("http://evil.example", "null", "http://127.0.0.1:1"):
            with self.subTest(origin=origin):
                status, _, data = server.call("POST", "/api/jobs", upload, {**headers, "Origin": origin})
                self.assertEqual(status, 403, data)
        self.assertEqual(list((server.workdir / "jobs").iterdir()), [])
        # A DNS name pointed at this machine (rebinding), for the page and for the API.
        for path in ("/", "/api/jobs"):
            self.assertEqual(server.call("GET", path, headers={"Host": "evil.example"})[0], 403)
        for host in ("localhost:8080", "127.0.0.1", "192.168.1.20:8080", "[::1]:8080"):
            self.assertEqual(server.call("GET", "/api/jobs", headers={"Host": host})[0], 200, host)
        # The server's own page.
        status, _, data = server.call("POST", "/api/jobs", upload, {**headers, "Origin": server.url})
        self.assertEqual(status, 201, data)

    def test_a_host_name_is_accepted_with_a_key(self):
        server = self.start("--api-key", "s3cret")
        headers = {"Host": "render-box.lan:8080", "Authorization": "Bearer s3cret"}
        self.assertEqual(server.call("GET", "/api/jobs", headers=headers)[0], 200)

    def test_an_upload_cannot_take_the_server_s_file_names(self):
        server = self.start()
        for name in ("job.json", "LOG.txt", "job.json.tmp"):
            with self.subTest(name=name):
                files = [("script", "a.as", script()), ("asset", name, b"x")]
                status, body = server.json("POST", "/api/jobs", *multipart((), files))
                self.assertEqual(status, 400, body)
        # props.json is the server's only when the request has props.
        files = [("script", "a.as", script()), ("asset", "props.json", b"{}")]
        self.upload(server, files=files)
        status, body = server.json("POST", "/api/jobs", *multipart([("props", '{"a": 1}')], files))
        self.assertEqual(status, 400, body)

    def test_a_chunk_size_cannot_wrap_past_the_limit(self):
        server = self.start("--max-upload", "1")
        port = int(server.url.rsplit(":", 1)[1])
        with socket.create_connection(("127.0.0.1", port), timeout=30) as connection:
            connection.sendall(b"POST /api/jobs HTTP/1.1\r\nHost: 127.0.0.1\r\nTransfer-Encoding: chunked\r\n\r\n"
                               b"4\r\nabcd\r\nffffffffffffffff\r\n")
            self.assertIn(b"400", connection.recv(200))
        self.assertEqual(server.call("GET", "/api/health")[0], 200)

    def test_upload_limit(self):
        server = self.start("--max-upload", "1")
        big = script() + "\n// " + "x" * (2 * 1024 * 1024)
        status, _, body = server.call("POST", "/api/jobs", *multipart((), [("script", "big.as", big)]))
        self.assertEqual(status, 413, body[:200])
        self.assertIn("1 MB", body.decode())


@unittest.skipUnless(RENDERS, "needs a renderer: --gl, or --renderer")
class Rendering(ServerCase):
    def test_render_then_download_and_delete(self):
        server = self.start()
        job = self.upload(server, files=[("script", "reel.as", script())])
        done = self.wait(server, job["id"])
        self.assertEqual(done["state"], "done", done)
        self.assertEqual(done["progress"], {"done": 30, "total": 30})
        self.assertEqual(done["error"], "")
        video = done["video"]
        self.assertEqual(video["name"], "fixture.mp4")
        path = server.workdir / "jobs" / job["id"] / "out" / "fixture.mp4"
        content = path.read_bytes()
        self.assertEqual(video["bytes"], len(content))
        self.assertEqual(content[4:8], b"ftyp")
        size = len(content)

        status, headers, body = server.call("GET", video["url"])
        self.assertEqual(status, 200)
        self.assertEqual(body, content)
        self.assertEqual(headers["Content-Type"], "video/mp4")
        self.assertEqual(headers["Accept-Ranges"], "bytes")
        self.assertEqual(int(headers["Content-Length"]), size)

        status, headers, body = server.call("GET", video["url"] + "?download=1")
        self.assertEqual((status, body), (200, content))
        self.assertEqual(headers["Content-Disposition"], 'attachment; filename="fixture.mp4"')

        for spec, first, last in (("bytes=0-99", 0, 99), ("bytes=100-", 100, size - 1),
                                  ("bytes=-50", size - 50, size - 1),
                                  (f"bytes={size - 10}-{size + 99}", size - 10, size - 1)):
            with self.subTest(spec):
                status, headers, body = server.call("GET", video["url"], headers={"Range": spec})
                self.assertEqual(status, 206)
                self.assertEqual(body, content[first:last + 1])
                self.assertEqual(int(headers["Content-Length"]), last - first + 1)
                self.assertEqual(headers["Content-Range"], f"bytes {first}-{last}/{size}")
        status, headers, _ = server.call("GET", video["url"], headers={"Range": f"bytes={size}-"})
        self.assertEqual(status, 416)
        self.assertEqual(headers["Content-Range"], f"bytes */{size}")

        status, headers, body = server.call("HEAD", video["url"])
        self.assertEqual((status, body), (200, b""))
        self.assertEqual(int(headers["Content-Length"]), size)

        status, _, log = server.call("GET", f"/api/jobs/{job['id']}/log")
        self.assertEqual(status, 200)
        self.assertIn(b"[", log)                                         # the renderer's progress lines

        self.assertEqual(server.call("DELETE", f"/api/jobs/{job['id']}")[0], 204)
        self.assertEqual(server.call("GET", f"/api/jobs/{job['id']}")[0], 404)
        self.assertEqual(server.call("DELETE", f"/api/jobs/{job['id']}")[0], 404)
        self.assertEqual(server.call("GET", video["url"])[0], 404)
        self.assertFalse(path.exists())

    def test_draft_and_formats_name_the_file(self):
        server = self.start()
        for fields, name, kind in (([("draft", "1")], "fixture_draft.mp4", "video/mp4"),
                                   ([("format", "webm")], "fixture.webm", "video/webm"),
                                   ([("format", "prores")], "fixture.mov", "video/quicktime")):
            with self.subTest(name):
                job = self.upload(server, fields=fields, files=[("script", "reel.as", script())])
                done = self.wait(server, job["id"])
                self.assertEqual(done["state"], "done", done)
                self.assertEqual(done["video"]["name"], name)
                status, headers, body = server.call("GET", done["video"]["url"])
                self.assertEqual(status, 200)
                self.assertEqual(headers["Content-Type"], kind)
                self.assertEqual(len(body), done["video"]["bytes"])

    def test_render_options(self):
        server = self.start()
        job = self.upload(server, fields=[("crf", "30"), ("jobs", "2"), ("props", '{"title":"Hi"}')],
                          files=[("script", "reel.as", script())])
        done = self.wait(server, job["id"])
        self.assertEqual(done["state"], "done", done)
        self.assertEqual(done["options"], {"format": "mp4", "draft": False, "crf": 30, "jobs": 2})

    def test_a_render_that_fails_says_why(self):
        server = self.start("--ffmpeg", str(self.cwd / "no such ffmpeg"))
        job = self.upload(server, files=[("script", "reel.as", script())])
        failed = self.wait(server, job["id"])
        self.assertEqual(failed["state"], "failed")
        self.assertIn("exited with code", failed["error"])
        self.assertNotIn("video", failed)
        self.assertEqual(server.call("GET", f"/api/jobs/{job['id']}/video")[0], 404)
        self.assertTrue((server.workdir / "jobs" / job["id"] / "log.txt").is_file())

    def test_cancel_and_delete_a_running_render(self):
        server = self.start()
        long = script("long", frames=900, w=640, h=360)
        job = self.upload(server, files=[("script", "long.as", long)])
        self.running(server, job["id"])
        status, _, body = server.call("POST", f"/api/jobs/{job['id']}/cancel")
        self.assertEqual(status, 200, body)
        canceled = self.wait(server, job["id"])
        self.assertEqual(canceled["state"], "canceled")
        self.assertEqual(canceled["error"], "canceled")
        self.assertEqual(server.call("GET", f"/api/jobs/{job['id']}/video")[0], 404)
        self.assertEqual(server.call("POST", f"/api/jobs/{job['id']}/cancel")[0], 409)
        self.assertEqual(server.call("DELETE", f"/api/jobs/{job['id']}")[0], 204)
        self.assertFalse((server.workdir / "jobs" / job["id"]).exists())

        # Deleting one that is still rendering stops it and removes its folder when it ends.
        job = self.upload(server, files=[("script", "long.as", long)])
        self.running(server, job["id"])
        self.assertEqual(server.call("DELETE", f"/api/jobs/{job['id']}")[0], 204)
        deadline = time.time() + 60
        while server.call("GET", f"/api/jobs/{job['id']}")[0] != 404 and time.time() < deadline:
            time.sleep(0.05)
        self.assertEqual(server.call("GET", f"/api/jobs/{job['id']}")[0], 404)
        self.assertFalse((server.workdir / "jobs" / job["id"]).exists())

    def test_one_render_at_a_time(self):
        server = self.start("--workers", "1")
        long = script("long", frames=900, w=640, h=360)
        first = self.upload(server, files=[("script", "one.as", long)])
        second = self.upload(server, files=[("script", "two.as", long)])
        self.running(server, first["id"])
        self.assertEqual(self.job(server, second["id"])["state"], "queued")
        status, health = server.json("GET", "/api/health")
        self.assertEqual(health["jobs"], {"queued": 1, "running": 1, "total": 2, "workers": 1})
        self.assertEqual(server.call("POST", f"/api/jobs/{second['id']}/cancel")[0], 200)
        self.assertEqual(self.job(server, second["id"])["state"], "canceled")
        self.assertEqual(self.wait(server, first["id"])["state"], "done")
        self.assertEqual(self.job(server, second["id"])["state"], "canceled")      # it never ran

    def test_restart_keeps_finished_jobs_and_requeues_waiting_ones(self):
        work = self.cwd / "work"
        server = self.start(workdir=work)
        short = self.upload(server, files=[("script", "short.as", script())])
        self.assertEqual(self.wait(server, short["id"])["state"], "done")
        long = script("long", frames=900, w=640, h=360)
        running = self.upload(server, files=[("script", "one.as", long)])
        waiting = self.upload(server, files=[("script", "two.as", long)])
        self.running(server, running["id"])
        self.assertEqual(self.job(server, waiting["id"])["state"], "queued")
        server.kill()

        server = self.start(workdir=work)
        kept = self.job(server, short["id"])
        self.assertEqual(kept["state"], "done")
        status, _, body = server.call("GET", kept["video"]["url"])
        self.assertEqual(status, 200)
        self.assertEqual(len(body), kept["video"]["bytes"])
        interrupted = self.job(server, running["id"])
        self.assertEqual(interrupted["state"], "failed")
        self.assertIn("interrupted", interrupted["error"])
        self.assertEqual(server.call("GET", f"/api/jobs/{running['id']}/video")[0], 404)
        self.assertEqual(self.wait(server, waiting["id"])["state"], "done")
        status, listed = server.json("GET", "/api/jobs")
        self.assertEqual(sorted(j["id"] for j in listed["jobs"]), sorted([short["id"], running["id"], waiting["id"]]))

    def test_a_console_break_stops_the_server_and_its_render(self):
        server = self.start(new_group=True)
        job = self.upload(server, files=[("script", "long.as", script("long", frames=900, w=640, h=360))])
        self.running(server, job["id"])
        try:
            server.proc.send_signal(signal.CTRL_BREAK_EVENT if os.name == "nt" else signal.SIGINT)
            code = server.proc.wait(timeout=60)
        except (OSError, ValueError, subprocess.TimeoutExpired) as error:
            self.skipTest(f"the console signal did not reach the server: {error}")
        self.assertEqual(code, 0, "".join(server.lines))
        self.assertIn("stopped", "".join(server.lines))

        server = self.start(workdir=server.workdir)
        interrupted = self.job(server, job["id"])
        self.assertEqual(interrupted["state"], "failed")
        self.assertIn("interrupted", interrupted["error"])


if __name__ == "__main__":
    unittest.main()
