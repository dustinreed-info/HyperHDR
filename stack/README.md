# Keeping the stack in sync

Five forks, one release, one list. [stack.json](stack.json) holds the exact commit of every fork and the checksum of every released file.

* All work ends up on `ambilight/main` in each fork. The original main branches stay untouched, so updates from the original projects are easy to merge.
* All five forks get the same tag for a release.
* `python3 stack.py status` compares the branches and the devices with the list and changes nothing. Add `--fetch` to see what is new in the original projects.
* For a new release: merge, build, copy the files to `out/`, edit the version numbers in `stack.json`, then run `stack.py pin` and `stack.py bundle DIR`.

Put the five worktrees side by side in one folder. Your own addresses go into `devices.json` in that folder, outside every repository:

```json
[
  {"name": "TV strip", "kind": "wled", "host": "192.0.2.10"},
  {"name": "Player", "kind": "android", "host": "192.0.2.11", "apps": {"ambilight-android": "info.dustinreed.ambilight"}},
  {"name": "LG TV", "kind": "webos", "host": "192.0.2.12"}
]
```
