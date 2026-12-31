import os
import re
import shutil
import sqlite3
import subprocess
import sys
from datetime import datetime
from decimal import Decimal
from pathlib import Path
from types import SimpleNamespace

import pytest

from backend import access
from backend.db_manager import DBManager, column_expr
from backend.temp_store import NAME, open_session, remove_stale, temp_folders
from shared import i18n

SCHEMA = """-- That file uses encoding ISO-8859-1

CREATE TABLE [RANGER_SOSTAT]
 (
\t[RTUNO]\t\t\tNumeric (10, 0),
\t[SUBNAM]\t\t\tText (8),
\t[VALUE]\t\t\tDouble,
\t[WHEN]\t\t\tDateTime,
\t[NOTE]\t\t\tMemo/Hyperlink,
\t[FLAG]\t\t\tBoolean,
\t[ID]\t\t\tLong Integer,
\t[SMALL]\t\t\tInteger,
\t[PIC]\t\t\tOLE
);

CREATE TABLE [OTHER]
 (
\t[A]\t\t\tCurrency
);
"""


def test_csv_rows_null_binary_and_dates_mdbtools_cannot_convert(tmp_path: Path) -> None:
    # 1900-01-00: o mdbtools 1.0.1 do Linux para datas fora de ~1900-9999 (o do Windows ja manda vazio = NULL)
    csv_path = tmp_path / "t.csv"
    csv_path.write_bytes(  # bytes: a quebra de linha do campo fica LF (write_text poria CRLF no Windows)
        (
            f'id,when,bin,note\n1,"2021-12-02 00:00:00","00FF","a, ""b"""\n'
            f'2,"1900-01-00 00:00:00",{access.NULL},"line 1\nline 2"\n3,{access.NULL},"",""\n'
        ).encode("utf-8")
    )
    assert list(access._csv_rows(csv_path, [2], [1])) == [
        ["1", "2021-12-02 00:00:00", b"\x00\xff", 'a, "b"'],
        ["2", None, None, "line 1\nline 2"],
        ["3", None, b"", ""],
    ]


def test_mdb_schema_tables_maps_access_types() -> None:
    tables = access.mdb_schema_tables(SCHEMA)

    assert list(tables) == ["RANGER_SOSTAT", "OTHER"]
    assert tables["RANGER_SOSTAT"] == [
        ("RTUNO", "INTEGER"),  # Numeric(p,0) e inteiro (BRIEF 19 a e 20: o tipo e da coluna)
        ("SUBNAM", "TEXT"),
        ("VALUE", "DOUBLE"),
        ("WHEN", "DATETIME"),
        ("NOTE", "TEXT"),
        ("FLAG", "BOOLEAN"),
        ("ID", "INTEGER"),
        ("SMALL", "SMALLINT"),
        ("PIC", "BLOB"),
    ]
    assert tables["OTHER"] == [("A", "DECIMAL(19,4)")]


def test_odbc_types() -> None:
    # Numeric(p,0) e INTEGER (ate 18 digitos), acima DECIMAL(p,0); com casas, DECIMAL(p,s): o tipo e da coluna
    assert access._odbc_type("DECIMAL", 10, 0) == access._odbc_type("NUMERIC", 5, 0) == "INTEGER"
    assert access._odbc_type("NUMERIC", 30, 0) == "DECIMAL(30,0)"
    assert access._odbc_type("COUNTER", 10, 0) == "INTEGER"
    assert access._odbc_type("LONGCHAR", 1073741823, None) == "TEXT"
    assert access._odbc_type("NUMERIC", 60, 2) == "DECIMAL(38,2)"
    assert access._odbc_type("REAL", 24, None) == "REAL" and access._odbc_type("DOUBLE", 53, None) == "DOUBLE"
    # o valor como o Access o da, sem CAST celula a celula (BRIEF 20): o schema decide como o SQLite guarda
    assert access._odbc_value(Decimal("12.50")) == "12.50"
    assert access._odbc_escape(Path("C:/a;b}c.accdb")) == "{C:\\a;b}}c.accdb}" or access._odbc_escape(Path("C:/a;b}c.accdb")) == "{C:/a;b}}c.accdb}"
    assert access._odbc_escape(Path("simple.accdb")) == "simple.accdb"


