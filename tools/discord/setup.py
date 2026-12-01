"""Lays out the project's Discord server through a bot: roles, categories, channels, topics and the
pinned information posts. Running it again updates what exists (by name) and edits the bot's own
posts in place, so the texts in tools/discord/posts/<lang>/ are the source of truth: one message per
post and language, English first, then Russian, then Brazilian Portuguese (LANGS).

    set DISCORD_BOT_TOKEN=...            (or the file ~/.sa-unreal/discord-token.txt;
                                          never commit it, never paste it into a chat)
    python tools/discord/setup.py --dry-run          show what would change
    python tools/discord/setup.py                    apply
    python tools/discord/setup.py --guild <id>       when the bot is on several servers
    python tools/discord/setup.py --github-webhook   also create the #github webhook; its URL is
                                                     written to build/discord-github-webhook.txt
    python tools/discord/setup.py --prune            also delete channels not in LAYOUT (never one
                                                     a person wrote in, unless --force-prune)

The bot needs Manage Roles, Manage Channels, Manage Messages and Manage Webhooks (or Administrator)
and its role above the roles it creates. Standard library only.
"""
from __future__ import annotations

import argparse
import json
import os
import pathlib
import re
import sys
import time
import urllib.error
import urllib.request

API = "https://discord.com/api/v10"
HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parent.parent
# Outside the repository, so it can never be committed.
TOKEN_FILE = pathlib.Path.home() / ".sa-unreal" / "discord-token.txt"

VIEW = 1 << 10
SEND = 1 << 11
ADD_REACTIONS = 1 << 6
EMBED_LINKS = 1 << 14
ATTACH_FILES = 1 << 15
HISTORY = 1 << 16
CONNECT = 1 << 20
SPEAK = 1 << 21
CREATE_PUBLIC_THREADS = 1 << 35
CREATE_PRIVATE_THREADS = 1 << 36
SEND_IN_THREADS = 1 << 38
MANAGE_MESSAGES = 1 << 13
MANAGE_THREADS = 1 << 34
WRITE = SEND | CREATE_PUBLIC_THREADS | CREATE_PRIVATE_THREADS | SEND_IN_THREADS

TEXT, VOICE, CATEGORY, NEWS, FORUM, MEDIA = 0, 2, 4, 5, 15, 16
# A text channel can become an announcement channel in place; a forum or media channel cannot be
# made from a text one, so such a channel is created anew and the text one is deleted, but only
# when no person wrote there (written_by_people).
CONVERTIBLE = {(TEXT, NEWS), (NEWS, TEXT)}

# Post languages in the order they appear: label in the embed, embed colour.
# Post languages: embed colour. Posts are English; a channel can name others ("langs").
LANGS = {
    "en": ("English", 0xF1C40F),
    "ru": ("Русский", 0x3498DB),
    "pt-br": ("Português (Brasil)", 0x2ECC71),
}

ROLES = [
    # name, earlier names, colour, shown separately, extra permissions
    ("Maintainer", ["SA Maintainer"], 0xE74C3C, True, MANAGE_MESSAGES | MANAGE_THREADS),
    ("Contributor", ["SA Developer"], 0x3498DB, True, 0),
]
# Roles this script made once and no longer uses; --prune deletes them.
OLD_ROLES = ["SA Tester"]

