"""Read codec, foreground and playback categories on an authorized Android TV player."""
import argparse
import re
import subprocess


# Only return fixed categories. Exclude the resource history and other apps,
# never print session IDs, media titles or raw resource-manager output.
CHECK = r"""
pids=$(ps -A -o PID,NAME | awk '$2 ~ /^com[.]netflix[.]ninja(:|$)/ {print $1}')
dumpsys media.resource_manager | awk -v pids="$pids" '
BEGIN {split(pids,a); for(i in a) allowed[a[i]]=1}
/Process Pid override:|Event log:|Resource log:/ {exit}
/^ *Pid: [0-9]+ *$/ {active=($2 in allowed)}
active && /Name: .*dolby-vision.*decoder[.]secure$/ {vision=1}
active && $1 ~ /^secure-codec\/video-codec:/ {secure=1}
active && $1 ~ /^non-secure-codec\/video-codec:/ {other=1}
END {print "codec", secure+0, other+0, vision+0}'
dumpsys window | awk '/mCurrentFocus=.*com[.]netflix[.]ninja\// {visible=1} END {print "foreground",visible+0}'
dumpsys media_session | awk '
/package=/ {active=($0 ~ /package=com[.]netflix[.]ninja$/); enabled=0}
active && /^ *active=true/ {enabled=1}
active && enabled && /^ *state=PlaybackState .*state=PLAYING/ {play=1}
END {print "playing", play+0}'
dumpsys media_projection | awk '/\(info[.]dustinreed[.]ambilight,/ {sharing=1} END {print "sharing",sharing+0}'
pm list permissions | awk '/^permission:android[.]permission[.]READ_COLOR_ZONES$/ {zones=1} END {print "zones",zones+0}'
"""


def check_script(youtube=False):
    """Only the two known package names can enter the shell expression."""
    return CHECK.replace("netflix[.]ninja", "google[.]android[.]youtube[.]tv") if youtube else CHECK


def describe(data, youtube=False):
    """Refuse contradictory observations or incomplete Android shell output."""
    result = re.fullmatch(r"codec ([01]) ([01]) ([01])\nforeground ([01])\nplaying ([01])\nsharing ([01])\nzones ([01])", data.strip())
    if not result:
        raise ValueError("Unexpected player report")
    secure, other, vision, foreground, playing, sharing, zones = map(int, result.groups())
    app = "YouTube" if youtube else "Netflix"
    report = ["HyperHDR sharing " + ("active" if sharing else "unconfirmed"),
              "Android color-zone permission " + ("listed" if zones else "unconfirmed")]
    if not (playing and foreground):
        report.append(f"Foreground {app} playback unconfirmed")
    elif secure and not other:
        report.append(f"{app} has a secure " + ("Dolby Vision " if vision else "") + "video decoder")
    elif other and not (secure or vision):
        report.append(f"{app} has a non-secure video decoder")
    else:
        report.append(f"{app} video decoder inconclusive")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("serial", help="Already authorized player serial from adb devices")
    parser.add_argument("--youtube", action="store_true", help="Check the YouTube TV package")
    args = parser.parse_args()
    raw = subprocess.check_output(["adb", "-s", args.serial, "shell", check_script(args.youtube)], timeout=12, text=True)
    print(*describe(raw, args.youtube), sep="\n")
