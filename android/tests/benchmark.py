"""Collect local preview statistics or temporarily configure the 165-pixel loopback fixture."""
import argparse
import copy
import getpass
import itertools
import json
import time

import websocket


def request(ws, numbers, command, subcommand, **params):
    tan = next(numbers)
    ws.send(json.dumps(dict(command=command, subcommand=subcommand, tan=tan, **params)))
    while True:
        message = ws.recv()
        if isinstance(message, bytes):
            continue
        data = json.loads(message)
        if data.get("tan") == tan:
            if not data.get("success"):
                raise RuntimeError(data.get("error", "HyperHDR request failed"))
            return data.get("info", data.get("result", {}))


def fixture(config):
    if config["device"].get("type") != "file" or len(config["leds"]) != 1:
        raise ValueError("Requires a disposable file-output configuration and one LED")
    test = copy.deepcopy(config)
    test["smoothing"].update(enable=True, updateFrequency=125, continuousOutput=True,
                             type="ExponentialInterpolator")
    test["device"].update(type="wled", host="127.0.0.1:18080", useDdp=True, ddp16bit=True,
                          enable_ice_rgbw=True, useWledTimeout=True, brightnessMax=False)
    test["leds"] = [dict(hmin=i/165, hmax=(i+1)/165, vmin=.92 if i >= 100 else 0,
                         vmax=1 if i >= 100 else .25, group=0) for i in range(165)]
    return test


def preview(ws, reference):
    import cv2
    import numpy as np

    ref = np.fromfile(reference, dtype="uint8").reshape(-1, 1728).astype("float32")
    if not len(ref):
        raise ValueError("Need an uncompressed 32×18 BGR24 reference")
    ws.send(json.dumps(dict(tan=40, command="ledcolors", subcommand="imagestream-start",
                            fps=30, generation=1, overlay="sampling")))
    frames, means = [], []
    start = time.monotonic()
    while time.monotonic() - start < 5:
        msg = ws.recv()
        if isinstance(msg, bytes) and msg.startswith(b"\xff\xd8"):
            image = cv2.imdecode(np.frombuffer(msg, np.uint8), cv2.IMREAD_COLOR)
            if image is None:
                raise RuntimeError("Invalid preview JPEG")
            frames.append(cv2.resize(image, (32, 18), interpolation=cv2.INTER_AREA).reshape(-1))
            means.append(image.mean())
    if not frames:
        raise RuntimeError("No JPEGs delivered")
    print(len(frames), "JPEGs over", round(time.monotonic()-start, 2),
          "s. Mean 8-bit code value", round(np.mean(means), 2))

    def norm(samples):
        centered = samples - samples.mean(axis=1, keepdims=True)
        return centered / np.maximum(1, np.linalg.norm(centered, axis=1, keepdims=True))

    scores = norm(np.float32(frames)) @ norm(ref).T
    print("Best spatial correlation p10/50/90", np.percentile(scores.max(axis=1), [10, 50, 90]))
    print("Matched reference index every tenth JPEG", scores.argmax(axis=1)[::10].tolist())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    tests = parser.add_mutually_exclusive_group(required=True)
    tests.add_argument("--loopback", action="store_true", help="Temporarily replace disposable settings")
    tests.add_argument("--compare", metavar="REFERENCE.bgr", help="Read previews for a local test clip")
    args = parser.parse_args()
    numbers = itertools.count(1)
    password = getpass.getpass("Local test instance password: ")
    ws = websocket.create_connection("ws://127.0.0.1:18094/", timeout=8, suppress_origin=True)
    try:
        request(ws, numbers, "authorize", "login", password=password)
        if args.compare:
            preview(ws, args.compare)
            return
        original = request(ws, numbers, "config", "getconfig")
        test = fixture(original)
        try:
            request(ws, numbers, "config", "setconfig", config=test)
            print("Local DDP test active. Keep the moving pattern visible.")
            time.sleep(22)
        finally:
            print("Restoring previous settings. If this fails, restore the saved backup.")
            request(ws, numbers, "config", "setconfig", config=original)
            if request(ws, numbers, "config", "getconfig") != original:
                raise RuntimeError("Settings differ after restoration. Check the backup.")
            print("Configuration matches the original.")
    finally:
        ws.close()


if __name__ == "__main__":
    main()