# Category -> channels. "old": earlier names, renamed in place (ids, pins and forum posts stay).
# "readonly": only Maintainers write. "private": only Maintainers see it. "posts": files in posts/
# pinned there. The whole server is the project's: with --prune every channel not listed here is
# deleted, except one where a person has written (shown instead; --force-prune deletes it too).
LAYOUT = [
    ("📌 START HERE", ["🚗 SA-UNREAL · INFO"], [
        {"name": "welcome", "old": ["sa-welcome"], "readonly": True, "posts": ["welcome"],
         "topic": "What this is and how we work"},
        {"name": "rules", "old": ["sa-rules"], "readonly": True, "posts": ["rules"],
         "topic": "Rules"},
        {"name": "announcements", "old": ["sa-announcements"], "readonly": True, "type": NEWS,
         "topic": "News, merges and progress"},
    ]),
    ("💬 COMMUNITY", ["🚗 SA-UNREAL · COMMUNITY"], [
        {"name": "general-en", "old": ["general", "sa-general"], "topic": "General chat in English"},
        {"name": "general-ru", "topic": "Общий чат на русском"},
        {"name": "general-pt", "topic": "Chat geral em português"},
        {"name": "showcase", "old": ["sa-screenshots"], "type": FORUM, "tags": ["frame", "video", "comparison"],
         "topic": "Frames and videos of the port"},
    ]),
    # Tasks and pull requests live on GitHub (issues, PRs); Discord keeps bug reports from players
    # without a GitHub account, help, and the GitHub feed.
    ("🛠 DEVELOPMENT", ["🚗 SA-UNREAL · DEV"], [
        {"name": "bugs", "old": ["sa-bug-reports"], "type": FORUM,
         "topic": "One bug per post: what, where (coordinates), how the original does it, a frame.",
         "tags": ["new", "confirmed", "in progress", "fixed", "not a bug", "like the original"],
         "reaction": "👍", "guide": {"key": "bugs-guide", "title": "How to report a bug",
                                    "old": ["How to report a bug · Как сообщить о баге · Como relatar um bug"]}},
        {"name": "help", "old": ["agents-and-tools", "sa-help"], "type": FORUM,
         "topic": "One question per post: what you ran, what you expected, what happened. Mark it solved when it is.",
         "tags": ["solved", "build", "step 0", "agent", "oracles", "game"]},
        {"name": "github", "old": ["sa-github"], "readonly": True, "webhook": True,
         "topic": "GitHub commits, pull requests and issues"},
    ]),
    ("🔊 VOICE", ["🚗 SA-UNREAL · VOICE"], [
        {"name": "Voice", "old": ["SA dev voice"], "type": VOICE},
    ]),
]
# The server's name; the bot's own name ("gta-sa-unreal bot") is set once in the developer portal
# or through PATCH /users/@me.
SERVER_NAME = "gta-sa-unreal"
# 2: members need an account older than five minutes before they can talk (cuts raid bots).
VERIFICATION_LEVEL = 2
# AutoMod: the project's legal line (no game files, no unofficial copies) kept by the server itself.
INVITE = "discord.gg/HjSBQMXbyy"
AUTOMOD = [
    {"name": "No game files or unofficial copies", "trigger_type": 1, "trigger_metadata": {
        "keyword_filter": ["*.torrent*", "*torrent*", "*rutracker*", "*mega.nz*", "*mediafire*",
                           "*gta3.img*", "*gta_int.img*", "*gta_sa.exe download*", "*repack*",
                           "*free download gta*", "*скачать gta*", "*скачать гта*", "*baixar gta*"],
        "allow_list": []},
     "message": "Game files and unofficial copies are not allowed here: everyone brings their own copy."},
    {"name": "No other server invites", "trigger_type": 1, "trigger_metadata": {
        "keyword_filter": ["*discord.gg/*", "*discord.com/invite/*"],
        "allow_list": [f"*{INVITE}*"]},
     "message": "Invites to other servers are not allowed."},
    {"name": "Spam content", "trigger_type": 3, "trigger_metadata": {},
     "message": None},
]
# Server settings: the Community rules and updates channels and where join messages go.
# A Community server must name an updates channel, a text one: #rules (read-only); #announcements
# is an announcement channel others can follow, which Discord does not accept there.
GUILD_CHANNELS = {"rules_channel_id": "rules", "public_updates_channel_id": "rules",
                  "system_channel_id": "general-en"}


