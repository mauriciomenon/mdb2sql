#!/usr/bin/env python3
# /// script
# requires-python = ">=3.10"
# ///
"""Fails when a test, or an assert in a test file, disappears between two git trees.

Global original: %USERPROFILE%\\git\\.clawness\\tools\\trava_remocao_testes (owner 2026-12-14). Each repository keeps a copy
(CI only runs what is inside the repository) and runs it in CI and as a pre-commit hook.

Owner rule: a fix never deletes an earlier fix or test, and a tool checks it, not an agent's memory. A removal the
owner ordered is accepted when the approvals file (--approvals, default docs/development/approved-test-removals.md)
names the test or the file.

Test names: C/C++ (Catch2/doctest TEST_CASE and SCENARIO, GoogleTest TEST/TEST_F/TEST_P, QtTest slots), QML
(function test_), Python (def test_), Go (func TestX/BenchmarkX/FuzzX), Rust (fn after #[test]), Zig (test "name"),
JS/TS (it/test with a string). Asserts per test file: REQUIRE/CHECK/EXPECT_/ASSERT_/QCOMPARE/QVERIFY, compare/verify,
assert/self.assert*/pytest.raises, t.Error/t.Fatal/require./assert., assert!/assert_eq!, testing.expect, expect(.
A Rust source outside the test folders counts only its #[cfg(test)] and #[test] items; Zig counts std.testing under any
name the file gives it. A test name gone from one file counts as moved only when the same change adds it to another
test file of the same language. Only the approval lines the change itself adds count.

Usage:
  trava_remocao_testes.py --base <rev> [--head <rev>]   compare two commits (CI)
  trava_remocao_testes.py --staged [--base HEAD]        compare the staged files with HEAD (pre-commit)
  trava_remocao_testes.py --hook                        agent PreToolUse hook (owner 2026-12-14): reads the hook JSON on stdin,
                                              works out the test file as the Edit/Write/MultiEdit would leave it,
                                              compares it and the other changed files on disk with HEAD, and blocks
                                              the edit (exit 2, reason on stderr) when it drops a test or an assert
  trava_remocao_testes.py --self-test
"""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

DEFAULT_APPROVALS = "docs/development/approved-test-removals.md"
HOOK_TOOLS = ("Edit", "Write", "MultiEdit")
HOOK_BLOCK_EXIT = 2  # Claude Code and Codex: exit 2 blocks the tool call and hands stderr to the agent

CPP_SUFFIXES = (".cpp", ".cc", ".cxx", ".c", ".h", ".hpp", ".hh")
JS_SUFFIXES = (".js", ".jsx", ".ts", ".tsx", ".mjs", ".cjs", ".mts", ".cts")
TEST_DIRS = ("tests/", "test/", "__tests__/", "spec/")

# 2026-12-15 (SonarCloud python:S8786 on the mdb2sql copy): "\s*(?:\(\s*)?" instead of "\s*\(?\s*", which could
# backtrack in O(n^2) over a run of spaces.
CPP_CASE = re.compile(r'\b(?:TEST_CASE|SCENARIO|TEST_CASE_METHOD\s*\(\s*\w+\s*,)\s*(?:\(\s*)?"((?:[^"\\]|\\.)*)"')
GTEST_CASE = re.compile(r"\b(?:TEST|TEST_F|TEST_P|TYPED_TEST)\s*\(\s*(\w+)\s*,\s*(\w+)\s*\)")
QT_SLOTS_START = re.compile(r"^(\s*)(?:private|public|protected)\s+(?:slots|Q_SLOTS)\s*:")
QT_SECTION_END = re.compile(r"^\s*(?:(?:private|public|protected)\s*:|signals\s*:|Q_SIGNALS\s*:)")
# The "};" that closes the class: no deeper than the slots line (a lambda or a local struct inside a slot body is
# deeper and must not end the section; 2026-12-15, SSA PR #19: a lambda "};" made every later slot look removed).
QT_CLASS_END = re.compile(r"^(\s*)};")
QT_SLOT = re.compile(r"^\s*void\s+(\w+)\s*\(\s*\)")
QML_TEST = re.compile(r"\bfunction\s+(test_\w+)\s*\(")
PY_TEST = re.compile(r"^\s*(?:async\s+)?def\s+(test_\w+)\s*\(", re.MULTILINE)
GO_TEST = re.compile(r"^func\s+((?:Test|Benchmark|Fuzz)\w*)\s*\(", re.MULTILINE)
RUST_TEST_ATTR = re.compile(r"^\s*#\[(?:[\w:]+::)?test\b")
RUST_FN = re.compile(r"^\s*(?:pub\s+)?(?:async\s+)?fn\s+(\w+)")
RUST_TEST_ITEM = re.compile(r"#\[(?:cfg\((?:all\()?\s*test\b[^\]]*\)|(?:[\w:]+::)?test)\]")
ZIG_TEST = re.compile(r'^\s*test\s+"((?:[^"\\]|\\.)*)"', re.MULTILINE)
ZIG_TESTING_ALIAS = re.compile(r"\bconst\s+(\w+)\s*=\s*std\.testing\s*;")
JS_TEST = re.compile(r"""\b(?:it|test)(?:\.(?:only|skip|concurrent|each\([^)]*\)))?\s*\(\s*(['"`])((?:(?!\1).)*)\1""")

