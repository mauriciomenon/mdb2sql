#!/usr/bin/env python3
# /// script
# requires-python = ">=3.10"
# ///
"""Fails when a test, or an assert in a test file, disappears between two git trees.

Global original: %USERPROFILE%\\git\\.clawness\\tools\\test_guard (owner 2026-12-14). Each repository keeps a copy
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
  test_guard.py --base <rev> [--head <rev>]   compare two commits (CI)
  test_guard.py --staged [--base HEAD]        compare the staged files with HEAD (pre-commit)
  test_guard.py --self-test
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys

DEFAULT_APPROVALS = "docs/development/approved-test-removals.md"

CPP_SUFFIXES = (".cpp", ".cc", ".cxx", ".c", ".h", ".hpp", ".hh")
JS_SUFFIXES = (".js", ".jsx", ".ts", ".tsx", ".mjs", ".cjs", ".mts", ".cts")
TEST_DIRS = ("tests/", "test/", "__tests__/", "spec/")

CPP_CASE = re.compile(r'\b(?:TEST_CASE|SCENARIO|TEST_CASE_METHOD\s*\(\s*\w+\s*,)\s*\(?\s*"((?:[^"\\]|\\.)*)"')
GTEST_CASE = re.compile(r"\b(?:TEST|TEST_F|TEST_P|TYPED_TEST)\s*\(\s*(\w+)\s*,\s*(\w+)\s*\)")
QT_SLOTS_START = re.compile(r"^\s*(?:private|public|protected)\s+(?:slots|Q_SLOTS)\s*:")
QT_SECTION_END = re.compile(r"^\s*(?:(?:private|public|protected)\s*:|signals\s*:|Q_SIGNALS\s*:|};)")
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
    name = path.rsplit("/", 1)[-1]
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
    return path.startswith(TEST_DIRS) or any(f"/{d}" in path for d in TEST_DIRS)


def is_test_file(path: str) -> bool:
    """A file whose tests and asserts the guard follows."""
    lang = language(path)
    name = path.rsplit("/", 1)[-1]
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
    for line in text.splitlines():
        if QT_SLOTS_START.match(line):
            in_slots = True
        elif QT_SECTION_END.match(line):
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


def git(*args: str) -> str:
    return subprocess.run(
        ["git", *args], check=True, capture_output=True, text=True, encoding="utf-8", errors="replace"
    ).stdout


def file_at(rev: str | None, path: str) -> str:
    # rev None = the staged copy (index). A file missing at that revision (added or deleted) reads as empty.
    spec = f":{path}" if rev is None else f"{rev}:{path}"
    result = subprocess.run(
        ["git", "show", spec], check=False, capture_output=True, text=True, encoding="utf-8", errors="replace"
    )
    return result.stdout if result.returncode == 0 else ""


def diff_pair(line: str) -> tuple[str, str]:
    """(old, new) of one `git diff --name-status -M` line; a side that is no test file is "" (a test file renamed to a
    non-test name counts as deleted, and the reverse as added)."""
    fields = line.split("\t")
    status, first = fields[0], fields[1]
    later = fields[2] if status.startswith("R") else ("" if status == "D" else first)
    return (first if status != "A" and is_test_file(first) else "", later if is_test_file(later) else "")


def changed_test_files(base: str, head: str | None) -> list[tuple[str, str]]:
    """(old path, new path) of the test files added, modified, renamed or deleted between base and head ("" = none)."""
    target = ["--cached", base] if head is None else [base, head]
    pairs = []
    for line in git("diff", "--name-status", "-M", "--diff-filter=ADMR", *target).splitlines():
        old, new = diff_pair(line)
        if old or new:
            pairs.append((old, new))
    return pairs


def find_removals(
    base_files: dict[str, str], head_files: dict[str, str], pairs: list[tuple[str, str]], approvals: str
) -> list[str]:
    # a name gone from one file is moved only if this change adds it to another test file: the same name already in
    # an unchanged file does not hide the removal
    names = {
        (old, new): (
            test_names(old, base_files.get(old, "")) if old else set(),
            test_names(new, head_files.get(new, "")) if new else set(),
        )
        for old, new in pairs
    }
    # a move stays in one language: a twin test of another stack with the same name is no move
    moved_in = {(language(new), name) for (_old, new), (before, after) in names.items() for name in after - before}
    problems = []
    for old, new in pairs:
        before, after = names[(old, new)]
        for name in sorted(before - after):
            if (language(old), name) not in moved_in and name not in approvals:
                problems.append(f"teste removido ou renomeado: {name} ({old})")
        if not old:
            continue
        lost = assert_count(old, base_files.get(old, "")) - (assert_count(new, head_files.get(new, "")) if new else 0)
        if lost > 0 and old not in approvals and (new or old) not in approvals:
            problems.append(f"{lost} assert(s) a menos em {new or old}")
    return problems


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
    print("test_guard self-test: ok")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--base", default="HEAD")
    parser.add_argument("--head")
    parser.add_argument("--staged", action="store_true")
    parser.add_argument("--approvals", default=DEFAULT_APPROVALS)
    parser.add_argument("--self-test", action="store_true")
    options = parser.parse_args()
    if options.self_test:
        self_test()
        return 0
    head = None if options.staged else (options.head or "HEAD")
    pairs = changed_test_files(options.base, head)
    if not pairs:
        print("test_guard: nenhum arquivo de teste alterado, renomeado ou apagado")
        return 0
    base_files = {old: file_at(options.base, old) for old, _ in pairs if old}
    head_files = {new: file_at(head, new) for _, new in pairs if new}
    approvals = added_lines(file_at(options.base, options.approvals), file_at(head, options.approvals))
    problems = find_removals(base_files, head_files, pairs, approvals)
    if problems:
        print("test_guard: teste ou assert sumiu sem ordem do dono registrada em " + options.approvals)
        for problem in problems:
            print("  - " + problem)
        return 1
    print(f"test_guard: {len(pairs)} arquivo(s) de teste conferido(s), nenhum teste ou assert removido")
    return 0


if __name__ == "__main__":
    sys.exit(main())
