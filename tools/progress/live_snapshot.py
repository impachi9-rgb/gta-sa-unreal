"""Writes site/live.json: the GitHub numbers the progress page shows live (PRs, claimable issues,
recent merges), counted at deploy time by .github/workflows/pages.yml with the workflow's token.

The page asks the GitHub API itself from the browser; without a token that is 60 requests an hour
per address, so when the browser is rate-limited the page falls back to this snapshot (at most a
day old: Pages redeploys daily). Same fields as loadLive() in tools/progress/page.html.

Usage: python tools/progress/live_snapshot.py OWNER/REPO site/live.json   (token: GH_TOKEN)
"""
from __future__ import annotations

from datetime import datetime, timezone
import json
import os
from pathlib import Path
import sys
import urllib.parse
import urllib.request


def get(path: str, token: str):
    request = urllib.request.Request("https://api.github.com" + path, headers={
        "Accept": "application/vnd.github+json", "User-Agent": "sa-unreal-pages",
        **({"Authorization": f"Bearer {token}"} if token else {})})
    with urllib.request.urlopen(request, timeout=30) as response:
        return json.load(response)


def main() -> int:
    repo, out = sys.argv[1], Path(sys.argv[2])
    token = os.environ.get("GH_TOKEN", "")

    def count(query: str) -> int:
        q = urllib.parse.quote(f"repo:{repo} {query}")
        return get(f"/search/issues?per_page=1&q={q}", token)["total_count"]

    try:
        closed = get(f"/repos/{repo}/pulls?state=closed&sort=updated&direction=desc&per_page=50", token)
        merged = sorted((p for p in closed if p.get("merged_at")), key=lambda p: p["merged_at"], reverse=True)
        data = {
            "openPr": count("is:pr is:open"), "mergedPr": count("is:pr is:merged"),
            "free": count("is:issue is:open label:free"), "claimed": count("is:issue is:open label:claimed"),
            "review": count('is:issue is:open label:"in review"'),
            "merges": [{"n": p["number"], "title": p["title"], "url": p["html_url"],
                        "who": (p.get("user") or {}).get("login", ""), "at": p["merged_at"]} for p in merged[:10]],
            "at": datetime.now(timezone.utc).isoformat(timespec="seconds"),
        }
    except Exception as error:  # the deploy must not fail because the snapshot did
        print(f"live snapshot skipped: {error}")
        return 0
    out.write_text(json.dumps(data, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    print(f"live snapshot: {data['openPr']} open PRs, {data['free']} free issues -> {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