class Discord:
    def __init__(self, token: str, dry: bool):
        self.token = token
        self.dry = dry

    def call(self, method: str, path: str, body=None):
        if self.dry and method != "GET":
            print(f"  would {method} {path}")
            return {"id": "dry-run", "name": (body or {}).get("name", "")}
        data = None if body is None else json.dumps(body).encode()
        while True:
            req = urllib.request.Request(API + path, data=data, method=method)
            req.add_header("Authorization", f"Bot {self.token}")
            req.add_header("User-Agent", "DiscordBot (https://discord.com, 1.0)")
            if data is not None:
                req.add_header("Content-Type", "application/json")
            try:
                with urllib.request.urlopen(req) as resp:
                    raw = resp.read()
                    return json.loads(raw) if raw else None
            except urllib.error.HTTPError as err:
                if err.code == 429:
                    wait = json.loads(err.read() or b"{}").get("retry_after", 1.0)
                    time.sleep(float(wait) + 0.1)
                    continue
                sys.exit(f"{method} {path}: HTTP {err.code} {err.read().decode(errors='replace')}")
            except (urllib.error.URLError, ConnectionError, TimeoutError) as err:
                # Resets happen on some networks; every call is safe to repeat except a POST that
                # reached the server, and the next run edits or skips what such a POST made.
                self.retries = getattr(self, "retries", 0) + 1
                if self.retries > 8:
                    sys.exit(f"{method} {path}: {err}")
                print(f"  network error ({err}); retrying")
                time.sleep(2.0)
                continue


