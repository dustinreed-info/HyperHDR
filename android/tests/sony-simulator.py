"""Local synthetic BRAVIA HTTP fixture. Run only with the isolated simulator APK."""
import base64
import io
import json
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from PIL import Image, ImageDraw

KEY = "fixtureOnly42"
modes = ("other", "active", "dark", "blocked", "auth", "offline", "large", "invalid", "unsupported", "slow", "incomplete", "empty-input")


def pattern(width, height, phase):
    image = Image.new("RGB", (width, height), "black")
    if phase is not None:
        draw = ImageDraw.Draw(image)
        for i, color in enumerate(["red", "green", "blue", "white"]):
            draw.rectangle((i * width // 4, 0, (i + 1) * width // 4 - 1, height - 1), fill=color)
        x = width * (phase % 12) // 12
        draw.rectangle((x, 0, x + width // 16, height // 4), fill="#FF8800")
    out = io.BytesIO()
    image.save(out, "JPEG", quality=93)
    return base64.b64encode(out.getvalue()).decode("ascii")


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *_):
        pass

    def do_POST(self):
        data = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        method = data["method"]
        mode = self.server.control.read_text().strip()
        reply = {"id": data["id"]}
        if not mode:
            self.send_error(503)
            return
        if mode not in modes:
            self.send_error(400)
            return
        if method == "getMethodTypes":
            assert "X-Auth-PSK" not in self.headers
            name = "getPlayingContentInfo" if self.path == "/sony/avContent" else "getScreenshot"
            reply["results"] = [[name, [], [], "1.0"]]
        elif mode == "auth" or self.headers.get("X-Auth-PSK") != KEY:
            self.send_error(403)
            print("Denied", flush=True)
            return
        elif mode == "offline":
            self.send_error(503)
            return
        elif method == "getPlayingContentInfo" and self.path == "/sony/avContent":
            if mode == "slow":
                time.sleep(2.3)
            # Reproduce the XR-75X90K route, including its empty source category.
            uri = "extInput:hdmi?port=1" if mode == "other" else "extInput:cec?type=player&port=2&logicalAddr=b"
            reply["result"] = [{"uri": uri, "source": ""}]
        elif method == "getScreenshot" and self.path == "/sony/system":
            assert data["params"] == [{"plane": "video"}]
            self.server.frames += 1
            if mode == "unsupported":
                reply["error"] = [15, "Unsupported Operation"]
            elif mode == "blocked":
                reply["error"] = [40007, "picture refused"]
            else:
                frames = self.server.images.get(mode, self.server.images["active"])
                reply["result"] = [{"data": frames[self.server.frames % len(frames)]}]
        else:
            self.send_error(404)
            return
        now = time.monotonic()
        if mode != self.server.last or now - self.server.last_log > 2:
            self.server.last, self.server.last_log = mode, now
            print(mode, "picture requests", self.server.frames, flush=True)
        raw = json.dumps(reply).encode("ascii")
        if method == "getPlayingContentInfo":
            if mode == "incomplete":
                raw = b'{"id":3,"result":['
            elif mode == "empty-input":
                raw = b'{"id":3,"result":[]}'
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(raw)))
        self.end_headers()
        self.wfile.write(raw)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("Supply a text file containing one mode: " + ", ".join(modes))
    server = ThreadingHTTPServer(("127.0.0.1", 18572), Handler)
    server.control = Path(sys.argv[1])
    server.images = {"active": [pattern(320, 180, i) for i in range(12)],
                     "dark": [pattern(320, 180, None)], "invalid": ["AQID"],
                     "large": [pattern(1920, 1080, i) for i in range(3)]}
    server.frames = 0
    server.last_log = 0
    server.last = None
    print("Synthetic HDMI fixture ready", flush=True)
    server.serve_forever()
