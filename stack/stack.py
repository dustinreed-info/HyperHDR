#!/usr/bin/env python3
"""Keep the five Ambilight forks, one release and the devices on the same versions.

stack.json next to this file is the list everything is compared with.

  stack.py status            compare branches and devices with stack.json (changes nothing)
  stack.py status --fetch    also show how far each fork is behind its original project
  stack.py pin               write the current commits and file checksums into stack.json
  stack.py bundle DIR        check the files and make the release folders in DIR

Worktrees of the forks sit side by side in one folder. That folder also holds out/ with the
built files and devices.json with your own addresses. Neither belongs in a repository.
"""
import hashlib
import json
import pathlib
import re
import shutil
import subprocess
import sys
import urllib.request
import zipfile
from concurrent.futures import ThreadPoolExecutor

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
LIST = HERE / "stack.json"


def run(*args, timeout=25):
    try:
        r = subprocess.run([str(a) for a in args], capture_output=True, text=True, timeout=timeout,
                           stdin=subprocess.DEVNULL)
        return r.returncode, r.stdout.strip()
    except (OSError, subprocess.TimeoutExpired):
        return 1, ""


def git(name, *args):
    return run("git", "-C", ROOT / name, *args, timeout=60)[1]


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def built_from(name, commit):
    """HyperHDR also holds this folder. Changes to it or to documents do not make a build outdated."""
    changed = git(name, "diff", "--name-only", commit, "HEAD").splitlines()
    return all(f.startswith("stack/") or f.endswith(".md") for f in changed)


def forks(stack, fetch):
    good = True
    for name, s in stack["sources"].items():
        if fetch:
            git(name, "fetch", "-q", "--all")
        head, notes = git(name, "rev-parse", "HEAD"), []
        if git(name, "branch", "--show-current") != stack["branch"]:
            notes.append("not on " + stack["branch"])
        if head != s["commit"] and not built_from(name, s["commit"]):
            notes.append("newer than the release list")
        if git(name, "status", "--porcelain", "--ignore-submodules"):
            notes.append("changes not committed")
        if git(name, "rev-list", "@{u}..HEAD"):
            notes.append("not pushed")
        good &= not notes
        behind = git(name, "rev-list", "--count", "HEAD.." + s["upstream"]) if fetch else ""
        print(f"  {name:20} {head[:9]}  {', '.join(notes) or 'ok'}"
              + (f"  ({behind} new commits in the original project)" if behind not in ("", "0") else ""))
    return good


def read_device(d):
    """Return {part: installed version}; an empty value means it could not be read."""
    if d["kind"] == "wled":
        try:
            with urllib.request.urlopen(f"http://{d['host']}/json/info", timeout=5) as r:
                return {"wled": json.load(r)["vid"]}
        except (OSError, ValueError, KeyError):
            return {"wled": None}
    if d["kind"] == "android":
        adb, serial = d.get("adb", "adb"), d["host"] + ":5555"
        run(adb, "connect", serial)
        found = {}
        for part, package in d["apps"].items():
            m = re.search(r"versionCode=(\d+)", run(adb, "-s", serial, "shell", "dumpsys", "package", package)[1])
            found[part] = int(m[1]) if m else None
        return found
    out = run("ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=6", "root@" + d["host"],
              "for p in hyperhdr hyperion-webos; do sha256sum /proc/$(pidof $p | cut -d' ' -f1)/exe; done")[1].split("\n")
    sums = [l.split()[0] for l in out if len(l.split()) == 2]
    return dict(zip(("hyperhdr", "hyperion-webos"), sums if len(sums) == 2 else (None, None)))


def devices(stack):
    path = ROOT / "devices.json"
    if not path.exists():
        print("  no devices.json, nothing to compare")
        return True
    want = dict(stack["versions"], **{k: stack["files"][k] for k in ("hyperhdr", "hyperion-webos")})
    listed = json.loads(path.read_text())
    good = True
    with ThreadPoolExecutor(8) as pool:
        for d, found in zip(listed, pool.map(read_device, listed)):
            for part, have in found.items():
                state = "cannot be read" if have is None else "ok" if have == want[part] else "OUTDATED OR DIFFERENT"
                good &= state == "ok"
                print(f"  {d['name']:26} {part:16} {str(have or '-')[:12]:13} {state}")
    return good


def pin(stack):
    for name, s in stack["sources"].items():
        if not built_from(name, s["commit"]):
            s["commit"] = git(name, "rev-parse", "HEAD")
    stack["files"] = {n: sha(ROOT / "out" / n) for n in stack["files"]}
    LIST.write_text(json.dumps(stack, indent=2) + "\n")
    print("stack.json updated")


def bundle(stack, target):
    target.mkdir(parents=True)
    pool = {p.name: p for p in [*(HERE / "docs").iterdir(), *(HERE / "tools").iterdir(), *(ROOT / "out").iterdir()] if p.is_file()}
    pool["manifest.json"] = LIST
    wrong = [n for n, h in stack["files"].items() if sha(pool[n]) != h]
    if wrong:
        sys.exit("these files differ from stack.json: " + ", ".join(wrong))
    archive = f"Ambilight-{stack['release']}.zip"
    names = sorted(stack["archive"])
    sums = "".join(f"{sha(pool[n])}  {n}\n" for n in names)
    with zipfile.ZipFile(target / archive, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for n, data in [*((n, pool[n].read_bytes()) for n in names), ("SHA256SUMS", sums.encode())]:
            info = zipfile.ZipInfo(n, tuple(stack["date"]) + (0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = (0o755 if n in stack["programs"] else 0o644) << 16
            z.writestr(info, data)
    pool[archive] = target / archive
    for name, assets in stack["releases"].items():
        folder = target / name
        folder.mkdir()
        for a in assets:
            a = archive if a == "ARCHIVE" else a
            shutil.copy(pool[a], folder / a)
        (folder / "SHA256SUMS").write_text("".join(f"{sha(p)}  {p.name}\n" for p in sorted(folder.iterdir())))
        print(f"  {name:20} {len(assets) + 1} files")


def main():
    args = sys.argv[1:]
    stack = json.loads(LIST.read_text())
    if args[:1] == ["status"]:
        print(f"Release {stack['release']}\nForks")
        a = forks(stack, "--fetch" in args)
        print("Devices")
        b = devices(stack)
        print("Everything matches." if a and b else "Not everything matches, see above.")
        sys.exit(not (a and b))
    elif args == ["pin"]:
        pin(stack)
    elif len(args) == 2 and args[0] == "bundle":
        bundle(stack, pathlib.Path(args[1]).resolve())
    else:
        sys.exit(__doc__)


main()