class _FakeAccess:
    """Conexao pyodbc falsa: conta os cursores abertos e fechados; fail=True quebra o SELECT da segunda tabela."""

    def __init__(self, fail: bool = False) -> None:
        self.data = {"A": ([("id", "INTEGER")], [(1,), (2,), (3,)]), "B": ([("v", "DOUBLE")], [(2.5,)]),
                     "a_b": ([("x", "INTEGER")], [(7,)]), "acb": ([("y", "INTEGER"), ("z", "INTEGER")], [(8, 9)])}
        self.fail, self.opened, self.closed, self.connection_closed = fail, 0, 0, False

    def cursor(self):
        self.opened += 1
        acc, rows = self, []

        class Cursor:
            def tables(self, tableType):
                return [SimpleNamespace(table_name=name) for name in acc.data]

            def columns(self, table):
                # como o driver: "_" casa com qualquer letra (a_b traz tambem as colunas de acb)
                return [SimpleNamespace(table_name=name, column_name=n, type_name=t, column_size=None, decimal_digits=None)
                        for name in acc.data if re.fullmatch(table.replace("_", "."), name) for n, t in acc.data[name][0]]

            def execute(self, sql):
                table = sql.removeprefix("SELECT * FROM [").removesuffix("]")
                if acc.fail and table == "B":
                    raise RuntimeError("driver")
                rows[:] = acc.data[table][1]
                return self

            def fetchmany(self, size):
                chunk = rows[:size]
                del rows[:size]
                return chunk

            def close(self):
                acc.closed += 1

        return Cursor()

    def close(self) -> None:
        self.connection_closed = True


@pytest.mark.parametrize("fail", [False, True])
def test_odbc_reader_uses_one_cursor_and_closes_it(monkeypatch, tmp_path: Path, fail: bool) -> None:
    # revisao 1.4.1: antes um cursor novo por chamada (1 + 2 por tabela), nenhum fechado; agora um so, fechado tambem
    # quando o driver falha
    fake = _FakeAccess(fail)
    monkeypatch.setitem(sys.modules, "pyodbc", SimpleNamespace(connect=lambda *_a, **_k: fake))
    monkeypatch.setattr(access, "access_reader", lambda: "odbc")
    monkeypatch.setattr(access, "odbc_available", lambda: True)
    monkeypatch.setattr(access, "CHUNK", 2)  # A vem em dois pedacos
    out = tmp_path / "out.sqlite"
    if fail:
        with pytest.raises(RuntimeError, match="driver"):
            access.convert_access(tmp_path / "x.mdb", out)
    else:
        assert access.convert_access(tmp_path / "x.mdb", out) == "Access ODBC"
        lite = sqlite3.connect(out)
        assert lite.execute("SELECT id FROM A").fetchall() == [(1,), (2,), (3,)]
        assert lite.execute("SELECT v FROM B").fetchall() == [(2.5,)]
        assert lite.execute("SELECT * FROM a_b").fetchall() == [(7,)]  # so as colunas dela
        lite.close()
    assert (fake.opened, fake.closed, fake.connection_closed) == (1, 1, True)


@pytest.mark.skipif(access.mdbtools_dir() is None, reason="sem .tools/mdbtools")
def test_file_the_driver_refuses_opens_by_mdbtools(monkeypatch, tmp_path: Path) -> None:
    # Access 97: o driver diz "created with a previous version"; Go e Zig ja abriam pelo mdbtools
    refused = type("Error", (Exception,), {"__module__": "pyodbc"})

    def driver(_path, lite, *_args) -> None:
        lite.execute("CREATE TABLE sobra (x)")
        raise refused("created with a previous version")

    monkeypatch.setattr(access, "odbc_available", lambda: True)
    monkeypatch.setattr(access, "_load_odbc", driver)
    out = tmp_path / "out.sqlite"
    assert access.convert_access(SAMPLE, out) == access.READERS["mdbtools"]
    lite = sqlite3.connect(out)
    names = {row[0] for row in lite.execute("SELECT name FROM sqlite_master WHERE type = 'table'")}
    lite.close()
    assert "sobra" not in names
    assert names
    monkeypatch.setenv("MDB2SQL_ACCESS_READER", "odbc")  # forcado: o erro do driver aparece
    with pytest.raises(refused):
        access.convert_access(SAMPLE, tmp_path / "forced.sqlite")


@pytest.mark.parametrize(("forced", "odbc", "mdbtools", "expected"), [
        ("", True, True, "odbc"),
        ("", False, True, "mdbtools"),
        ("mdbtools", True, True, "mdbtools"),
        ("ODBC", False, True, "odbc"),  # forcado: o erro de driver ausente aparece ao abrir
    ])
def test_access_reader_order(monkeypatch, tmp_path, forced, odbc, mdbtools, expected) -> None:
    monkeypatch.setenv("MDB2SQL_ACCESS_READER", forced)
    monkeypatch.setattr(access, "odbc_available", lambda: odbc)
    monkeypatch.setattr(access, "mdbtools_dir", lambda: tmp_path if mdbtools else None)

    assert access.access_reader() == expected