def load_post(key: str, lang: str, channel_ids: dict[str, str] | None = None) -> list[dict]:
    """posts/<lang>/<key>.md: '# Title' starts an embed; text up to the next '# ' is its description.
    <#name> becomes a link to that channel (plain #name before the channel exists)."""
    path = HERE / "posts" / lang / f"{key}.md"
    text = path.read_text(encoding="utf-8")
    text = re.sub(r"<#([a-z0-9-]+)>",
                  lambda m: f"<#{channel_ids[m.group(1)]}>" if channel_ids and m.group(1) in channel_ids
                  else f"#{m.group(1)}", text)
    embeds, title, lines = [], None, []
    for line in text.splitlines():
        if line.startswith("# "):
            if title is not None:
                embeds.append((title, "\n".join(lines).strip()))
            title, lines = line[2:].strip(), []
        else:
            lines.append(line)
    if title is not None:
        embeds.append((title, "\n".join(lines).strip()))
    out = []
    for i, (t, d) in enumerate(embeds):
        if len(d) > 4096:
            sys.exit(f"{path}: section '{t}' is {len(d)} characters, Discord allows 4096")
        embed = {"title": t, "description": d, "color": LANGS[lang][1]}
        out.append(embed)
    if len(out) > 10 or sum(len(e["title"]) + len(e["description"]) for e in out) > 5900:
        sys.exit(f"{path}: over Discord's 10 embeds or 6000 characters a message")
    return out


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--guild")
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--github-webhook", action="store_true")
    ap.add_argument("--repost-edited", action="store_true",
                    help='post again every post that shows "(edited)", so it looks clean')
    ap.add_argument("--prune", action="store_true",
                    help="delete channels and old roles not in the layout (not ones people wrote in)")
    ap.add_argument("--force-prune", action="store_true",
                    help="with --prune, also delete channels people wrote in")
    args = ap.parse_args()
    token = os.environ.get("DISCORD_BOT_TOKEN")
    if not token and TOKEN_FILE.exists():
        token = TOKEN_FILE.read_text(encoding="utf-8").strip()
    if not token:
        sys.exit(f"set DISCORD_BOT_TOKEN or put the token in {TOKEN_FILE}")
    dc = Discord(token, args.dry_run)

    guilds = dc.call("GET", "/users/@me/guilds")
    if args.guild:
        guild = next((g for g in guilds if g["id"] == args.guild), None)
    elif len(guilds) == 1:
        guild = guilds[0]
    else:
        sys.exit("the bot is on several servers; pass --guild: " +
                 ", ".join(f"{g['id']} {g['name']}" for g in guilds))
    if not guild:
        sys.exit("the bot is not on that server")
    gid = guild["id"]
    print(f"server: {guild['name']}")

    # Roles.
    roles = {r["name"]: r for r in dc.call("GET", f"/guilds/{gid}/roles")}
    role_ids = {}
    for name, old, colour, hoist, perms in ROLES:
        body = {"name": name, "color": colour, "hoist": hoist, "mentionable": True,
                "permissions": str(perms)}
        have = next((roles[n] for n in [name, *old] if n in roles), None)
        if have:
            role_ids[name] = have["id"]
            dc.call("PATCH", f"/guilds/{gid}/roles/{have['id']}", body)
            print(f"role {name}: updated" + (f" (was {have['name']})" if have["name"] != name else ""))
        else:
            role_ids[name] = dc.call("POST", f"/guilds/{gid}/roles", body)["id"]
            print(f"role {name}: created")
    everyone = gid   # the @everyone role has the guild's id
    maint = role_ids["Maintainer"]

    def overwrites(item: dict) -> list[dict]:
        if item.get("private"):
            return [{"id": everyone, "type": 0, "allow": "0", "deny": str(VIEW)},
                    {"id": maint, "type": 0, "allow": str(VIEW | HISTORY | WRITE), "deny": "0"}]
        if item.get("readonly"):
            return [{"id": everyone, "type": 0, "allow": str(VIEW | HISTORY | ADD_REACTIONS), "deny": str(WRITE)},
                    {"id": maint, "type": 0, "allow": str(WRITE | EMBED_LINKS | ATTACH_FILES), "deny": "0"}]
        return []

    channels = dc.call("GET", f"/guilds/{gid}/channels")
    by_key = {(c["name"], c["type"]): c for c in channels}
    me = dc.call("GET", "/users/@me")

    def find(name: str, old: list[str], kind: int):
        exact = next((by_key[(n, kind)] for n in [name, *old] if (n, kind) in by_key), None)
        if exact or kind == CATEGORY:
            return exact
        # The same channel under another type: convert it in place where Discord allows that,
        # otherwise replace it while nobody has written there.
        other = next((c for c in channels if c["name"] in [name, *old] and c["type"] not in (CATEGORY,)
                      and c["type"] != kind), None)
        if not other:
            return None
        if (other["type"], kind) in CONVERTIBLE:
            if not args.dry_run:
                dc.call("PATCH", f"/channels/{other['id']}", {"type": kind})
            print(f"  #{other['name']}: type {other['type']} -> {kind}")
            return other
        if written_by_people(dc, other, me["id"]):
            sys.exit(f"#{other['name']} must become type {kind}, but people wrote there; move it by hand")
        dc.call("DELETE", f"/channels/{other['id']}")
        print(f"  #{other['name']}: deleted to be made again as type {kind}")
        return None

    channel_ids: dict[str, str] = {}
    keep: set[str] = set()
    post_jobs: list[tuple[str, list[tuple[str, str]]]] = []
    guide_jobs: list[tuple[str, dict]] = []
    for position, (cat_name, cat_old, items) in enumerate(LAYOUT):
        cat = find(cat_name, cat_old, CATEGORY)
        if cat:
            dc.call("PATCH", f"/channels/{cat['id']}", {"name": cat_name, "position": position})
        else:
            cat = dc.call("POST", f"/guilds/{gid}/channels",
                          {"name": cat_name, "type": CATEGORY, "position": position})
            print(f"category {cat_name}: created")
        keep.add(cat["id"])
        for pos, item in enumerate(items):
            kind = item.get("type", TEXT)
            body = {"name": item["name"], "type": kind, "parent_id": cat["id"], "position": pos,
                    "permission_overwrites": overwrites(item)}
            if kind in (TEXT, NEWS, FORUM, MEDIA) and item.get("topic"):
                body["topic"] = item["topic"]
            if kind in (FORUM, MEDIA):
                body["available_tags"] = [{"name": t} for t in item.get("tags", [])]
                if item.get("reaction"):
                    body["default_reaction_emoji"] = {"emoji_id": None, "emoji_name": item["reaction"]}
            ch = find(item["name"], item.get("old", []), kind)
            if ch:
                body.pop("type")
                if kind in (FORUM, MEDIA):
                    # Keep the ids of existing tags: replacing them would untag every post.
                    have = {t["name"]: t for t in ch.get("available_tags", [])}
                    body["available_tags"] = [have.get(t, {"name": t}) for t in item.get("tags", [])]
                dc.call("PATCH", f"/channels/{ch['id']}", body)
                print(f"  #{item['name']}: updated" + (f" (was #{ch['name']})" if ch["name"] != item["name"] else ""))
            else:
                ch = dc.call("POST", f"/guilds/{gid}/channels", body)
                print(f"  #{item['name']}: created")
            keep.add(ch["id"])
            channel_ids[item["name"]] = ch["id"]
            if kind in (TEXT, NEWS):
                # Language blocks in LANGS order; a channel without posts gets its old ones removed.
                langs = item.get("langs", ["en"])
                post_jobs.append((ch["id"], [(k, l) for l in langs for k in item.get("posts", [])]))
            if item.get("webhook") and args.github_webhook:
                make_webhook(dc, ch["id"])
            if kind == FORUM and item.get("guide"):
                guide_jobs.append((ch["id"], item["guide"]))

    settings = {k: channel_ids[v] for k, v in GUILD_CHANNELS.items() if v in channel_ids}
    settings["name"] = SERVER_NAME
    settings["verification_level"] = VERIFICATION_LEVEL
    if settings and not args.dry_run:
        dc.call("PATCH", f"/guilds/{gid}", settings)
        print("server settings: rules, updates and join-message channels set")
    sync_automod(dc, gid, args.dry_run)

    # Posts before pruning, so <#channel> links resolve and the new pins exist.
    for channel_id, jobs in post_jobs:
        sync_posts(dc, channel_id, jobs, me["id"], channel_ids, args.repost_edited)
    for forum_id, guide in guide_jobs:
        sync_forum_guide(dc, gid, forum_id, guide, me["id"], channel_ids, args.repost_edited)

    if args.prune:
        # Read again: the channels moved above left their old categories empty.
        if not args.dry_run:
            channels = dc.call("GET", f"/guilds/{gid}/channels")
        prune(dc, channels, keep, args.force_prune, me["id"])
        for name in OLD_ROLES:
            if name in roles:
                dc.call("DELETE", f"/guilds/{gid}/roles/{roles[name]['id']}")
                print(f"role {name}: deleted")


