#!/usr/bin/env python3
"""
Check that every metric the dashboard queries is served by a node.

Source: bs.json (this directory) and the metrics of a running node, read from
its admin binding or from a saved copy of /v1/metrics.
Output: each queried metric the node does not serve, nonzero exit if any.

Usage:
  python3 check-metrics.py http://localhost:8080
  python3 check-metrics.py metrics.txt

Histograms are served as <name>_bucket, <name>_sum and <name>_count, and a
query may name any of them.
"""

import json
import re
import sys
import urllib.request
from pathlib import Path

DASHBOARD = Path(__file__).with_name("bs.json")
METRIC = re.compile(r"\b(?:bs|process)_[a-z0-9_]+\b")
SUFFIXES = ("_bucket", "_sum", "_count")


def queried(panels):
    names = set()
    for panel in panels:
        names |= queried(panel.get("panels", []))
        for target in panel.get("targets", []):
            names |= set(METRIC.findall(target.get("expr", "")))
    return names


def served(source):
    if re.match(r"https?://", source):
        request = urllib.request.Request(
            source.rstrip("/") + "/v1/metrics",
            headers={"Accept": "text/plain"})
        with urllib.request.urlopen(request, timeout=30) as response:
            text = response.read().decode()
    else:
        text = Path(source).read_text()

    names = set()
    for line in text.splitlines():
        if line and not line.startswith("#"):
            names.add(re.split(r"[{ ]", line, maxsplit=1)[0])
    return names


def main():
    if len(sys.argv) != 2:
        print(__doc__.strip(), file=sys.stderr)
        return 2

    dashboard = json.loads(DASHBOARD.read_text())
    available = served(sys.argv[1])
    templates = dashboard.get("templating", {}).get("list", [])
    names = queried(dashboard["panels"])
    for template in templates:
        query = template.get("query")
        if isinstance(query, dict):
            names |= set(METRIC.findall(query.get("query", "")))

    missing = sorted(name for name in names if name not in available and
        not any(name + suffix in available for suffix in SUFFIXES))

    for name in missing:
        print(name)

    print(f"{len(names) - len(missing)} of {len(names)} metrics served.",
        file=sys.stderr)
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