def test_access_reader_none_available(monkeypatch) -> None:
    monkeypatch.setattr(access, "odbc_available", lambda: False)
    monkeypatch.setattr(access, "mdbtools_dir", lambda: None)
    with pytest.raises(RuntimeError, match="No Access reader"):
        access.access_reader()
    monkeypatch.setenv("MDB2SQL_ACCESS_READER", "jet")
    with pytest.raises(ValueError):
        access.access_reader()


@pytest.mark.skipif(os.name != "nt", reason="copia por versao so no exe do Windows; o Linux usa a pasta do pacote")
def test_frozen_mdbtools_copied_to_one_cache_per_version(monkeypatch, tmp_path) -> None:
    bundle = tmp_path / "bundle"
    bundle.mkdir()
    for exe in access.MDBTOOLS:
        (bundle / exe).write_bytes(b"exe")
    local = tmp_path / "local"
    old = local / "mdb2sql" / "python-pyqt6-0.9.0"
    other_stack = local / "mdb2sql" / "go-wails-react-1.1.0"
    old.mkdir(parents=True)
    other_stack.mkdir()
    monkeypatch.setattr(access, "FROZEN", True)
    monkeypatch.setattr(access, "bundled", lambda name: bundle)
    monkeypatch.setenv("LOCALAPPDATA", str(local))

    tools = access.mdbtools_dir()

    assert tools.parent.name.startswith("python-pyqt6-") and tools.parent.name != old.name
    assert sorted(p.name for p in tools.iterdir()) == sorted(access.MDBTOOLS)
    assert not old.exists() and other_stack.exists()  # so as versoes velhas deste app


@pytest.mark.parametrize("name", ["people.sqlite", "people.db"])  # .db com conteudo SQLite tambem
def test_sqlite_opens_read_only(tmp_path: Path, name: str) -> None:
    db_file = tmp_path / name
    with sqlite3.connect(db_file) as conn:
        conn.execute("CREATE TABLE people (id INTEGER, name TEXT)")
        conn.execute("INSERT INTO people VALUES (1, 'Ana'), (2, 'Bruno')")
    conn.close()

    with DBManager(str(db_file)) as manager:
        assert manager.reader == "SQLite"
        assert manager.list_tables() == ["people"]
        assert manager.get_row_count("people") == 2
        with pytest.raises(Exception):
            manager.execute_query("INSERT INTO people VALUES (3, 'x')")


def test_sqlite_declared_decimal_and_boolean_keep_their_type(tmp_path: Path) -> None:
    # o DuckDB le DECIMAL(p,s) como DOUBLE e BOOLEAN como BIGINT: a view devolve o tipo declarado
    db_file = tmp_path / "typed.sqlite"
    with sqlite3.connect(db_file) as conn:
        conn.execute('CREATE TABLE t ("price" DECIMAL(19,4), "rtuno" NUMERIC(10, 0), "ok" BOOLEAN, "x" REAL)')
        conn.execute("INSERT INTO t VALUES (12.5, 50, 1, 2316.0), (NULL, NULL, 0, NULL)")
    conn.close()
    assert column_expr("ok", "boolean") == 'CAST("ok" AS BOOLEAN) AS "ok"'
    assert column_expr("x", "REAL") == '"x"'

    with DBManager(str(db_file)) as manager:
        assert manager.query_table("t") == [
            {"price": Decimal("12.5000"), "rtuno": Decimal("50"), "ok": True, "x": 2316.0},
            {"price": None, "rtuno": None, "ok": False, "x": None},
        ]


