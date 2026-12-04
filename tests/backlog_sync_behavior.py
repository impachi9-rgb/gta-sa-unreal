"""Behaviour of tools/sync_backlog.py's planning on synthetic coverage, without GitHub or the exe."""
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import sync_backlog as sb  # noqa: E402

ME = "maintainer"


def func(address, name, file, cited=False, size=100):
    return sb.Func(address, name, f"source/game_sa/{file}", size, cited,
                   [f"Source/SaGameCore/Private/{Path(file).stem}.cpp:1"] if cited else [])


def big_file(count=20, cited=()):
    return [func(0x500000 + i * 0x10, f"CCamera::F{i}", "Camera.cpp", i in cited) for i in range(count)]


def as_issues(actions, numbers=None):
    """What GitHub would hold after the create actions ran."""
    issues = {}
    for n, a in enumerate(a for a in actions if a.kind == "create"):
        issues[a.key] = {"number": (numbers or {}).get(a.key, n + 1), "title": a.title, "body": a.body,
                         "state": "open", "user": {"login": ME},
                         "labels": [{"name": l} for l in a.labels]}
    return issues


def plan(funcs, issues=None, bugs=None):
    return sb.plan(funcs, issues or {}, "o/r", {}, bugs)


class Planning(unittest.TestCase):
    def test_big_file_split_evenly_and_small_files_bundled(self):
        funcs = big_file(20) + [func(0x600000 + i, f"CTaskA{i}::ProcessPed", f"Tasks/TaskTypes/TaskA{i}.cpp")
                                for i in range(4)]
        actions = plan(funcs)
        creates = {a.key: a for a in actions if a.kind == "create"}
        self.assertEqual(sorted(creates), ["bundle:Tasks/TaskTypes@ped-ai#1", "file:Camera.cpp#1",
                                           "file:Camera.cpp#2"])
        self.assertEqual([len(creates[f"file:Camera.cpp#{i}"].part.funcs) for i in (1, 2)], [10, 10])
        camera = creates["file:Camera.cpp#1"]
        self.assertIn("free", camera.labels)
        self.assertIn("area:camera", camera.labels)
        self.assertIn("quick", camera.labels)
        self.assertIn("size:S", camera.labels)          # 10 x 100 bytes
        self.assertIn("<!-- sa-backlog:file:Camera.cpp#1 -->", camera.body)
        self.assertIn(sb.SITE_URL, camera.body)

    def test_cited_functions_are_not_offered(self):
        actions = plan(big_file(20, cited=range(15)))
        creates = [a for a in actions if a.kind == "create"]
        # 5 left: below BUNDLE_BELOW, so they go into the directory bundle.
        self.assertEqual([a.key for a in creates], ["bundle:game_sa@camera#1"])
        self.assertEqual(len(creates[0].part.funcs), 5)

    def test_second_run_is_idempotent_and_ticks_progress(self):
        funcs = big_file(20)
        issues = as_issues(plan(funcs))
        self.assertEqual({a.kind for a in plan(funcs, issues)}, {"keep"})
        # Two functions of part 1 get ported; someone claimed it meanwhile.
        issues["file:Camera.cpp#1"]["labels"] = [{"name": l} for l in
                                                 ("backlog", "claimed", "size:S", "area:camera", "quick")]
        funcs = big_file(20, cited={0, 1})
        actions = {a.key: a for a in plan(funcs, issues)}
        update = actions["file:Camera.cpp#1"]
        self.assertEqual(update.kind, "update")
        self.assertIn("- [x] `0x500000`", update.body)
        self.assertIn("- [ ] `0x500020`", update.body)
        self.assertIn("claimed", update.labels)       # the claim workflow's label survives
        self.assertNotIn("free", update.labels)
        # Part 2 only learns where the port now cites the file; its checklist stays unticked.
        self.assertNotIn("- [x]", actions["file:Camera.cpp#2"].body)

    def test_all_cited_closes_and_closed_is_never_reopened(self):
        issues = as_issues(plan(big_file(20)))
        actions = {a.key: a for a in plan(big_file(20, cited=range(10)), issues)}
        self.assertEqual(actions["file:Camera.cpp#1"].kind, "close")
        self.assertIn(actions["file:Camera.cpp#2"].kind, ("keep", "update"))
        issues["file:Camera.cpp#2"]["state"] = "closed"
        actions = {a.key: a for a in plan(big_file(20, cited=range(10)), issues)}
        self.assertEqual(actions["file:Camera.cpp#2"].kind, "closed")

    def test_membership_is_kept_and_new_names_get_a_new_part(self):
        issues = as_issues(plan(big_file(20)))
        funcs = big_file(20) + [func(0x500005, "CCamera::NewlyNamed", "Camera.cpp")] + \
            [func(0x500300 + i, f"CCamera::G{i}", "Camera.cpp") for i in range(8)]
        actions = {a.key: a for a in plan(funcs, issues)}
        self.assertEqual(actions["file:Camera.cpp#1"].kind, "keep")
        self.assertEqual(actions["file:Camera.cpp#3"].kind, "create")
        self.assertEqual(len(actions["file:Camera.cpp#3"].part.funcs), 9)

    def test_issues_people_wrote_are_ignored(self):
        human = {"number": 7, "title": "x", "state": "open", "user": {"login": "someone"},
                 "body": "copied <!-- sa-backlog:file:Camera.cpp#1 -->", "labels": []}
        plain = {"number": 8, "title": "y", "state": "open", "user": {"login": ME}, "body": "no marker",
                 "labels": []}
        self.assertEqual(sb.own_issues([human, plain], ME), {})

    def test_paths_and_areas(self):
        self.assertEqual(sb.classify("source/game_sa/Pipelines/CustomBuilding/X.cpp"), ("rendering", "full"))
        self.assertEqual(sb.classify("source/game_sa/Tasks/TaskTypes/TaskSimpleJump.cpp"), ("ped-ai", "quick"))
        self.assertEqual(sb.classify("source/game_sa/Entity/Vehicle/Automobile.cpp"), ("vehicles", "quick"))
        self.assertEqual(sb.classify("source/game_sa/Hud.cpp"), ("ui", "full"))
        self.assertEqual(sb.classify("source/app/securom/x.cpp")[0], "ignore")

    def test_managed_labels_replaced_others_kept(self):
        self.assertEqual(sb.wanted_labels(["backlog", "size:M", "area:audio", "full"],
                                          ["backlog", "size:S", "area:audio", "quick", "in review", "help"]),
                         ["area:audio", "backlog", "full", "help", "in review", "size:M"])