def written_by_people(dc: Discord, ch: dict, bot_id: str) -> bool:
    """Whether a person wrote in the channel: an ordinary non-bot message, or any forum post."""
    if ch["type"] == FORUM:
        active = dc.call("GET", f"/guilds/{ch['guild_id']}/threads/active")["threads"]
        archived = dc.call("GET", f"/channels/{ch['id']}/threads/archived/public")["threads"]
        return any(t["parent_id"] == ch["id"] and t.get("owner_id") != bot_id for t in active) or             any(t.get("owner_id") != bot_id for t in archived)
    if ch["type"] in (TEXT, 5):
        msgs = dc.call("GET", f"/channels/{ch['id']}/messages?limit=100") or []
        # Types 0 (default) and 19 (reply); join notices and system posts do not count.
        return any(not m["author"].get("bot") and m.get("type", 0) in (0, 19) for m in msgs)
    return False


def prune(dc: Discord, channels: list[dict], keep: set[str], force: bool, bot_id: str) -> None:
    # Channels first, then the categories they leave empty.
    for ch in sorted(channels, key=lambda c: c["type"] == CATEGORY):
        if ch["id"] in keep:
            continue
        if ch["type"] != CATEGORY and not force and written_by_people(dc, ch, bot_id):
            print(f"  #{ch['name']}: kept, people wrote there (--force-prune deletes it)")
            continue
        if ch["type"] == CATEGORY and any(c.get("parent_id") == ch["id"] and c["id"] in keep for c in channels):
            continue
        dc.call("DELETE", f"/channels/{ch['id']}")
        print(f"  {'category ' if ch['type'] == CATEGORY else '#'}{ch['name']}: deleted")