def test_sqlite_declared_type_only_when_every_value_fits(tmp_path: Path) -> None:
    # o SQLite nao impoe o tipo declarado: o CAST mudaria 1.239 (b) para 1.24 e 2 e -1 (g) para true, e 1e6 em
    # DECIMAL(5,2) (c) dava erro de conversao na tabela inteira; essas colunas ficam como sem o tipo (DOUBLE, BIGINT)
    from backend.export import export_database, export_result

    source = tmp_path / "fit.sqlite"
    with sqlite3.connect(source) as conn:
        conn.execute("CREATE TABLE t (id INTEGER, a DECIMAL(10,2), b DECIMAL(10,2), c DECIMAL(5,2), f BOOLEAN,"
                     " g BOOLEAN)")
        conn.execute("INSERT INTO t VALUES (1, 1.5, 1.239, 1e6, 1, 2), (2, NULL, 2, 3, 0, -1)")
    conn.close()
    types = {"id": "BIGINT", "a": "DECIMAL(10,2)", "b": "DOUBLE", "c": "DOUBLE", "f": "BOOLEAN", "g": "BIGINT"}
    with DBManager(str(source)) as manager:
        export_result(manager, "SELECT * FROM t ORDER BY id", "t", tmp_path / "t.csv", lambda *_a: None)
        assert manager.column_types()["t"] == types
        for suffix in (".sqlite", ".duckdb"):
            export_database(manager, tmp_path / f"saved{suffix}", lambda *_a: None)
    assert (tmp_path / "t.csv").read_text(encoding="utf-8-sig").splitlines() == [
        "id,a,b,c,f,g", "1,1.50,1.239,1000000.0,True,2", "2,,2.0,3.0,False,-1"]
    cells = []
    for path in (source, tmp_path / "saved.sqlite"):
        lite = sqlite3.connect(path)
        cells.append(lite.execute("SELECT typeof(id), id, typeof(a), a, typeof(b), b, typeof(c), c, typeof(f), f,"
                                  " typeof(g), g FROM t ORDER BY id").fetchall())
        lite.close()
    # salvo: id, a e f com a classe e o valor da origem; b, c e g com o valor (2 == 2.0) na classe de hoje do tipo
    assert cells == [
        [("integer", 1, "real", 1.5, "real", 1.239, "integer", 1000000, "integer", 1, "integer", 2),
         ("integer", 2, "null", None, "integer", 2, "integer", 3, "integer", 0, "integer", -1)],
        [("integer", 1, "real", 1.5, "real", 1.239, "real", 1000000.0, "integer", 1, "integer", 2),
         ("integer", 2, "null", None, "real", 2.0, "real", 3.0, "integer", 0, "integer", -1)]]
    with DBManager(str(tmp_path / "saved.duckdb")) as saved:
        assert saved.column_types()["t"] == types
        assert saved.query_table("t") == [
            {"id": 1, "a": Decimal("1.50"), "b": 1.239, "c": 1000000.0, "f": True, "g": 2},
            {"id": 2, "a": None, "b": 2.0, "c": 3.0, "f": False, "g": -1}]


def test_sqlite_decimal_flag_does_not_overflow(tmp_path: Path) -> None:
    # abs() do SQLite da "integer overflow" no menor inteiro de 64 bits: o flag dava erro e o arquivo nao abria
    source = tmp_path / "min.sqlite"
    with sqlite3.connect(source) as conn:
        conn.execute("CREATE TABLE n (id INTEGER, d DECIMAL(10,2))")
        conn.execute("INSERT INTO n VALUES (1, -9223372036854775808)")
    conn.close()
    with DBManager(str(source)) as manager:
        assert len(manager.query_table("n")) == 1
        assert manager.column_types()["n"]["d"] == "DOUBLE"


def test_sqlite_decimal_too_large_to_convert_exactly_does_not_fit(tmp_path: Path) -> None:
    # o DuckDB multiplica por 10^s em double: com digitos demais o CAST muda o valor (.33 vira .32) mesmo com
    # round(c, s) = c no SQLite; a partir de 2^50 / 10^s a coluna fica sem o tipo
    from backend.export import export_result

    source = tmp_path / "m.sqlite"
    with sqlite3.connect(source) as conn:
        conn.execute("CREATE TABLE m (id INTEGER, a DECIMAL(18,2), b DECIMAL(16,1), c DECIMAL(18,2))")
        conn.execute("INSERT INTO m VALUES (1, 90782541791057.33, 999999999999999.9, 1.25), (2, NULL, NULL, 2.5)")
    conn.close()
    with DBManager(str(source)) as manager:
        assert manager.column_types()["m"] == {"id": "BIGINT", "a": "DOUBLE", "b": "DOUBLE", "c": "DECIMAL(18,2)"}
        row = manager.query_table("m")[0]
        assert (row["a"], row["b"]) == (90782541791057.33, 999999999999999.9)
        export_result(manager, "SELECT * FROM m ORDER BY id", "m", tmp_path / "m.csv", lambda *_a: None)
    assert (tmp_path / "m.csv").read_text(encoding="utf-8-sig").splitlines() == [
        "id,a,b,c", "1,90782541791057.33,999999999999999.9,1.25", "2,,,2.50"]


def test_sqlite_flag_query_that_fails_does_not_stop_the_open(tmp_path: Path) -> None:
    # a view do SQLite que da erro ao rodar (abs do menor inteiro) fazia a consulta dos flags falhar e o arquivo nao
    # abria: as colunas dela ficam sem o tipo e a tabela t continua com ele
    from backend.export import export_result

    source = tmp_path / "v.sqlite"
    with sqlite3.connect(source) as conn:
        conn.execute("CREATE TABLE t (id INTEGER, d DECIMAL(10,2), n INTEGER)")
        conn.execute("INSERT INTO t VALUES (1, 1.5, 1), (2, 2.5, -9223372036854775808)")
        conn.execute("CREATE VIEW v AS SELECT DISTINCT d, abs(n) AS a FROM t")
    conn.close()
    with DBManager(str(source)) as manager:
        assert manager.column_types()["t"]["d"] == "DECIMAL(10,2)"
        export_result(manager, "SELECT d FROM t ORDER BY id", "t", tmp_path / "t.csv", lambda *_a: None)
    assert (tmp_path / "t.csv").read_text(encoding="utf-8-sig").splitlines() == ["d", "1.50", "2.50"]