def usage(system, host=(), core=(), status=None):
    """One system of tools/core_host_usage.py's report."""
    status = status or ("wired" if host or core else "not wired")
    return {"system": system, "status": status,
            "symbols": [{"symbol": "F", "host": list(host), "core": list(core)}]}


class Consumers(unittest.TestCase):
    REPORT = [usage("Camera", host=["SaBootstrapCamera.cpp"]),
              usage("PedGroups", core=["Population"]),
              usage("Garages"),
              usage("Weather", host=["SaBootstrapWeather.cpp"], status="partly"),
              usage("Wanted", host=["SaBootstrapWanted.cpp"])]

    def consumers(self):
        return sb.Consumers(self.REPORT)

    def test_consumer_line_names_host_files_or_none(self):
        funcs = (big_file(20)
                 + [func(0x600000 + i * 0x10, f"CPedGroup::F{i}", "PedGroup.cpp") for i in range(9)]
                 + [func(0x610000 + i * 0x10, f"CGarages::F{i}", "Garages.cpp") for i in range(9)]
                 + [func(0x620000 + i * 0x10, f"CRope::F{i}", "Rope.cpp") for i in range(9)])
        actions = sb.plan(funcs, {}, "o/r", {}, None, consumers=self.consumers())
        bodies = {a.key: a.body for a in actions if a.kind == "create"}
        self.assertIn("**Consumer:** the host already calls `Camera` from `SaBootstrapCamera.cpp`",
                      bodies["file:Camera.cpp#1"])
        self.assertIn("reaches `PedGroups` through the core (`Population`", bodies["file:PedGroup.cpp#1"])
        self.assertIn("none yet: the core has `Garages`, but only tests call it", bodies["file:Garages.cpp#1"])
        self.assertIn("none yet: no core system ports this file", bodies["file:Rope.cpp#1"])
        self.assertIn("**In game:** the code is wired into the game (the host calls it from "
                      "`SaBootstrapCamera.cpp`)", bodies["file:Camera.cpp#1"])
        self.assertIn("**In game:** wired through the core", bodies["file:PedGroup.cpp#1"])
        self.assertIn("**In game:** not wired yet: only tests call `Garages`", bodies["file:Garages.cpp#1"])
        self.assertIn("**In game:** nothing of this file is ported yet", bodies["file:Rope.cpp#1"])
        ranks = {a.key: a.consumer for a in actions if a.kind == "create"}
        self.assertEqual(ranks["file:Camera.cpp#1"], sb.HOST_CALLS)
        self.assertEqual(ranks["file:Rope.cpp#1"], sb.NO_SYSTEM)
        # Without a scan the body has no Consumer line (and the test fixtures above stay as they were).
        self.assertNotIn("Consumer", plan(big_file(20))[0].body)

    def test_cited_system_found_through_the_port_files(self):
        # CWeatherThing is named after no system, but its ported functions (not in the issue any
        # more) are cited in Weather.cpp.
        funcs = [sb.Func(0x700000 + i * 0x10, f"CWeatherThing::F{i}", "source/game_sa/WeatherThing.cpp",
                         100, i < 2, ["Source/SaGameCore/Private/Weather.cpp:9"] if i < 2 else [])
                 for i in range(12)]
        consumers = self.consumers()
        part = sb.plan(funcs, {}, "o/r", {}, None, consumers=consumers)[0].part
        c = consumers.of(part)
        self.assertEqual((c.rank, c.systems, c.host), (sb.HOST_CALLS, ["Weather"], ["SaBootstrapWeather.cpp"]))

    def test_partly_wired_system_says_so(self):
        funcs = [func(0x700000 + i * 0x10, f"CWeather::F{i}", "Weather.cpp") for i in range(9)]
        body = sb.plan(funcs, {}, "o/r", {}, None, consumers=self.consumers())[0].body
        self.assertIn("**In game:** partly wired: the host calls `Weather` from `SaBootstrapWeather.cpp`", body)

    def test_closed_issue_body_refreshed_never_reopened(self):
        funcs = [sb.Func(0x610000 + i * 0x10, f"CGarages::F{i}", "source/game_sa/Garages.cpp", 100, True,
                         ["Source/SaGameCore/Private/Garages.cpp:1"]) for i in range(9)]
        old = {"number": 7, "state": "closed", "title": "t", "labels": [{"name": "backlog"}],
               "body": "<!-- sa-backlog:file:Garages.cpp#1 -->\n" + "".join(
                   f"- [x] `0x{0x610000 + i * 0x10:X}` CGarages::F{i}\n" for i in range(9))}
        action = sb.plan(funcs, {"file:Garages.cpp#1": old}, "o/r", {}, None, consumers=self.consumers())[0]
        self.assertEqual((action.kind, action.number), ("refresh", 7))
        self.assertIn("**In game:** not wired yet", action.body)
        self.assertEqual(action.labels, [])          # labels and state are left alone
        old["body"] = action.body
        again = sb.plan(funcs, {"file:Garages.cpp#1": old}, "o/r", {}, None, consumers=self.consumers())[0]
        self.assertEqual(again.kind, "keep")

    def test_host_calls_first_inside_a_tier_only(self):
        funcs = ([func(0x610000 + i * 0x10, f"CGarages::F{i}", "Garages.cpp") for i in range(9)]
                 + [func(0x620000 + i * 0x10, f"CRope::F{i}", "Rope.cpp") for i in range(9)]
                 + [func(0x630000 + i * 0x10, f"CWanted::F{i}", "Wanted.cpp") for i in range(9)])
        # All three are gameplay-tier, quick-path parts of the same size: the host-called system
        # goes first, a system only tests use next, a file with no core system last.
        order = [a.key for a in sb.plan(funcs, {}, "o/r", {}, None, consumers=self.consumers())
                 if a.kind == "create"]
        self.assertEqual({sb.tier_of(f"source/game_sa/{f}") for f in ("Garages.cpp", "Rope.cpp", "Wanted.cpp")},
                         {sb.GAMEPLAY})
        self.assertEqual(order, ["file:Wanted.cpp#1", "file:Garages.cpp#1", "file:Rope.cpp#1"])
        # Without consumers the old order (by key here) is kept.
        self.assertEqual([a.key for a in sb.plan(funcs, {}, "o/r", {}, None) if a.kind == "create"],
                         ["file:Garages.cpp#1", "file:Rope.cpp#1", "file:Wanted.cpp#1"])