def same_embeds(old: list[dict], new: list[dict]) -> bool:
    """Whether a message already shows these embeds (title, text, colour), so that it is left alone
    instead of edited: an edit puts "(edited)" under the post for good."""
    def key(e):
        return (e.get("title", ""), e.get("description", ""), e.get("color"))
    return len(old) == len(new) and all(key(o) == key(n) for o, n in zip(old, new))


def sync_posts(dc: Discord, channel_id: str, jobs: list[tuple[str, str]], bot_id: str,
               channel_ids: dict[str, str], repost_edited: bool = False) -> None:
    """One message per (post, language), in the order given. A post whose text is unchanged is left
    alone; a changed one is edited in place while the channel holds exactly these posts in this
    order. Otherwise, or with repost_edited when any post shows "(edited)", the bot's posts there
    are deleted and posted again, since Discord cannot reorder messages or clear the mark."""
    # A post is recognised by being the bot's pinned message with embeds, and told apart by its
    # first embed's title (titles differ within a channel). Unpinned bot messages, such as the
    # progress posts in #announcements, are never touched.
    existing: list[dict] = []   # the bot's pinned posts, oldest first
    if channel_id != "dry-run":
        messages = dc.call("GET", f"/channels/{channel_id}/messages?limit=100") or []
        remove_pin_notices(dc, channel_id, messages, bot_id)
        existing = [m for m in reversed(messages)
                    if m["author"]["id"] == bot_id and m.get("embeds") and m.get("pinned")]
    bodies = [load_post(key, lang, channel_ids) for key, lang in jobs]
    in_place = [m["embeds"][0].get("title", "") for m in existing] == [e[0]["title"] for e in bodies]
    if any(m["embeds"][0].get("footer") for m in existing):
        in_place = False   # posts from before the titles were the key: post them again once
    if repost_edited and any(m.get("edited_timestamp") for m in existing):
        in_place = False
    # A changed text is posted again rather than edited: an edit leaves "(edited)" under the post
    # for good, and the owner wants the info posts clean.
    if in_place and any(not same_embeds(m["embeds"], e) for m, e in zip(existing, bodies)):
        in_place = False
    if in_place:
        for (key, lang), msg, embeds in zip(jobs, existing, bodies):
            if same_embeds(msg["embeds"], embeds):
                continue
            dc.call("PATCH", f"/channels/{channel_id}/messages/{msg['id']}",
                    {"embeds": embeds, "allowed_mentions": {"parse": []}})
            print(f"    post {key}.{lang}: edited")
        return
    for msg in existing:
        dc.call("DELETE", f"/channels/{channel_id}/messages/{msg['id']}")
        print(f"    post '{msg['embeds'][0].get('title', '')}': deleted (posted again)")
    for (key, lang), embeds in zip(jobs, bodies):
        msg = dc.call("POST", f"/channels/{channel_id}/messages", {"embeds": embeds, "allowed_mentions": {"parse": []}})
        dc.call("PUT", f"/channels/{channel_id}/pins/{msg['id']}")
        print(f"    post {key}.{lang}: posted and pinned")
    if channel_id != "dry-run" and jobs:
        remove_pin_notices(dc, channel_id, dc.call("GET", f"/channels/{channel_id}/messages?limit=50") or [], bot_id)


def sync_automod(dc: Discord, gid: str, dry: bool) -> None:
    """AUTOMOD rules by name: created when missing, updated otherwise; other rules are left alone."""
    have = {r["name"]: r for r in (dc.call("GET", f"/guilds/{gid}/auto-moderation/rules") if not dry else [])}
    for rule in AUTOMOD:
        action = {"type": 1}
        if rule["message"]:
            action["metadata"] = {"custom_message": rule["message"]}
        body = {"name": rule["name"], "event_type": 1, "trigger_type": rule["trigger_type"],
                "actions": [action], "enabled": True}
        if rule["trigger_metadata"]:
            body["trigger_metadata"] = rule["trigger_metadata"]
        if dry:
            print(f"  automod '{rule['name']}': would sync")
        elif rule["name"] in have:
            body.pop("trigger_type")
            dc.call("PATCH", f"/guilds/{gid}/auto-moderation/rules/{have[rule['name']]['id']}", body)
            print(f"  automod '{rule['name']}': updated")
        else:
            dc.call("POST", f"/guilds/{gid}/auto-moderation/rules", body)
            print(f"  automod '{rule['name']}': created")


