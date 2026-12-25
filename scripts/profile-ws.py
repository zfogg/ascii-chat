#!/usr/bin/env python3
"""Print WebSocket callback timing summaries from explicit server logs."""

import argparse
from pathlib import Path
import re
import sys

CALLBACK = re.compile(r"\b(LWS_CALLBACK_[A-Z_]+):\s*$")
COUNTER = re.compile(
    r"\b(Total invocations|Avg duration|Min interval between callbacks|Max interval between callbacks): (.+)$"
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", type=Path, nargs="+", metavar="SERVER_LOG")
    args = parser.parse_args()
    status = 0
    for log in args.logs:
        callback = ""
        found = False
        try:
            with log.open(encoding="utf-8", errors="replace") as stream:
                for line in stream:
                    label = CALLBACK.search(line)
                    if label:
                        callback = label[1]
                        continue
                    counter = COUNTER.search(line)
                    if callback and counter:
                        print(f"{log}: {callback} {counter[1]}: {counter[2]}")
                        found = True
        except OSError as error:
            print(f"profile-ws: {error}", file=sys.stderr)
            status = 1
            continue
        if not found:
            print(f"profile-ws: no callback timing summary in {log}", file=sys.stderr)
            status = 1
    return status


if __name__ == "__main__":
    raise SystemExit(main())