ASSERTS = {
    "cpp": re.compile(
        r"\b(?:REQUIRE|CHECK|REQUIRE_FALSE|CHECK_FALSE|REQUIRE_THAT|CHECK_THAT|REQUIRE_THROWS\w*|CHECK_THROWS\w*"
        r"|REQUIRE_NOTHROW|CHECK_NOTHROW|STATIC_REQUIRE|EXPECT_\w+|ASSERT_\w+|QCOMPARE|QVERIFY\w*|QTRY_COMPARE\w*"
        r"|QTRY_VERIFY\w*)\s*\("
    ),
    "qml": re.compile(r"\b(?:compare|verify|tryCompare|tryVerify|fuzzyCompare)\s*\("),
    "py": re.compile(r"(?:^|\s)assert\b|\bself\.assert\w+\s*\(|\bpytest\.raises\s*\(", re.MULTILINE),
    "go": re.compile(r"\bt\.(?:Error|Errorf|Fatal|Fatalf|Fail|FailNow)\s*\(|\b(?:require|assert)\.\w+\s*\("),
    "rust": re.compile(r"\b(?:assert|assert_eq|assert_ne|debug_assert\w*)!\s*\("),
    "zig": re.compile(r"\b(?:std\.)?testing\.expect\w*\s*\("),
    "js": re.compile(r"\bexpect\s*\(|\bassert(?:\.\w+)?\s*\("),
}


def language(path: str) -> str | None:
    name = path.rsplit("/", 1)[-1].lower()  # Windows: Tests/A.CPP is a C++ test file too
    if name.endswith(CPP_SUFFIXES):
        return "cpp"
    if name.endswith(".qml"):
        return "qml"
    if name.endswith(".py"):
        return "py"
    if name.endswith(".go"):
        return "go"
    if name.endswith(".rs"):
        return "rust"
    if name.endswith(".zig"):
        return "zig"
    if name.endswith(JS_SUFFIXES):
        return "js"
    return None


def in_test_dir(path: str) -> bool:
    path = path.lower()
    return path.startswith(TEST_DIRS) or any(f"/{d}" in path for d in TEST_DIRS)


def is_test_file(path: str) -> bool:
    """A file whose tests and asserts the guard follows. Letter case does not matter (Windows paths)."""
    lang = language(path)
    name = path.rsplit("/", 1)[-1].lower()
    if lang is None:
        return False
    if lang == "qml":
        return name.startswith("tst_") or in_test_dir(path)
    if lang == "py":
        return name.startswith("test_") or name.endswith("_test.py") or in_test_dir(path)
    if lang == "go":
        return name.endswith("_test.go")
    if lang in ("rust", "zig"):
        return True  # tests live inside source files too (#[test], test "name")
    if lang == "js":
        return ".test." in name or ".spec." in name or in_test_dir(path)
    return in_test_dir(path)


def rust_test_items(text: str) -> str:
    """The test items of a Rust source (#[cfg(test)] and #[test], as in a tests.rs that mod.rs pulls in with
    #[cfg(test)] mod tests;), each cut where its braces close (an item ended by ";" has none)."""
    # shortcut: a lone "{" or "}" in a string, or a ";" in a comment between the attribute and its item, moves the
    # cut; a lexer if that ever happens
    parts = []
    found = RUST_TEST_ITEM.search(text)
    while found:
        start = found.start()
        brace, semi = text.find("{", start), text.find(";", start)
        end = found.end()  # an item ended by ";" (use, const, mod x;) holds no assert
        if brace >= 0 and not 0 <= semi < brace:
            depth, end = 0, len(text)
            for i in range(brace, len(text)):
                depth += {"{": 1, "}": -1}.get(text[i], 0)
                if depth == 0:
                    end = i + 1
                    break
            parts.append(text[start:end])
        found = RUST_TEST_ITEM.search(text, end)
    return "\n".join(parts)


