#!/usr/bin/env python3
"""Make a private, single-file R13 viewer for one or more trusted LAN hosts."""
import argparse
import html
from ipaddress import IPv4Address, IPv4Network
from pathlib import Path


def main():
    """Embed the web UI's playout code and restrict WebSockets to named devices."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--target", nargs=3, action="append", required=True,
                        metavar=("LABEL", "LAN_IP", "INSTANCE"))
    parser.add_argument("--room-target", help="Label of the living-room 58/36/25/27 layout")
    args = parser.parse_args()
    if args.room_target and sum(label == args.room_target for label, *_ in args.target) != 1:
        parser.error("Select one unique room target label")
    base = Path(__file__).resolve().parents[2]
    src = (base / "www/js/live_preview.js").read_text()
    timing, marker, _ = src.partition("$(document).ready(")
    assert marker and "class PreviewBuffer" in timing
    targets, options = [], []
    for name, host, number in args.target:
        address = IPv4Address(host)
        if not any(address in IPv4Network(net) for net in
                   ("192.168.0.0/16", "172.16.0.0/12", "10.0.0.0/8")):
            parser.error("Use a private IPv4 address")
        instance = int(number)
        if not 0 <= instance < 256:
            parser.error("Invalid instance")
        url = f"ws://{address}:8090"
        targets.append(url)
        room = ' data-room="1"' if name == args.room_target else ''
        options.append(f'<option value="{url}" data-instance="{instance}"{room}>{html.escape(name)}</option>')
    template = Path(__file__).with_suffix(".html").read_text()
    output = template.replace("{{targets}}", " ".join(targets)).replace("{{timing}}", timing)
    with args.output.open("x", encoding="utf-8") as out:
        out.write(output.replace("{{options}}", "".join(options)))


if __name__ == "__main__":
    main()
