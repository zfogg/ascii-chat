"""Send once. Never retry an ambiguous Pushover POST."""

import json
import os
import urllib.parse
import urllib.request


def send(title, message, portal):
    payload = urllib.parse.urlencode(
        dict(
            token=os.environ["PUSHOVER_TOKEN"],
            user=os.environ["PUSHOVER_USER"],
            title=title,
            message=message,
            url=portal,
            url_title="Approve in SignPath",
        )
    ).encode()
    with urllib.request.urlopen(
        "https://api.pushover.net/1/messages.json", payload, timeout=10
    ) as response:
        result = json.load(response)
        if result.get("status") != 1 or not result.get("request"):
            raise RuntimeError("Pushover rejected the message")
        print("Pushover accepted", result["request"])
        return result["request"]


if __name__ == "__main__":
    send(
        "[TEST] ascii-chat Windows signing",
        "Delivery test only. No request or approval needed.",
        "https://app.signpath.io/",
    )