def assert_text(path: str, text: str) -> str:
    """The part of a test file whose asserts count. Rust sources hold production asserts too: outside the test folders
    only the #[cfg(test)] items count (Zig counts std.testing.expect, which only tests call)."""
    return rust_test_items(text) if language(path) == "rust" and not in_test_dir(path) else text


def test_names(path: str, text: str) -> set[str]:
    lang = language(path)
    if lang == "qml":
        return set(QML_TEST.findall(text))
    if lang == "py":
        return set(PY_TEST.findall(text))
    if lang == "go":
        return set(GO_TEST.findall(text))
    if lang == "zig":
        return set(ZIG_TEST.findall(text))
    if lang == "js":
        return {match[1] for match in JS_TEST.findall(text)}
    names: set[str] = set()
    if lang == "rust":
        pending = False
        for line in text.splitlines():
            if RUST_TEST_ATTR.match(line):
                pending = True
            elif pending and (fn := RUST_FN.match(line)):
                names.add(fn.group(1))
                pending = False
        return names
    names |= set(CPP_CASE.findall(text))
    names |= {f"{suite}.{case}" for suite, case in GTEST_CASE.findall(text)}
    in_slots = False
    slots_indent = 0
    for line in text.splitlines():
        if start := QT_SLOTS_START.match(line):
            in_slots, slots_indent = True, len(start.group(1))
        elif QT_SECTION_END.match(line) or (
            (end := QT_CLASS_END.match(line)) and len(end.group(1)) <= slots_indent
        ):
            in_slots = False
        elif in_slots and (slot := QT_SLOT.match(line)):
            names.add(slot.group(1))
    return names


def assert_count(path: str, text: str) -> int:
    lang = language(path)
    if lang is None:
        return 0
    text = assert_text(path, text)
    count = len(ASSERTS[lang].findall(text))
    if lang == "zig":  # std.testing under another name too (const t = std.testing;)
        for alias in set(ZIG_TESTING_ALIAS.findall(text)) - {"testing"}:
            count += len(re.findall(rf"(?<![\w.]){re.escape(alias)}\.expect\w*\s*\(", text))
    return count


def added_lines(before: str, after: str) -> str:
    """The approvals this change writes: an approval names one removal, it does not waive a test or a file for good."""
    old = set(before.splitlines())
    return "\n".join(line for line in after.splitlines() if line not in old)


BACKTICK_SPAN = re.compile(r"`([^`\n]+)`")


def is_approved(item: str, approvals: str) -> bool:
    """An approval names the test or the file whole: approving TestCase_data does not approve TestCase, nor does
    tests/a.cpp.bak approve tests/a.cpp (2026-12-15, SSA PR #19 review: the check was a substring). A name between
    backticks must match whole: `loads data` does not approve the test "loads" (2026-12-15, mdb2sql review). An empty
    name (TEST_CASE("")) is never approved: the pattern would match without reading any text (2026-12-15, cubic)."""
    if not item:
        return False
    if item in BACKTICK_SPAN.findall(approvals):
        return True
    # shortcut: outside backticks a name ends at a space, so plain "loads data" still approves "loads"; the approvals
    # file asks for names between backticks, a stricter rule if plain names show up there
    bare = BACKTICK_SPAN.sub(" ", approvals)
    return re.search(rf"(?<![\w./\\-]){re.escape(item)}(?![\w/\\-]|\.\w)", bare) is not None


# core.quotePath=false: a test path with letters outside ASCII comes whole, not quoted with octal escapes that
# is_test_file would not recognize (2026-12-15, SSA PR #19 review).
GIT = ("git", "-c", "core.quotePath=false")


def git(*args: str) -> str:
    return subprocess.run(
        [*GIT, *args], check=True, capture_output=True, text=True, encoding="utf-8", errors="replace"
    ).stdout


