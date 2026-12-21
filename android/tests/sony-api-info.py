"""Check public BRAVIA API metadata for one owner-specified TV. Never request images or credentials."""
import argparse
from http.client import HTTPConnection, HTTPException
from ipaddress import IPv4Address
import json
import re

# https://pro-bravia.sony.net/remote-display-control/rest-api/reference/
LIMIT = 128 * 1024


def query(address, service, method, params):
    """Use direct, bounded requests without redirection, remote error text or response dumps."""
    connection = HTTPConnection(address, 80, timeout=4)
    try:
        body = json.dumps(dict(id=1, version="1.0", method=method, params=params))
        connection.request("POST", "/sony/" + service, body, {"Content-Type": "application/json"})
        reply = connection.getresponse()
        if reply.status != 200:
            raise ValueError("Public metadata unavailable")
        raw = reply.read(LIMIT + 1)
        if len(raw) > LIMIT:
            raise ValueError("Oversized metadata")
        result = json.loads(raw)
        if result.get("id") != 1 or "error" in result:
            raise ValueError("Unrecognized response")
        return result["result"]
    finally:
        connection.close()


def inspect(address, request=query):
    """Only read the interface version when the guide lists its public method."""
    ip = IPv4Address(address)
    if not ip.is_private or ip.is_multicast or ip.is_unspecified or ip.is_reserved:
        raise ValueError("Expected a local IPv4 address")
    listing = request(str(ip), "guide", "getSupportedApiInfo", [{"services": ["system"]}])
    levels = {}
    for group in listing:
        for service in (group if isinstance(group, list) else [group]):
            if service.get("service") != "system":
                continue
            for api in service.get("apis", []):
                for version in api.get("versions", []):
                    if version.get("version") == "1.0":
                        # The Guide schema defaults an omitted authLevel to none.
                        levels[api.get("name")] = version.get("authLevel", "none")
    version = "unknown"
    if levels.get("getInterfaceInformation") == "none":
        info = request(str(ip), "system", "getInterfaceInformation", [])
        candidate = info[0].get("interfaceVersion")
        if isinstance(candidate, str) and re.fullmatch(r"[0-9]{1,3}(?:\.[0-9]{1,3}){2}", candidate):
            version = candidate
    access = levels.get("getScreenshot")
    return version, access if access in ("none", "generic", "private") else "unconfirmed"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tv", help="Local IPv4 address of your TV")
    try:
        version, level = inspect(parser.parse_args().tv)
    except (OSError, HTTPException, ValueError, LookupError, TypeError, AttributeError):
        raise SystemExit("Public BRAVIA metadata unavailable or malformed. Capture remains unverified.")
    print("Interface", version, "| getScreenshot 1.0 access level", level, "| HDMI capture untested")
