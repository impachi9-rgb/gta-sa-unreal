"""Posts what grew since the last published progress to Discord #announcements.

Compares a freshly written site/progress.json (tools/progress_report.py --site) with the one committed
at a Git revision and builds one embed: functions of the exe the port cites, oracles, scenarios and
bugs fixed, each with its change. The Pages workflow (.github/workflows/pages.yml) calls it with
--old set to the progress.json the site served before the deploy; by hand:

    python tools/discord/progress_post.py --new site/progress.json --dry-run    print the embed only
    python tools/discord/progress_post.py --new site/progress.json              post it
    python tools/discord/progress_post.py --new X --check                       exit 0 if X differs
                                                                                from the old one
                                                                                (beyond the time
                                                                                stamp), 1 if not

The bot token is read as in setup.py (DISCORD_BOT_TOKEN or ~/.sa-unreal/discord-token.txt); a dry
run does not need it. Standard library only.
"""
from __future__ import annotations

import argparse
import json
import os
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from setup import REPO, TOKEN_FILE, Discord  # noqa: E402

# The progress site on GitHub Pages (the page's REPO constant names the same repository).
SITE_URL = "https://sonochiwa.github.io/gta-sa-unreal/"
# Fields that change on every run without anything having grown.
VOLATILE = {"generated"}


def load_old(ref: str, path: str) -> dict | None:
    out = subprocess.run(["git", "show", f"{ref}:{path}"], cwd=REPO, capture_output=True)
    return json.loads(out.stdout.decode("utf-8")) if out.returncode == 0 else None


def metrics(d: dict) -> list[tuple[str, int, str]]:
    c = d["coverage"]
    return [
        ("Функции exe / exe functions", c["cited"], f" из/of {c['total']:,} ({min(100.0, 100 * c['cited'] / c['total']) if c['total'] else 0.0:.1f} %)"),
        ("Оракулы (бит в бит) / Oracles (bit-exact)", d["checks"]["oracles"], ""),
        ("Сценарии / Scenarios", d["scenarios"]["count"], ""),
        ("Исправлено багов / Bugs fixed", d["bugs"].get("fixed", 0), ""),
    ]


def embed(new: dict, old: dict | None) -> tuple[dict, bool]:
    lines, grew = [], False
    old_values = [v for _, v, _ in metrics(old)] if old else [None] * 4
    for (label, value, tail), before in zip(metrics(new), old_values):
        delta = "" if before is None else f" ({value - before:+,})" if value != before else ""
        grew |= before is not None and value > before
        lines.append(f"**{label}:** {value:,}{delta}{tail}".replace(",", " "))
    since = f"с / since {old['generated']}" if old else "Первая публикация / first publication"
    return {
        "title": "Прогресс порта / Port progress",
        "url": SITE_URL,
        "description": "\n".join(lines),
        "color": 0x1D7A55,
        "footer": {"text": f"{since} · main {new['commit']}"},
    }, grew


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--new", required=True, help="the progress.json just written")
    ap.add_argument("--old-ref", default="HEAD", help="Git revision holding the last published one")
    ap.add_argument("--old-path", default="site/progress.json")
    ap.add_argument("--old", help="compare with this file instead of the one at --old-ref")
    ap.add_argument("--channel", default="announcements")
    ap.add_argument("--guild")
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--check", action="store_true", help="only say whether the data changed")
    args = ap.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")   # the embed has Cyrillic and narrow spaces

    new = json.loads(pathlib.Path(args.new).read_text(encoding="utf-8"))
    old = json.loads(pathlib.Path(args.old).read_text(encoding="utf-8")) if args.old else         load_old(args.old_ref, args.old_path)
    if args.check:
        strip = lambda d: {k: v for k, v in d.items() if k not in VOLATILE}  # noqa: E731
        changed = old is None or strip(old) != strip(new)
        print("changed" if changed else "unchanged")
        sys.exit(0 if changed else 1)

    message, grew = embed(new, old)
    if not grew and old is not None:
        print("nothing grew since the last publication; not posting")
        if args.dry_run:
            print(json.dumps(message, ensure_ascii=False, indent=1))
        return
    if args.dry_run:
        print(f"would post to #{args.channel}:")
        print(json.dumps(message, ensure_ascii=False, indent=1))
        return

    token = os.environ.get("DISCORD_BOT_TOKEN")
    if not token and TOKEN_FILE.exists():
        token = TOKEN_FILE.read_text(encoding="utf-8").strip()
    if not token:
        sys.exit(f"set DISCORD_BOT_TOKEN or put the token in {TOKEN_FILE}")
    dc = Discord(token, False)
    guilds = dc.call("GET", "/users/@me/guilds")
    guild = next((g for g in guilds if g["id"] == args.guild), None) if args.guild else \
        guilds[0] if len(guilds) == 1 else None
    if not guild:
        sys.exit("pass --guild: " + ", ".join(f"{g['id']} {g['name']}" for g in guilds))
    channel = next((c for c in dc.call("GET", f"/guilds/{guild['id']}/channels") if c["name"] == args.channel), None)
    if not channel:
        sys.exit(f"no #{args.channel} on {guild['name']}; run tools/discord/setup.py first")
    dc.call("POST", f"/channels/{channel['id']}/messages", {"embeds": [message]})
    print(f"posted to #{args.channel} on {guild['name']}")


if __name__ == "__main__":
    main()