BUGS = """# Баги
## Открытые баги

| № | Что видит пользователь | Статус | Что известно |
| --- | --- | --- | --- |
| 1 | Камера дрожит | открыт | ничего |
| 2 | Нет звука | исправлено, ждёт проверки | правка |
| 3 | Трава мерцает | не воспроизведён | снимок |

## Закрытые

| 4 | Старое | закрыт | давно |
"""


class Bugs(unittest.TestCase):
    def test_open_bugs_become_issues_and_fixed_ones_close(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "bugs.ru.md"
            path.write_text(BUGS, encoding="utf-8")
            bugs = sb.load_bugs(path)
        self.assertEqual(sorted(bugs), [1, 2, 3])
        actions = plan([], bugs=bugs)
        creates = {a.key: a for a in actions if a.kind == "create"}
        self.assertEqual(sorted(creates), ["bug:1", "bug:3"])
        self.assertIn("bug", creates["bug:1"].labels)
        self.assertIn("Камера дрожит", creates["bug:1"].body)
        issues = as_issues(actions)
        bugs[1].status = "исправлено, ждёт проверки"
        del bugs[3]
        kinds = {a.key: a.kind for a in plan([], issues, bugs)}
        self.assertEqual(kinds, {"bug:1": "close", "bug:3": "close"})
        # Without --bugs, bug issues are left alone.
        self.assertEqual(plan([], issues, None), [])


if __name__ == "__main__":
    unittest.main()