def test_sqlite_decimal_with_precision_0_is_read_without_the_type(tmp_path: Path) -> None:
    # DECIMAL(0,0) virava um tipo que o DuckDB recusa e o arquivo nao abria
    source = tmp_path / "z.sqlite"
    with sqlite3.connect(source) as conn:
        conn.execute("CREATE TABLE z (id INTEGER, d DECIMAL(0,0))")
        conn.execute("INSERT INTO z VALUES (1, 0)")
    conn.close()
    with DBManager(str(source)) as manager:
        assert len(manager.query_table("z")) == 1
        assert not manager.column_types()["z"]["d"].startswith("DECIMAL")


def test_sqlite_decimal_integer_with_an_exact_cast_keeps_the_type(tmp_path: Path) -> None:
    # um inteiro com |c| * 5^s < 2^53 vira DECIMAL exato no CAST (em double), mesmo acima de 2^50 / 10^s
    from backend.export import export_result

    source = tmp_path / "i.sqlite"
    with sqlite3.connect(source) as conn:
        conn.execute("CREATE TABLE i (id INTEGER, a DECIMAL(38,10), b DECIMAL(18,0), c DECIMAL(38,10))")
        conn.execute("INSERT INTO i VALUES (1, 200000, 1125899906842625, 200000), (2, 7, 3, 1000000000)")
    conn.close()
    with DBManager(str(source)) as manager:
        assert manager.column_types()["i"] == {"id": "BIGINT", "a": "DECIMAL(38,10)", "b": "DECIMAL(18,0)", "c": "DOUBLE"}
        export_result(manager, "SELECT a, b FROM i ORDER BY id", "i", tmp_path / "i.csv", lambda *_a: None)
    assert (tmp_path / "i.csv").read_text(encoding="utf-8-sig").splitlines() == [
        "a,b", "200000.0000000000,1125899906842625", "7.0000000000,3"]


def test_sqlite_decimal_with_one_number_is_scale_0(tmp_path: Path) -> None:
    # DECIMAL(p) e NUMERIC(p) sem as casas sao DECIMAL(p,0), como no Tauri
    from backend.export import export_result

    source = tmp_path / "d1.sqlite"
    with sqlite3.connect(source) as conn:
        conn.execute("CREATE TABLE d1 (id INTEGER, a DECIMAL(10), b NUMERIC(5))")
        conn.execute("INSERT INTO d1 VALUES (1, 3, 7), (2, 12, NULL)")
    conn.close()
    with DBManager(str(source)) as manager:
        assert manager.column_types()["d1"] == {"id": "BIGINT", "a": "DECIMAL(10,0)", "b": "DECIMAL(5,0)"}
        export_result(manager, "SELECT a, b FROM d1 ORDER BY id", "d1", tmp_path / "d1.csv", lambda *_a: None)
    assert (tmp_path / "d1.csv").read_text(encoding="utf-8-sig").splitlines() == ["a,b", "3,7", "12,"]


SAMPLE = Path(__file__).with_name("data") / "sample.mdb"  # gerado por tests/data/make_sample_mdb.py
SAMPLE_ROWS = [
    (1, "U9A", "EXCITACIÓN TENSIÓN DE CAMPO", 2316.0, Decimal("18.0000"), 7, 200, True,
     datetime(2026, 7, 14, 10, 11, 12), b"\x00\x01\xff", "a"),
    (2, "U18A", 'linha 1\nlinha 2, "aspas"', 1.5, Decimal("12.3456"), -3, 0, False,
     datetime(1999, 12, 31, 23, 59, 59), None, None),
    (3, None, None, None, None, None, None, False, None, b"", None),  # binario vazio nao e NULL
    (4, None, "ação ñandú", -0.001, Decimal("-1.0000"), 32767, 255, True, datetime(2000, 2, 29), b"\x10", "x y"),
]
READERS = [
    pytest.param("mdbtools", marks=pytest.mark.skipif(access.mdbtools_dir() is None, reason="sem .tools/mdbtools")),
    pytest.param("odbc", marks=pytest.mark.skipif(not access.odbc_available(), reason="sem driver ODBC do Access")),
]