PINNED_THREAD = 1 << 1   # channel flag PINNED: the post stays on top of its forum


def sync_forum_guide(dc: Discord, gid: str, forum_id: str, guide: dict, bot_id: str,
                     channel_ids: dict[str, str], repost_edited: bool = False) -> None:
    """A pinned forum post written by the bot: its title, and one embed per language from
    posts/<lang>/<key>.md, English first. Found again by its title; its first message is edited."""
    embeds = [e for lang in guide.get("langs", ["en"]) for e in load_post(guide["key"], lang, channel_ids)]
    if sum(len(e["title"]) + len(e["description"]) for e in embeds) > 5900:
        sys.exit(f"posts/*/{guide['key']}.md: over Discord's 6000 characters a message")
    body = {"embeds": embeds, "allowed_mentions": {"parse": []}}
    if forum_id == "dry-run":
        print(f"    guide '{guide['title']}': would be posted")
        return
    threads = [t for t in dc.call("GET", f"/guilds/{gid}/threads/active")["threads"] if t["parent_id"] == forum_id]
    threads += dc.call("GET", f"/channels/{forum_id}/threads/archived/public")["threads"]
    titles = [guide["title"], *guide.get("old", [])]
    thread = next((t for t in threads if t["name"] in titles and t.get("owner_id") == bot_id), None)
    if thread:
        starter = dc.call("GET", f"/channels/{thread['id']}/messages/{thread['id']}")
        if repost_edited and starter.get("edited_timestamp"):
            # The starter message of a forum post cannot be posted again: the post is made anew.
            dc.call("DELETE", f"/channels/{thread['id']}")
            print(f"    guide '{guide['title']}': deleted (posted again)")
            thread = None
        elif not same_embeds(starter.get("embeds", []), embeds):
            dc.call("PATCH", f"/channels/{thread['id']}/messages/{thread['id']}", body)
            print(f"    guide '{guide['title']}': edited")
        if thread and thread["name"] != guide["title"]:
            dc.call("PATCH", f"/channels/{thread['id']}", {"name": guide["title"]})
    if not thread:
        thread = dc.call("POST", f"/channels/{forum_id}/threads", {"name": guide["title"], "message": body})
        print(f"    guide '{guide['title']}': posted")
    dc.call("PATCH", f"/channels/{thread['id']}", {"flags": PINNED_THREAD, "archived": False})


PIN_NOTICE = 6  # message type CHANNEL_PINNED_MESSAGE: "<bot> pinned a message to this channel"


def remove_pin_notices(dc: Discord, channel_id: str, messages: list[dict], bot_id: str) -> None:
    """Deletes the system notices Discord posts when the bot pins a post (needs Manage Messages)."""
    notices = [m for m in messages if m.get("type") == PIN_NOTICE and m["author"]["id"] == bot_id]
    for m in notices:
        dc.call("DELETE", f"/channels/{channel_id}/messages/{m['id']}")
    if notices:
        print(f"    {len(notices)} pin notices deleted")


def make_webhook(dc: Discord, channel_id: str) -> None:
    hooks = dc.call("GET", f"/channels/{channel_id}/webhooks") if channel_id != "dry-run" else []
    hook = next((h for h in hooks if h.get("name") == "GitHub"), None)
    if not hook:
        hook = dc.call("POST", f"/channels/{channel_id}/webhooks", {"name": "GitHub"})
    if dc.dry:
        return
    out = REPO / "build" / "discord-github-webhook.txt"
    out.parent.mkdir(exist_ok=True)
    out.write_text(f"https://discord.com/api/webhooks/{hook['id']}/{hook['token']}/github\n", encoding="utf-8")
    print(f"    webhook: URL for GitHub (Settings > Webhooks, content type application/json) in {out}")


if __name__ == "__main__":
    main()
