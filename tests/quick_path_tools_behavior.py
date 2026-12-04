"""Behaviour of the quick-path tools on throwaway trees: tools/adr_numbering.py (ADR numbers at
merge) and tools/new_oracle.py (the oracle scaffold). No git, no executable, no unicorn needed."""
from pathlib import Path
import py_compile
import shutil
import sys
import tempfile
import unittest

TOOLS = Path(__file__).resolve().parent.parent / "tools"
sys.path.insert(0, str(TOOLS))
import adr_numbering  # noqa: E402
import new_oracle  # noqa: E402

INDEX = """# Записи решений (ADR)

| ADR | Решение | Статус | Как вернуть |
|---|---|---|---|
| [0001](0001-first.ru.md) | Первое | принято | — |
| [0007](0007-seventh.ru.md) | Седьмое | принято | — |

## Как устроен порт
"""

NEW = """# ADR new-host-thing: Новый контракт | с хостом

- **Статус:** предложено
- **Дата:** 2026-12-04

## Контекст

Текст.

## Как вернуть поведение exe / выключить

Опция `-SaNoThing` или ключ `thing=0`.

## Где код
"""


class AdrNumbering(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        adr = self.root / "docs" / "adr"
        adr.mkdir(parents=True)
        (adr / "README.ru.md").write_text(INDEX, encoding="utf-8")
        (adr / "0001-first.ru.md").write_text("# ADR 0001: Первое\n", encoding="utf-8")
        (adr / "0009-ninth.ru.md").write_text("# ADR 0009: Девятое\n", encoding="utf-8")
        (adr / "new-host-thing.ru.md").write_text(NEW, encoding="utf-8")
        (adr / "new-another.ru.md").write_text("# Другое\n\nБез статуса.\n", encoding="utf-8")
        notes = self.root / "docs" / "notes"
        notes.mkdir()
        (notes / "thing.ru.md").write_text(
            "См. [ADR new-host-thing](../adr/new-host-thing.ru.md); new-host-thing-x.ru.md не трогать.\n",
            encoding="utf-8")

    def tearDown(self):
        shutil.rmtree(self.root)

    def test_numbers_titles_links_and_index(self):
        lines = []
        done = adr_numbering.number_new_adrs(self.root, log=lines.append)
        # Slugs in order, numbers after the highest in the folder (0009), not only in the index.
        self.assertEqual([(a.slug, a.number) for a in done], [("another", 10), ("host-thing", 11)])
        adr = self.root / "docs" / "adr"
        self.assertFalse(list(adr.glob("new-*")))
        self.assertEqual((adr / "0011-host-thing.ru.md").read_text(encoding="utf-8").splitlines()[0],
                         "# ADR 0011: Новый контракт | с хостом")
        self.assertEqual((adr / "0010-another.ru.md").read_text(encoding="utf-8").splitlines()[0],
                         "# ADR 0010: Другое")
        note = (self.root / "docs" / "notes" / "thing.ru.md").read_text(encoding="utf-8")
        self.assertIn("[ADR 0011](../adr/0011-host-thing.ru.md)", note)
        self.assertIn("new-host-thing-x.ru.md", note)
        index = (adr / "README.ru.md").read_text(encoding="utf-8")
        self.assertIn("| [0007](0007-seventh.ru.md) | Седьмое | принято | — |\n"
                      "| [0010](0010-another.ru.md) | Другое | предложено | — |\n"
                      "| [0011](0011-host-thing.ru.md) | Новый контракт \\| с хостом | предложено | "
                      "`-SaNoThing`, `thing=0` |\n\n## Как устроен порт", index)

    def test_dry_run_changes_nothing(self):
        before = {p: p.read_bytes() for p in self.root.rglob("*") if p.is_file()}
        adr_numbering.number_new_adrs(self.root, dry_run=True, log=lambda line: None)
        after = {p: p.read_bytes() for p in self.root.rglob("*") if p.is_file()}
        self.assertEqual(before, after)


class OracleScaffold(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        (self.root / "cmake").mkdir()
        (self.root / "CMakeLists.txt").write_text("set(SA_MONEY_EXE \"\" CACHE FILEPATH \"x\")\n",
                                                  encoding="utf-8")

    def tearDown(self):
        shutil.rmtree(self.root)

    def run_tool(self, *args):
        return new_oracle.main([*args, "--root", str(self.root)])

    def test_generates_three_files_that_parse(self):
        self.assertEqual(self.run_tool("ped_sit_down", "--address", "631030", "--header", "PedSitDown.h"), 0)
        script = self.root / "tools" / "prepare_ped_sit_down_oracle.py"
        module = (self.root / "cmake" / "PedSitDown.cmake").read_text(encoding="utf-8")
        test = (self.root / "tests" / "ped_sit_down_comparison.cpp").read_text(encoding="utf-8")
        py_compile.compile(str(script), doraise=True)
        text = script.read_text(encoding="utf-8")
        self.assertIn("FUNCTION = 0x631030", text)
        self.assertIn("from exe_oracle import", text)
        # The first line registers the module (cmake/Features.cmake's marker).
        self.assertEqual(module.splitlines()[0], "# sa-feature")
        self.assertIn("set(SA_PED_SIT_DOWN_EXE \"\" CACHE FILEPATH", module)
        self.assertIn("sa_add_oracle(ped_sit_down SCRIPT tools/prepare_ped_sit_down_oracle.py", module)
        self.assertIn('SKIP: SA_PED_SIT_DOWN_EXE is empty', module)
        self.assertIn('#include "PedSitDown.h"', test)
        self.assertIn('#include "OracleFixture.h"', test)
        # An unfilled comparison cannot pass: the port call throws until it is written.
        self.assertIn("sa::oracle::NotPorted(", test)

    def test_refuses_to_overwrite_or_collide(self):
        self.assertEqual(self.run_tool("ped_sit_down"), 0)
        self.assertEqual(self.run_tool("ped_sit_down"), 1)
        self.assertEqual(self.run_tool("money", "--name", "MoneyTwo"), 1)   # SA_MONEY_EXE is taken
        with self.assertRaises(SystemExit):
            self.run_tool("PedSitDown")
        with self.assertRaises(SystemExit):
            self.run_tool("x", "--source", "Source/SaUnreal/Private/X.cpp")

    def test_dry_run_writes_nothing(self):
        self.assertEqual(self.run_tool("ped_sit_down", "--dry-run"), 0)
        self.assertFalse((self.root / "tools").exists())


if __name__ == "__main__":
    unittest.main()
