"""Downloads (and caches) every Wikipedia page needed to build RSF27 data.

Usage: python3 -I tools/data_pipeline/fetch_all.py --cache <dir> [--stage clubs|players]
"""
import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import clubs_config  # noqa: E402
import wiki  # noqa: E402
import squads  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cache", required=True)
    ap.add_argument("--stage", default="all", choices=["clubs", "players", "all"])
    args = ap.parse_args()
    cache = wiki.PageCache(args.cache)
    clubs = clubs_config.all_clubs()

    pages = wiki.fetch_pages(cache, "en", [c["wiki"] for c in clubs])
    missing = [t for t, p in pages.items() if not p.get("text")]
    print(f"club pages: {len(pages)} fetched, missing: {missing}")
    if args.stage == "clubs":
        return

    titles = []
    for c in clubs:
        text = pages[c["wiki"]]["text"]
        for p in squads.parse_squad(text):
            if p.get("link"):
                titles.append(p["link"])
    titles = sorted(set(titles))
    print(f"player article links: {len(titles)}")
    ppages = wiki.fetch_pages(cache, "en", titles, batch=45, delay=2.0)
    have = sum(1 for p in ppages.values() if p.get("text"))
    print(f"player pages with text: {have}/{len(titles)}")


if __name__ == "__main__":
    main()