def _all_rows(manager: DBManager, table: str) -> list[tuple]:
    with manager.cursor() as cursor:
        return cursor.execute(f"SELECT * FROM {access.quote(table)} ORDER BY ALL").fetchall()


@pytest.mark.parametrize("reader", READERS)
def test_sample_mdb_converts_once_to_a_typed_sqlite_file(monkeypatch, tmp_path: Path, reader: str) -> None:
    monkeypatch.setenv("MDB2SQL_ACCESS_READER", reader)
    copy = tmp_path / "sample.mdb"
    shutil.copy2(SAMPLE, copy)
    manager = DBManager()
    manager.connect(str(copy), work_dir=tmp_path)

    assert manager.reader == access.READERS[reader]
    assert manager.current_db == str(copy) and manager.converted.name == "sample.sqlite"
    assert manager.list_tables() == ["empty table", "points"]
    assert manager.get_row_count("empty table") == 0
    rows = SAMPLE_ROWS
    if reader == "odbc":  # limite do mdb-export: texto vazio ("") sai como NULL; o ODBC mantem ""
        rows = [*rows[:2], (3, "", *rows[2][2:10], ""), rows[3]]
    assert _all_rows(manager, "points") == rows
    # o arquivo convertido guarda os tipos declarados (outros programas tambem os veem)
    lite = sqlite3.connect(manager.converted)
    declared = {row[1]: row[2] for row in lite.execute('PRAGMA table_info("points")')}
    stored = lite.execute("SELECT typeof(id), typeof(preco), typeof(ativo), typeof(quando), typeof(bin) FROM points"
                          " WHERE id = 2").fetchone()
    lite.close()
    assert declared["preco"] == "DECIMAL(19,4)" and declared["ativo"] == "BOOLEAN"
    assert declared["quando"] == "DATETIME" and declared["bin"] == "BLOB" and declared["id"] == "INTEGER"
    assert stored == ("integer", "real", "integer", "text", "null")  # 12.3456 em REAL; NULL continua NULL

    folder = manager.converted.parent
    manager.release()  # Apagar: a pasta do SQLite convertido some
    assert not folder.exists() and copy.exists()


@pytest.mark.skipif(os.name != "nt" or not access.odbc_available(), reason="cria o .mdb pelo driver ODBC do Access")
@pytest.mark.parametrize("reader", READERS)
def test_numbers_with_decimals_are_numbers_everywhere(monkeypatch, tmp_path: Path, reader: str) -> None:
    # BRIEF 19 h e 20: Currency, Decimal(10,2), Single e Double saem numero: o SQLite convertido tem o tipo do Access
    # em cada coluna (o schema), a coluna numerica tem numero, o DuckDB salvo mantem DECIMAL e o Excel tem celula
    # numerica
    import ctypes

    import openpyxl
    import pyodbc

    from backend.export import export_database

    mdb = tmp_path / "nums.mdb"
    created = ctypes.windll.ODBCCP32.SQLConfigDataSourceW(
        None, 1, access.ODBC_DRIVER, ctypes.create_unicode_buffer(f'CREATE_DB="{mdb}" General\0\0'))
    assert created
    # ExtendedAnsiSQL=1: o DDL ANSI-92 do driver, o unico com DECIMAL(p,s)
    conn = pyodbc.connect(f"Driver={{{access.ODBC_DRIVER}}};DBQ={mdb};ExtendedAnsiSQL=1;", autocommit=True)
    try:
        conn.execute("CREATE TABLE nums (id INTEGER, dinheiro CURRENCY, decimal2 DECIMAL(10,2), simples REAL,"
                     " duplo FLOAT)")
        conn.execute("INSERT INTO nums VALUES (1, 18.5, 12.34, 1.5, 2316.25)")
        conn.execute("INSERT INTO nums VALUES (2, 7, -3, -0.25, 0.001)")
        conn.execute("CREATE TABLE curtos (x REAL)")
        conn.execute("INSERT INTO curtos VALUES (0.1)")
        conn.execute("INSERT INTO curtos VALUES (NULL)")
    finally:
        conn.close()
    monkeypatch.setenv("MDB2SQL_ACCESS_READER", reader)
    manager = DBManager()
    manager.connect(str(mdb), work_dir=tmp_path)
    try:
        lite = sqlite3.connect(manager.converted)
        declared = {row[1]: row[2] for row in lite.execute("PRAGMA table_info(nums)")}
        lite.close()
        assert declared == {"id": "INTEGER", "dinheiro": "DECIMAL(19,4)", "decimal2": "DECIMAL(10,2)",
                            "simples": "REAL", "duplo": "DOUBLE"}
        assert manager.column_types()["nums"] == {"id": "BIGINT", "dinheiro": "DECIMAL(19,4)",
                                                  "decimal2": "DECIMAL(10,2)", "simples": "DOUBLE", "duplo": "DOUBLE"}
        assert manager.query_table("nums")[0] == {"id": 1, "dinheiro": Decimal("18.5"), "decimal2": Decimal("12.34"),
                                                  "simples": 1.5, "duplo": 2316.25}
        assert [row["x"] for row in manager.query_table("curtos")] == [0.1, None]  # nao 0.10000000149011612
        for suffix in (".duckdb", ".xlsx"):
            export_database(manager, tmp_path / f"saved{suffix}", lambda *_a: None)
    finally:
        manager.release()
    with DBManager(str(tmp_path / "saved.duckdb")) as saved:
        types = saved.column_types()["nums"]
        assert types["dinheiro"] == "DECIMAL(19,4)" and types["decimal2"] == "DECIMAL(10,2)"
        assert saved.query_table("nums")[0]["decimal2"] == Decimal("12.34")
    sheet = openpyxl.load_workbook(tmp_path / "saved.xlsx")["nums"]
    assert [[c.data_type for c in row] for row in sheet.iter_rows(min_row=2)] == [["n"] * 5, ["n"] * 5]
    assert [c.value for c in sheet[2]] == [1, 18.5, 12.34, 1.5, 2316.25]