def file_at(rev: str | None, path: str) -> str:
    # rev None = the staged copy (index). A file missing at that revision (added or deleted) reads as empty.
    # --end-of-options: a revision from the command line that starts with "-" is never read as a git option
    # (2026-12-15, SonarCloud python:S8705 on the mdb2sql copy).
    spec = f":{path}" if rev is None else f"{rev}:{path}"
    result = subprocess.run(
        [*GIT, "show", "--end-of-options", spec],
        check=False,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    return result.stdout if result.returncode == 0 else ""


def file_on_disk(path: str) -> str:
    # The working tree copy (hook mode, run from the repository root); a missing file reads as empty.
    file = Path(path)
    return file.read_text(encoding="utf-8", errors="replace") if file.is_file() else ""


def diff_pair(line: str) -> tuple[str, str]:
    """(old, new) of one `git diff --name-status -M` line; a side that is no test file is "" (a test file renamed to a
    non-test name counts as deleted, and the reverse as added)."""
    fields = line.split("\t")
    status, first = fields[0], fields[1]
    later = fields[2] if status.startswith("R") else ("" if status == "D" else first)
    return (first if status != "A" and is_test_file(first) else "", later if is_test_file(later) else "")


def changed_test_files(base: str, head: str | None, worktree: bool = False) -> list[tuple[str, str]]:
    """(old path, new path) of the test files added, modified, renamed or deleted between base and head ("" = none).
    head None = the staged files; worktree = the files on disk, untracked test files included."""
    target = [base] if worktree else ["--cached", base] if head is None else [base, head]
    if target[0] == "--cached":
        target = ["--cached", "--end-of-options", *target[1:]]
    else:
        target = ["--end-of-options", *target]
    pairs = []
    for line in git("diff", "--name-status", "-M", "--diff-filter=ADMR", *target).splitlines():
        old, new = diff_pair(line)
        if old or new:
            pairs.append((old, new))
    if worktree:
        pairs += [
            ("", path) for path in git("ls-files", "--others", "--exclude-standard").splitlines() if is_test_file(path)
        ]
    return pairs


def find_removals(
    base_files: dict[str, str],
    head_files: dict[str, str],
    pairs: list[tuple[str, str]],
    approvals: str,
    only: str | None = None,
) -> list[str]:
    # only: report just the pair that holds this path (hook mode); the other pairs still count as move targets
    # a name gone from one file is moved only if this change adds it to another test file: the same name already in
    # an unchanged file does not hide the removal
    # 2026-12-18 (cubic review of SSA PR #22): a rename that changes the language is a deleted file plus a new one, so
    # it neither joins one pool nor compares the asserts of two languages
    pairs = [
        split
        for old, new in pairs
        for split in (((old, ""), ("", new)) if old and new and language(old) != language(new) else ((old, new),))
    ]
    names = {
        (old, new): (
            test_names(old, base_files.get(old, "")) if old else set(),
            test_names(new, head_files.get(new, "")) if new else set(),
        )
        for old, new in pairs
    }
    # a move stays in one language: a twin test of another stack with the same name is no move
    moved_in = {(language(new), name) for (_old, new), (before, after) in names.items() for name in after - before}
    # Asserts that leave with a moved test are paid by what the files receiving moved tests gained (2026-12-15, SSA
    # PR #19 review: moving a test to another file counted as a loss in the file it left). Only the files that received
    # the names THIS file lost pay: a brand-new test elsewhere does not (2026-12-15, mdb2sql review), nor what another
    # move into another file gained (2026-12-15, agy/codex audit: one bucket per language mixed two moves).
    # shortcut: the count is per file, so a new test added to the same receiving file still pays; per-test asserts
    # if that ever hides a removal
    moved_out = {
        (language(old), name) for (old, _new), (before, after) in names.items() if old for name in before - after
    }
    received = {
        new: {(language(new), name) for name in after - before} for (_old, new), (before, after) in names.items() if new
    }
    # 2026-12-16 (mdb2sql PR 35): files joined by moves share one pool. In a chain A -> B -> C the net gain of B hid
    # what it received from A (it also sent tests to C), and A's moved asserts counted as lost
    group: dict[str, str] = {}

    def root(path: str) -> str:
        while group.get(path, path) != path:
            path = group[path]
        return path

    for (old, new), (before, after) in names.items():
        if old and new:
            group[root(new)] = root(old)  # a renamed file is one file
        if old:
            gone = {(language(old), name) for name in before - after}
            for receiver, got in received.items():
                if got & gone:
                    group[root(receiver)] = root(old)
    gained: dict[str, int] = {}
    for old, new in names:
        if new and received[new] & moved_out:
            delta = assert_count(new, head_files.get(new, "")) - (
                assert_count(old, base_files.get(old, "")) if old else 0
            )
            gained[root(new)] = gained.get(root(new), 0) + max(0, delta)
    problems = []
    for old, new in pairs:
        if only is not None and only not in (old, new):
            continue
        before, after = names[(old, new)]
        removed = before - after
        for name in sorted(removed):
            if (language(old), name) not in moved_in and not is_approved(name, approvals):
                problems.append(f"teste removido ou renomeado: {name} ({old})")
        if not old:
            continue
        lost = assert_count(old, base_files.get(old, "")) - (assert_count(new, head_files.get(new, "")) if new else 0)
        if lost > 0 and removed and all((language(old), name) in moved_in for name in removed):
            paid = min(lost, gained.get(root(old), 0))
            gained[root(old)] = gained.get(root(old), 0) - paid
            lost -= paid
        if lost > 0 and not is_approved(old, approvals) and not is_approved(new or old, approvals):
            problems.append(f"{lost} assert(s) a menos em {new or old}")
    return problems


def proposed_text(tool: str, tool_input: dict, current: str) -> str | None:
    """The file text after the edit the agent asks for; None when the edit cannot apply (the tool itself fails)."""
    if tool == "Write":
        return tool_input.get("content", "")
    text = current
    for edit in tool_input.get("edits", []) if tool == "MultiEdit" else [tool_input]:
        # the file is read with universal newlines, so a CRLF in the edit must match its LF
        old = edit.get("old_string", "").replace("\r\n", "\n")
        new = edit.get("new_string", "").replace("\r\n", "\n")
        if not old or old not in text:
            return None
        text = text.replace(old, new) if edit.get("replace_all") else text.replace(old, new, 1)
    return text


def repo_path(file: Path) -> tuple[Path, str] | None:
    """The git top level of a file and the file path inside it; None outside a git repository."""
    top = subprocess.run(
        ["git", "-C", str(file.parent), "rev-parse", "--show-toplevel"], check=False, capture_output=True, text=True
    )
    if top.returncode != 0:
        return None
    root = Path(top.stdout.strip()).resolve()
    try:
        return root, file.resolve().relative_to(root).as_posix()
    except ValueError:
        return None


def hook_edits_test_file(raw: bytes) -> bool:
    """Whether a hook payload asks to edit a test file; False when the payload cannot be read. Never raises."""
    try:
        tool_input = json.loads(raw.decode("utf-8")).get("tool_input") or {}
        # a Windows path read on Linux (CI, WSL) keeps its backslashes in Path.as_posix(): turn them by hand
        path = str(tool_input.get("file_path") or "").replace("\\", "/")
    except (ValueError, AttributeError):
        return False
    # 2026-12-16 (review of 2026-12-15): the path counts from the repository root, as in hook(), so a repository
    # inside a folder named tests/ is not all test files; when git cannot say, the whole path counts.
    try:
        located = repo_path(Path(path)) if path else None
    except (OSError, RuntimeError, ValueError):
        located = None
    return is_test_file(located[1] if located else path)


def hook(raw: bytes) -> int:
    payload = json.loads(raw.decode("utf-8"))
    tool, tool_input = payload.get("tool_name", ""), payload.get("tool_input") or {}
    if tool not in HOOK_TOOLS or not tool_input.get("file_path"):
        return 0
    file = Path(tool_input["file_path"])
    located = repo_path(file)
    if located is None:
        return 0  # outside a git repository there is no HEAD to compare with
    root, rel = located
    if not is_test_file(rel):
        return 0
    after = proposed_text(tool, tool_input, file_on_disk(str(file)))
    if after is None:
        return 0
    os.chdir(root)
    pairs = changed_test_files("HEAD", None, worktree=True)
    if not any(rel in pair for pair in pairs):
        pairs.append((rel if file_at("HEAD", rel) else "", rel))
    base_files = {old: file_at("HEAD", old) for old, _ in pairs if old}
    head_files = {new: file_on_disk(new) for _, new in pairs if new} | {rel: after}
    approvals = added_lines(file_at("HEAD", DEFAULT_APPROVALS), file_on_disk(DEFAULT_APPROVALS))
    problems = find_removals(base_files, head_files, pairs, approvals, only=rel)
    if not problems:
        return 0
    lines = [f"trava_remocao_testes: esta edicao de {rel} tira teste ou assert sem ordem do dono em {DEFAULT_APPROVALS}:"]
    lines += ["  - " + problem for problem in problems]
    lines.append(
        "Se o dono mandou tirar, registre antes a ordem dele (data e frase) nesse arquivo; senao, mantenha o teste."
    )
    sys.stderr.buffer.write(("\n".join(lines) + "\n").encode("utf-8"))
    return HOOK_BLOCK_EXIT


def self_test() -> None:
    samples = {
        "tests/a.cpp": (
            (
                'TEST_CASE("keeps a") { REQUIRE(a == 1); CHECK(b); }\nTEST(Suite, Case) { EXPECT_EQ(1, 1); }\n'
                "class T : public QObject {\n  private slots:\n    void slot_one() { QCOMPARE(x, 1); }\n"
                "  private:\n    void helper() {}\n};\n"
            ),
            {"keeps a", "Suite.Case", "slot_one"},
            4,
        ),
        "x/tst_a.qml": ("function test_one() { compare(a, 1); verify(b) }\n", {"test_one"}, 2),
        "tests/test_a.py": (
            "def test_one():\n    assert x == 1\n    with pytest.raises(E):\n        f()\n",
            {"test_one"},
            2,
        ),
        "pkg/a_test.go": (
            'func TestOne(t *testing.T) {\n\tt.Fatalf("x")\n\trequire.Equal(t, 1, 1)\n}\n',
            {"TestOne"},
            2,
        ),
        "src/lib.rs": (
            (
                "fn f(x: bool) {\n    assert!(x);\n}\n#[cfg(test)]\nuse std::fmt;\n#[cfg(test)]\nmod tests {\n"
                '    #[test]\n    fn adds() {\n        assert_eq!(format!("{}", 1), "1");\n    }\n}\n'
                "fn g(y: bool) {\n    assert!(y);\n}\n"
            ),
            {"adds"},
            1,
        ),
        "tests/it.rs": ("#[tokio::test]\nasync fn runs() {\n    assert!(true);\n}\n", {"runs"}, 1),
        "src/backend/tests.rs": (
            "#[test]\nfn a() {\n    assert!(true);\n}\nfn helper() {\n    assert!(false);\n}\n",
            {"a"},
            1,
        ),
        "src/m.zig": ('test "adds" {\n    try std.testing.expect(true);\n}\n', {"adds"}, 1),
        "src/n.zig": (
            'const t = std.testing;\ntest "b" {\n    try t.expectEqual(1, 1);\n    try std.testing.expect(true);\n}\n',
            {"b"},
            2,
        ),
        "web/a.test.ts": (
            "it('renders', () => { expect(x).toBe(1) })\ntest(\"loads\", () => {})\n",
            {"renders", "loads"},
            1,
        ),
    }
    for path, (text, names, asserts) in samples.items():
        assert is_test_file(path), path
        assert test_names(path, text) == names, (path, test_names(path, text))
        assert assert_count(path, text) == asserts, (path, assert_count(path, text))
    assert not is_test_file("src/main.cpp") and not is_test_file("pkg/a.go") and not is_test_file("web/a.ts")
    assert is_test_file("Tests/A.CPP") and language("Tests/A.CPP") == "cpp"

    before = samples["tests/a.cpp"][0]
    after = before.replace("TEST(Suite, Case) { EXPECT_EQ(1, 1); }\n", "")
    problems = find_removals({"tests/a.cpp": before}, {"tests/a.cpp": after}, [("tests/a.cpp", "tests/a.cpp")], "")
    assert any("Suite.Case" in p for p in problems), problems
    assert any("1 assert(s) a menos em tests/a.cpp" in p for p in problems), problems
    assert not any("helper" in p for p in problems), problems
    moved = find_removals(
        {"tests/a.cpp": before},
        {"tests/a.cpp": after, "tests/b.cpp": before},
        [("tests/a.cpp", "tests/a.cpp"), ("", "tests/b.cpp")],
        "tests/a.cpp",
    )
    assert moved == [], moved
    # the same name in a file this change does not touch is not a move
    same_name = find_removals(
        {"tests/a.cpp": before}, {"tests/a.cpp": after, "tests/c.cpp": before}, [("tests/a.cpp", "tests/a.cpp")], ""
    )
    assert any("Suite.Case" in p for p in same_name), same_name
    # a twin test of another language with the same name is no move
    py_before, js_twin = "def test_x():\n    assert 1\n", "it('test_x', () => { expect(1) })\n"
    twin = find_removals(
        {"tests/test_a.py": py_before},
        {"tests/test_a.py": "", "web/b.test.ts": js_twin},
        [("tests/test_a.py", "tests/test_a.py"), ("", "web/b.test.ts")],
        "",
    )
    assert any("test_x" in p for p in twin), twin
    # a test file renamed to a non-test name is deleted; the reverse is added
    assert diff_pair("R087\tweb/a.test.tsx\tweb/a.tsx") == ("web/a.test.tsx", "")
    assert diff_pair("R100\tweb/a.tsx\tweb/a.test.tsx") == ("", "web/a.test.tsx")
    assert diff_pair("M\tsrc/main.cpp") == ("", "")
    # only the approval lines this change adds count
    assert added_lines("- old `x`\n", "- old `x`\n- new `y`\n") == "- new `y`"
    assert RUST_TEST_ITEM.fullmatch("#[cfg(all(test, unix))]") and not RUST_TEST_ITEM.fullmatch("#[cfg(not(test))]")
    approved = find_removals(
        {"tests/a.cpp": before}, {"tests/a.cpp": after}, [("tests/a.cpp", "tests/a.cpp")], "Suite.Case tests/a.cpp"
    )
    assert approved == [], approved
    # hook mode: the text after the edit, and only the edited file reported
    edit = {"file_path": "tests/a.cpp", "old_string": "TEST(Suite, Case) { EXPECT_EQ(1, 1); }\n", "new_string": ""}
    assert proposed_text("Edit", edit, before) == after
    assert proposed_text("MultiEdit", {"edits": [edit]}, before) == after
    assert proposed_text("Edit", {**edit, "old_string": "missing"}, before) is None
    assert proposed_text("Write", {"content": "x"}, before) == "x"
    # 2026-12-15: a broken guard blocks only the edit of a test file (absolute Windows paths too)
    assert hook_edits_test_file(json.dumps({"tool_input": {"file_path": "C:\\r\\tests\\a.cpp"}}).encode())
    assert not hook_edits_test_file(json.dumps({"tool_input": {"file_path": "C:\\r\\src\\a.cpp"}}).encode())
    assert not hook_edits_test_file(b"not json") and not hook_edits_test_file(b"[]")
    # 2026-12-16: inside a repository the path counts from its root, so a repository under a tests/ folder is not all tests
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        repo = Path(tmp, "tests", "repo")
        for folder in ("src", "tests"):
            (repo / folder).mkdir(parents=True)
        subprocess.run(["git", "init", "-q", str(repo)], check=True)

        def payload(name: str) -> bytes:
            return json.dumps({"tool_input": {"file_path": str(repo / name)}}).encode()

        assert not hook_edits_test_file(payload("src/a.cpp")) and hook_edits_test_file(payload("tests/b.cpp"))
    crlf_edit = {**edit, "old_string": edit["old_string"].replace("\n", "\r\n")}
    assert proposed_text("Edit", crlf_edit, before) == after
    other_file = find_removals(
        {"tests/a.cpp": before, "tests/d.cpp": before},
        {"tests/a.cpp": before, "tests/d.cpp": after},
        [("tests/a.cpp", "tests/a.cpp"), ("tests/d.cpp", "tests/d.cpp")],
        "",
        only="tests/a.cpp",
    )
    assert other_file == [], other_file
    # 2026-12-15: a moved test takes its asserts along, no approval needed
    moved_free = find_removals(
        {"tests/a.cpp": before},
        {"tests/a.cpp": after, "tests/b.cpp": before},
        [("tests/a.cpp", "tests/a.cpp"), ("", "tests/b.cpp")],
        "",
    )
    assert moved_free == [], moved_free
    # a brand-new test in a third file does not pay for the asserts a moved test left behind
    case_t = 'TEST_CASE("t") {\n    REQUIRE(1);\n}\n'
    paid_by_new = find_removals(
        {"tests/a.cpp": case_t},
        {"tests/a.cpp": "", "tests/b.cpp": 'TEST_CASE("t") {}\n', "tests/c.cpp": 'TEST_CASE("u") {\n    REQUIRE(1);\n}\n'},
        [("tests/a.cpp", "tests/a.cpp"), ("", "tests/b.cpp"), ("", "tests/c.cpp")],
        "",
    )
    assert any("1 assert(s) a menos em tests/a.cpp" in p for p in paid_by_new), paid_by_new
    # two moves in one language: what one receiving file gained beyond its moved test does not pay the other move
    case_v = 'TEST_CASE("v") {\n    REQUIRE(1);\n    REQUIRE(2);\n}\n'
    two_moves = find_removals(
        {"tests/a.cpp": case_t, "tests/e.cpp": case_v},
        {
            "tests/a.cpp": "",
            "tests/b.cpp": 'TEST_CASE("t") {\n    REQUIRE(1);\n    REQUIRE(3);\n}\n',
            "tests/e.cpp": "",
            "tests/f.cpp": 'TEST_CASE("v") {\n    REQUIRE(1);\n}\n',
        },
        [("tests/a.cpp", "tests/a.cpp"), ("", "tests/b.cpp"), ("tests/e.cpp", "tests/e.cpp"), ("", "tests/f.cpp")],
        "",
    )
    assert two_moves == ["1 assert(s) a menos em tests/e.cpp"], two_moves
    # 2026-12-16: a chain A -> B -> C moves every assert; B received t and sent v, so its net change is negative
    chain = find_removals(
        {"tests/a.cpp": case_t, "tests/b.cpp": case_v},
        {"tests/a.cpp": "", "tests/b.cpp": case_t, "tests/c.cpp": case_v},
        [("tests/a.cpp", "tests/a.cpp"), ("tests/b.cpp", "tests/b.cpp"), ("", "tests/c.cpp")],
        "",
    )
    assert chain == [], chain
    # 2026-12-18 (cubic review of SSA PR #22): a renamed file is one file in the chain; without the union, a.cpp's
    # moved asserts would count as lost
    renamed_chain = find_removals(
        {"tests/a.cpp": case_t, "tests/b.cpp": case_v},
        {"tests/a.cpp": "", "tests/b2.cpp": case_t, "tests/c.cpp": case_v},
        [("tests/a.cpp", "tests/a.cpp"), ("tests/b.cpp", "tests/b2.cpp"), ("", "tests/c.cpp")],
        "",
    )
    assert renamed_chain == [], renamed_chain
    # the same chain with an assert dropped on the way reports exactly that one
    short_chain = find_removals(
        {"tests/a.cpp": case_t, "tests/b.cpp": case_v},
        {"tests/a.cpp": "", "tests/b2.cpp": case_t, "tests/c.cpp": 'TEST_CASE("v") {\n    REQUIRE(1);\n}\n'},
        [("tests/a.cpp", "tests/a.cpp"), ("tests/b.cpp", "tests/b2.cpp"), ("", "tests/c.cpp")],
        "",
    )
    assert short_chain == ["1 assert(s) a menos em tests/b2.cpp"], short_chain
    # a rename across languages pools nothing: the Python gain does not pay the C++ assert y.cpp lost
    cross_language = find_removals(
        {"tests/test_x.py": "def test_x():\n    assert 1\n", "tests/y.cpp": case_t},
        {
            "tests/x.cpp": 'TEST_CASE("t") {}\n',
            "tests/test_b.py": "def test_x():\n    assert 1\n    assert 2\n    assert 3\n    assert 4\n",
            "tests/y.cpp": "",
        },
        [("tests/test_x.py", "tests/x.cpp"), ("", "tests/test_b.py"), ("tests/y.cpp", "tests/y.cpp")],
        "",
    )
    assert cross_language == ["1 assert(s) a menos em tests/y.cpp"], cross_language
    # a lambda "};" inside a slot body does not end the slots section
    lambda_slots = (
        "class T : public QObject {\n  private slots:\n    void a() {\n        auto f = [] {\n"
        "            return 1;\n        };\n    }\n    void b() {}\n};\n"
    )
    assert test_names("tests/t.cpp", lambda_slots) == {"a", "b"}, test_names("tests/t.cpp", lambda_slots)
    # an approval names the test or the file whole
    assert not is_approved("TestCase", "- `TestCase_data`")
    assert is_approved("TestCase_data", "- removido `TestCase_data`.")
    assert is_approved("tests/a.cpp", "arquivo tests/a.cpp.")
    assert not is_approved("tests/a.cpp", "tests/a.cpp.bak")
    assert not is_approved("loads", "- `loads data`") and is_approved("loads data", "- `loads data`")
    assert not is_approved("", "- `loads data`")
    assert CPP_CASE.findall('TEST_CASE( "x" )') == ["x"] and CPP_CASE.findall("TEST_CASE" + " " * 20000) == []
    print("trava_remocao_testes self-test: ok")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--base", default="HEAD")
    parser.add_argument("--head")
    parser.add_argument("--staged", action="store_true")
    parser.add_argument("--approvals", default=DEFAULT_APPROVALS)
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--hook", action="store_true")
    options = parser.parse_args()
    if options.staged and options.head:
        parser.error("--staged compares the staged files with --base; --head does not apply")
    if options.self_test:
        self_test()
        return 0
    if options.hook:
        raw = sys.stdin.buffer.read()
        try:
            return hook(raw)
        except Exception as exc:  # noqa: BLE001 - reported below; it blocks only the edit of a test file
            # Owner 2026-12-15 ("de acordo"): a guard that breaks blocks the edit of a test file, since it cannot
            # tell whether a test goes away; any other edit goes on (was: every edit went on).
            blocked = hook_edits_test_file(raw)
            note = " - edicao de arquivo de teste bloqueada" if blocked else ""
            sys.stderr.write(f"trava_remocao_testes --hook did not run: {type(exc).__name__}: {exc}{note}\n")
            return HOOK_BLOCK_EXIT if blocked else 0
    head = None if options.staged else (options.head or "HEAD")
    pairs = changed_test_files(options.base, head)
    if not pairs:
        print("trava_remocao_testes: nenhum arquivo de teste alterado, renomeado ou apagado")
        return 0
    base_files = {old: file_at(options.base, old) for old, _ in pairs if old}
    head_files = {new: file_at(head, new) for _, new in pairs if new}
    approvals = added_lines(file_at(options.base, options.approvals), file_at(head, options.approvals))
    problems = find_removals(base_files, head_files, pairs, approvals)
    if problems:
        print("trava_remocao_testes: teste ou assert sumiu sem ordem do dono registrada em " + options.approvals)
        for problem in problems:
            print("  - " + problem)
        return 1
    print(f"trava_remocao_testes: {len(pairs)} arquivo(s) de teste conferido(s), nenhum teste ou assert removido")
    return 0


if __name__ == "__main__":
    sys.exit(main())