def test_saving_an_access_file_as_sqlite_copies_the_converted_file(monkeypatch, tmp_path: Path) -> None:
    from backend.export import export_database

    if access.mdbtools_dir() is None:
        pytest.skip("sem .tools/mdbtools")
    monkeypatch.setenv("MDB2SQL_ACCESS_READER", "mdbtools")
    manager = DBManager()
    manager.connect(str(SAMPLE), work_dir=tmp_path)
    target = tmp_path / "out" / "sample.sqlite"
    target.parent.mkdir()
    target.write_bytes(b"old")  # o dialogo de salvar ja confirmou a troca
    converted = manager.converted

    assert export_database(manager, target, lambda *_a: None) == 2
    assert target.read_bytes() == converted.read_bytes()  # a copia, com os tipos declarados
    with pytest.raises(ValueError, match="open database"):  # o temporario nunca e o destino
        export_database(manager, converted, lambda *_a: None)
    manager.release()
    assert not converted.parent.exists() and manager.converted is None
    with DBManager(str(target)) as saved:  # o salvo abre como SQLite comum, com os mesmos dados
        assert saved.reader == "SQLite" and _all_rows(saved, "points") == SAMPLE_ROWS


def test_failed_conversion_leaves_no_temporary_file(monkeypatch, tmp_path: Path) -> None:
    monkeypatch.setattr(access, "access_reader", lambda: "mdbtools")
    monkeypatch.setattr(access, "_load_mdbtools", lambda *_a: (_ for _ in ()).throw(RuntimeError("broken")))
    with pytest.raises(RuntimeError, match="broken"):
        DBManager().connect(str(SAMPLE), work_dir=tmp_path)
    assert list(tmp_path.iterdir()) == []


def test_a_failing_mdbtools_program_shows_its_stderr_in_the_app_language(monkeypatch, tmp_path: Path) -> None:
    # PY-D3 (auditoria 01/12): mdb-export que falha no meio da conversao mostra o programa, a tabela e o que ele disse
    # (stderr), como Go e Tauri, na lingua do app; antes vinha o "Command '[...]' returned non-zero exit status 1." do
    # Python, em ingles e sem o stderr
    tables, _schema, export = access.MDBTOOLS

    def run(args, **kwargs):
        name = Path(args[0]).name
        if name == export:
            done = subprocess.CompletedProcess(args, 1, None, b"Error: couldn't read table T\n")
        else:
            out = b"T\n" if name == tables else b"CREATE TABLE [T]\n (\n\t[A]\t\t\tText (8)\n);\n"
            done = subprocess.CompletedProcess(args, 0, out, b"")
        if kwargs.get("check"):
            done.check_returncode()
        return done

    monkeypatch.setattr(access, "access_reader", lambda: "mdbtools")
    monkeypatch.setattr(access, "mdbtools_dir", lambda: tmp_path)
    monkeypatch.setattr(access.subprocess, "run", run)
    i18n.set_language("pt_BR")
    try:
        with pytest.raises(RuntimeError) as failed:
            access.convert_access(SAMPLE, tmp_path / "out.sqlite")
    finally:
        i18n.set_language("en")
    assert str(failed.value) == "mdb-export T falhou: Error: couldn't read table T"


def test_a_locked_session_folder_says_it_in_the_app_language(monkeypatch, tmp_path: Path) -> None:
    # PY-D3: a trava da pasta temporaria que nao pega (outra sessao com ela) vem do catalogo, nunca "lock ...: " em
    # ingles
    from backend import temp_store

    monkeypatch.setattr(temp_store.uuid, "uuid4", lambda: SimpleNamespace(hex="0123456789abcdef"))
    first = temp_store.SessionDir(tmp_path)
    assert os.name == "nt" or first.path.stat().st_mode & 0o077 == 0  # Linux: ninguem mais le o banco convertido
    i18n.set_language("pt_BR")
    try:
        with pytest.raises(OSError, match="^Não foi possível travar a pasta temporária: "):
            temp_store.SessionDir(tmp_path)
    finally:
        i18n.set_language("en")
        first.close()


def test_stale_sessions_are_removed_and_their_converted_files_counted(tmp_path: Path) -> None:
    base = tmp_path / NAME
    alive = open_session([tmp_path])  # outra janela aberta: fica
    # sessao de um processo que caiu: trava gravada, processo morto sem soltar (2 conversoes ficaram)
    crashed = (
        "import os, sys; from pathlib import Path; from PyQt6.QtCore import QLockFile;"
        "base = Path(sys.argv[1]); (base / 'dead' / 'conv-1').mkdir(parents=True);"
        "(base / 'dead' / 'conv-1' / 'x.sqlite').write_bytes(b'x'); (base / 'dead' / 'y.sqlite').write_bytes(b'y');"
        "lock = QLockFile(str(base / 'dead.lock')); assert lock.tryLock(0); os._exit(0)"
    )
    subprocess.run([sys.executable, "-c", crashed, str(base)], check=True)
    assert (base / "dead.lock").exists()

    assert remove_stale(tmp_path) == 2  # os arquivos convertidos, como a linha do Log conta
    assert not (base / "dead").exists() and alive.path.is_dir()
    assert remove_stale(tmp_path) == 0 and remove_stale(tmp_path / "no such folder") == 0
    alive.close()
    assert list(tmp_path.iterdir()) == []  # sem sessao, a pasta do app tambem sai


def test_session_goes_to_the_first_folder_where_a_file_can_be_created(tmp_path: Path) -> None:
    # pasta temporaria do usuario, senao a do sistema, por ultimo a do arquivo aberto
    blocked = tmp_path / "user temp"
    blocked.write_text("a file: no folder can be created inside it", encoding="utf-8")
    session = open_session([blocked, tmp_path / "system temp", tmp_path / "source"])
    assert session.path.parent == tmp_path / "system temp" / NAME and session.path.is_dir()
    session.close()
    assert not (tmp_path / "system temp" / NAME).exists() and not (tmp_path / "source").exists()
    assert open_session([blocked]) is None
    folders = temp_folders()
    assert len(folders) == len(set(folders)) >= 1 and all(folder.is_absolute() for folder in folders)


# Bancos Access reais (copias): MDB2SQL_TEST_ACCDB=<copia.accdb> e, opcional, MDB2SQL_TEST_REFERENCE=<referencia.sqlite>
# (conversao do mesmo .accdb por outro programa). Sem elas o teste e pulado (.accdb nao vai no git)
REAL_ACCDB = os.environ.get("MDB2SQL_TEST_ACCDB")
REFERENCE = os.environ.get("MDB2SQL_TEST_REFERENCE")


@pytest.mark.skipif(not REAL_ACCDB, reason="MDB2SQL_TEST_ACCDB nao definido")
def test_real_access_counts_match_reference_and_readers_agree(monkeypatch, tmp_path) -> None:
    copy = tmp_path / "copy.accdb"
    shutil.copy2(REAL_ACCDB, copy)
    results = {}
    readers = ["mdbtools"] + (["odbc"] if access.odbc_available() else [])
    for reader in readers:
        monkeypatch.setenv("MDB2SQL_ACCESS_READER", reader)
        with DBManager() as manager:
            manager.connect(str(copy), work_dir=tmp_path)
            tables = manager.list_tables()
            counts = {t: manager.get_row_count(t) for t in tables}
            results[reader] = (counts, [_all_rows(manager, t) for t in tables])
    if REFERENCE:
        ref = sqlite3.connect(Path(REFERENCE).resolve().as_uri() + "?mode=ro", uri=True)
        names = [r[0] for r in ref.execute("SELECT name FROM sqlite_master WHERE type = 'table'")]
        expected = {t: ref.execute(f"SELECT COUNT(*) FROM {access.quote(t)}").fetchone()[0] for t in names}
        ref.close()
        assert results["mdbtools"][0] == expected
    if "odbc" in results:  # os dois leitores dao as mesmas tabelas, contagens e celulas
        assert results["odbc"] == results["mdbtools"]
