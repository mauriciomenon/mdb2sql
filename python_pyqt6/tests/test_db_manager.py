from pathlib import Path

import duckdb
import pytest

from backend.db_manager import MARK_KEY, DBManager
from backend.export import export_database
from backend.terms import search_terms
from shared import i18n


def test_sort_by_a_missing_column_says_it_in_the_app_language(tmp_path: Path) -> None:
    # PY-D3 (auditoria 01/12): o texto do app que chega a barra vem do catalogo ("column not found" aparecia em ingles
    # na tela pt-BR)
    db_file = tmp_path / "s.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        conn.execute("CREATE TABLE t (a INTEGER)")
    manager = DBManager()
    manager.connect(str(db_file))
    i18n.set_language("pt_BR")
    try:
        with pytest.raises(ValueError, match="^Coluna não encontrada: nope$"):
            manager.query_table("t", sort=("nope", False))
    finally:
        i18n.set_language("en")
        manager.close()


def _create_duckdb_file(path: Path) -> None:
    conn = duckdb.connect(str(path), read_only=False)
    conn.close()


@pytest.fixture
def sample_database_path() -> Path:
    return (Path(__file__).resolve().parents[2] / "data" / "sample.duckdb").resolve()


def test_validate_database_path_allows_duckdb(tmp_path: Path) -> None:
    db_file = tmp_path / "sample.duckdb"
    _create_duckdb_file(db_file)

    manager = DBManager()
    manager.connect(str(db_file))
    assert manager.current_db == str(db_file.resolve())


@pytest.mark.parametrize("suffix", [".txt", ".csv", ".xlsx"])
def test_validate_database_path_rejects_bad_ext(tmp_path: Path, suffix: str) -> None:
    bad_file = tmp_path / f"invalid{suffix}"
    bad_file.touch()

    manager = DBManager()
    with pytest.raises(ValueError):
        manager.connect(str(bad_file))


def test_validate_database_path_missing_file_raises(tmp_path: Path) -> None:
    missing = tmp_path / "not_exists.duckdb"
    manager = DBManager()
    with pytest.raises(FileNotFoundError):
        manager.connect(str(missing))


def test_connect_sets_current_db_and_closes_previous(tmp_path: Path) -> None:
    first = tmp_path / "first.duckdb"
    second = tmp_path / "second.duckdb"
    _create_duckdb_file(first)
    _create_duckdb_file(second)

    manager = DBManager()
    manager.connect(str(first))
    first_conn = manager.conn
    assert manager.current_db == str(first.resolve())

    # connect to second should close and reopen
    manager.connect(str(second))
    assert manager.current_db == str(second.resolve())
    assert manager.conn is not first_conn
    assert first_conn is not None
    with pytest.raises(duckdb.ConnectionException):
        first_conn.execute("SHOW TABLES")


def test_close_interrupts_a_running_query(people_db: Path) -> None:
    # fechar o arquivo durante uma consulta longa (busca global, contagem) nao espera o fim dela: a tela nao trava
    import threading
    import time

    manager = DBManager(str(people_db))
    errors: list[Exception] = []

    def run() -> None:
        try:
            manager.execute_query("SELECT sum(i % 7) FROM range(1000000000) r(i)")  # ~7 s sem interromper
        except duckdb.Error as exc:
            errors.append(exc)

    worker = threading.Thread(target=run)
    worker.start()
    deadline = time.monotonic() + 10
    while not manager._cursors and time.monotonic() < deadline:
        time.sleep(0.01)
    time.sleep(0.2)  # a consulta ja esta rodando
    start = time.monotonic()
    manager.close()
    elapsed = time.monotonic() - start
    worker.join(10)

    assert errors and isinstance(errors[0], duckdb.InterruptException), errors
    assert elapsed < 2 and manager.conn is None


def test_table_counts_for_duckdb_and_sqlite_files(tmp_path: Path, people_db: Path) -> None:
    # contagem da lista de tabelas: DuckDB numa consulta so; SQLite (e o convertido do Access) direto pelo sqlite3;
    # tabela que nao da para contar (view com erro) fica None e nao derruba as outras
    import sqlite3

    with duckdb.connect(str(people_db)) as conn:
        conn.execute("CREATE VIEW broken AS SELECT 1 AS s WHERE error('broken view') IS NULL")  # o filtro falha
    manager = DBManager(str(people_db))
    assert manager.table_counts() == {"broken": None, "empty_table": 0, "people": 3}
    manager.close()

    lite_file = tmp_path / "lite.sqlite"
    lite = sqlite3.connect(lite_file)
    lite.execute('CREATE TABLE "a b" (x INTEGER)')
    lite.executemany('INSERT INTO "a b" VALUES (?)', [(i,) for i in range(1234)])
    lite.execute("CREATE TABLE e (y TEXT)")
    lite.commit()
    lite.close()
    manager = DBManager(str(lite_file))
    assert manager.sqlite_file == str(lite_file.resolve())
    assert manager.table_counts() == {"a b": 1234, "e": 0}
    manager.close()
    assert manager.sqlite_file is None


def test_table_counts_stop_between_tables_and_close_waits_for_the_sqlite_count(tmp_path: Path) -> None:
    # o app conta depois de abrir, em segundo plano: `stop` (arquivo fechado ou outro aberto) para entre as tabelas, e
    # close() espera a conexao sqlite3 da contagem fechar (o SQLite convertido do Access e apagado logo depois)
    import sqlite3
    import threading

    db_file = tmp_path / "three.sqlite"
    lite = sqlite3.connect(db_file)
    lite.executescript("CREATE TABLE a (x); CREATE TABLE b (x); CREATE TABLE c (x); INSERT INTO b VALUES (1);")
    lite.close()
    manager = DBManager(str(db_file))
    asked: list[int] = []
    assert manager.table_counts(lambda: asked.append(1) or len(asked) > 2) == {"a": 0, "b": 1}

    inside, release = threading.Event(), threading.Event()

    def stop() -> bool:  # a contagem parada no meio, com a conexao sqlite3 aberta, ate o teste liberar
        inside.set()
        release.wait(10)
        return True

    result: list[dict] = []
    counter = threading.Thread(target=lambda: result.append(manager.table_counts(stop)))
    counter.start()
    assert inside.wait(10)
    closer = threading.Thread(target=manager.close)
    closer.start()
    closer.join(0.3)
    assert closer.is_alive()  # close() espera a contagem
    release.set()
    closer.join(10)
    counter.join(10)
    assert not closer.is_alive() and result == [{}] and manager.conn is None
    db_file.unlink()  # nenhuma conexao ficou com o arquivo aberto


def _views(manager: DBManager) -> list[str]:
    with manager.cursor() as cursor:
        return [row[0] for row in cursor.execute("SELECT view_name FROM duckdb_views() WHERE NOT internal"
                                                 " AND database_name = 'memory' ORDER BY view_name").fetchall()]


def test_schema_has_the_primary_key_when_the_table_has_one(tmp_path: Path) -> None:
    import sqlite3

    from backend.export import schema_export_query

    lite = sqlite3.connect(tmp_path / "k.sqlite")
    lite.execute("CREATE TABLE a (x INTEGER, y TEXT, z INTEGER, PRIMARY KEY (z, x))")
    lite.execute("CREATE TABLE b (x INTEGER)")
    lite.close()
    with duckdb.connect(str(tmp_path / "k.duckdb")) as conn:
        conn.execute("CREATE TABLE a (x INTEGER PRIMARY KEY, y TEXT); CREATE TABLE b (x INTEGER)")
    for name, keys in (("k.sqlite", [2, None, 1]), ("k.duckdb", [1, None])):
        with DBManager(str(tmp_path / name)) as manager:
            assert [column["key"] for column in manager.get_table_schema("a")] == keys, name
            assert "key" not in manager.get_table_schema("b")[0]
            rows = manager.fetch_rows(*schema_export_query(manager, ["a"], by_table=False, key=True))
            assert list(rows[0])[-1] == "Primary key" and [row["Primary key"] for row in rows] == keys


def test_sqlite_without_casts_is_read_directly_without_views(tmp_path: Path) -> None:
    # 2.5: sem DECIMAL/BOOLEAN nem view do SQLite (DB3 .sqlite e o Access convertido) nenhuma view e criada ao abrir:
    # lista, dados, linha marcada (rowid), schema, colunas, busca e aba SQL leem as tabelas do anexo em todo cursor;
    # as tabelas internas do SQLite (sqlite_sequence do AUTOINCREMENT) ficam fora da lista e do esquema exportado
    import sqlite3

    from backend.export import schema_export_query

    db_file = tmp_path / "plain.sqlite"
    lite = sqlite3.connect(db_file)
    lite.execute("CREATE TABLE b (id INTEGER NOT NULL, name TEXT)")
    lite.executemany("INSERT INTO b VALUES (?, ?)", [(1, "Ana"), (2, "Bruno")])
    lite.execute("CREATE TABLE a (x REAL)")
    lite.execute("CREATE TABLE c (n INTEGER PRIMARY KEY AUTOINCREMENT)")
    lite.execute("INSERT INTO c DEFAULT VALUES")
    lite.commit()
    lite.close()
    manager = DBManager(str(db_file))
    try:
        assert _views(manager) == []
        assert manager.list_tables() == ["a", "b", "c"]
        exported = manager.fetch_rows(*schema_export_query(manager, manager.list_tables()))
        assert [tuple(row.values()) for row in exported] == [
            ("a", "x", "REAL", "Yes"), ("b", "id", "INTEGER", "No"), ("b", "name", "TEXT", "Yes"), ("c", "n", "INTEGER", "Yes")]
        assert manager.query_table("b", keyed=True) == [{MARK_KEY: 1, "id": 1, "name": "Ana"},
                                                        {MARK_KEY: 2, "id": 2, "name": "Bruno"}]
        # o tipo e o NOT NULL do arquivo (o DuckDB da BIGINT e VARCHAR), como no C++ (dono 29/12)
        assert manager.get_table_schema("b") == [{"column_name": "id", "column_type": "INTEGER", "null": "NO"},
                                                 {"column_name": "name", "column_type": "TEXT", "null": "YES"}]
        assert {table: manager.table_columns()[table] for table in "ab"} == {"a": ["x"], "b": ["id", "name"]}
        assert manager.column_types()["a"] == {"x": "DOUBLE"}
        assert manager.search_tables("bruno") == [("b", 1)]
        assert manager.execute_query("SELECT count(*) AS n FROM b")[1] == [{"n": 2}]
        assert manager.table_counts() == {"a": 0, "b": 2, "c": 1}
    finally:
        manager.release()


def test_schema_of_a_sqlite_file_follows_the_column_order(tmp_path: Path) -> None:
    import sqlite3
    from contextlib import closing

    names = [f"c{i}" for i in range(12)]  # a coluna 10 depois da 9, nao da 1
    with closing(sqlite3.connect(tmp_path / "wide.sqlite")) as lite:
        lite.execute(f"CREATE TABLE t ({', '.join(names)})")  # sem tipo declarado: vazio, como no arquivo
    manager = DBManager(str(tmp_path / "wide.sqlite"))
    try:
        assert [tuple(c.values()) for c in manager.get_table_schema("t")] == [(name, "", "YES") for name in names]
    finally:
        manager.release()


def test_sqlite_with_a_cast_or_a_view_gets_one_view_per_table(tmp_path: Path) -> None:
    # uma coluna DECIMAL/BOOLEAN ou uma view do SQLite: todas as tabelas ganham view (numa transacao), cada nome uma vez
    import sqlite3
    from decimal import Decimal

    db_file = tmp_path / "typed.sqlite"
    lite = sqlite3.connect(db_file)
    lite.execute("CREATE TABLE plain (id INTEGER)")
    lite.execute("INSERT INTO plain VALUES (7)")
    lite.execute("CREATE TABLE money (price DECIMAL(19,4) NOT NULL, ok BOOLEAN)")
    lite.execute("INSERT INTO money VALUES ('12.3400', 1)")
    lite.execute("CREATE VIEW v AS SELECT id FROM plain")
    lite.commit()
    lite.close()
    manager = DBManager(str(db_file))
    try:
        assert _views(manager) == ["money", "plain", "v"]
        assert manager.list_tables() == ["money", "plain", "v"]
        assert manager.query_table("money") == [{"price": Decimal("12.3400"), "ok": True}]
        assert manager.column_types()["money"] == {"price": "DECIMAL(19,4)", "ok": "BOOLEAN"}
        assert [tuple(c.values()) for c in manager.get_table_schema("money")] == [("price", "DECIMAL(19,4)", "NO"), ("ok", "BOOLEAN", "YES")]
        assert manager.table_columns() == {"money": ["price", "ok"], "plain": ["id"], "v": ["id"]}
        assert manager.query_table("v") == [{"id": 7}]
    finally:
        manager.release()


def test_a_sqlite_view_over_a_dropped_table_does_not_stop_the_file(tmp_path: Path) -> None:
    # pendencia 412 (Python, Go e Zig nao abriam o arquivo; o Rust abre): a view que nao se le fica na lista, sem
    # contagem, e so ela da o erro do SQLite ao abrir
    import sqlite3

    db_file = tmp_path / "view.sqlite"
    lite = sqlite3.connect(db_file)
    lite.executescript("CREATE TABLE boa (id INTEGER); INSERT INTO boa VALUES (1); CREATE TABLE apagada (id INTEGER);"
                       "CREATE VIEW quebrada AS SELECT * FROM apagada; DROP TABLE apagada;")
    lite.close()
    manager = DBManager(str(db_file))
    try:
        assert (manager.list_tables(), manager.table_counts()) == (["boa", "quebrada"], {"boa": 1, "quebrada": None})
        assert (manager.query_table("boa"), manager.table_columns()) == ([{"id": 1}], {"boa": ["id"]})
        with pytest.raises(ValueError, match="no such table: main.apagada"):
            manager.query_table("quebrada")
        # as pesquisas em todas as tabelas passam pela view quebrada e acham nas outras (PR 36)
        found = search_terms(manager, ["1"], False, manager.list_tables(), lambda *_: None)
        assert (manager.search_tables("1"), [table for table, _ in found["hits"]]) == ([("boa", 1)], ["boa"])
        # a exportacao do arquivo inteiro para num erro, como nas outras 3 (o README diz; PR 36); aqui o do DuckDB
        for name in ("todas.xlsx", "todas.duckdb"):
            with pytest.raises(duckdb.CatalogException, match="quebrada does not exist"):
                export_database(manager, tmp_path / name, lambda *_: None)
    finally:
        manager.release()


READS = ("SELECT count(*) FROM people", "WITH p AS (SELECT * FROM people) SELECT name FROM p", "SHOW TABLES",
         "DESCRIBE people", "SUMMARIZE people", "EXPLAIN SELECT * FROM people", "EXPLAIN ANALYZE SELECT * FROM people",
         "PRAGMA table_info('people')", "VALUES (1)", "FROM people", "select 1; select 2",
         "SELECT * FROM range(3)", "SELECT * FROM query_table('people')", "PIVOT people ON name USING count(*)")
WRITES = ("CREATE TABLE made (a INT)", "CREATE TEMP TABLE made AS SELECT 1", "CREATE VIEW made AS SELECT 1",
          "INSERT INTO people VALUES (4, 'Dora', 1)", "UPDATE people SET name = 'x'", "DELETE FROM people",
          "DROP TABLE people", "ALTER TABLE people ADD COLUMN z INT", "ATTACH ':memory:' AS made", "SET threads = 1",
          "PRAGMA threads = 1", "COPY people TO 'made.csv'", "SELECT 1; DROP TABLE people", "CHECKPOINT",
          "CALL pragma_version()", "BEGIN", "LOAD sqlite", "EXPORT DATABASE 'made'", "VACUUM",
          # SELECT que chama uma funcao que anexa (troca as views da memoria), grava ou roda outro SQL
          "SELECT * FROM sqlite_attach('made.sqlite', overwrite=true)", "SELECT * FROM SQLITE_ATTACH('made.sqlite')",
          "WITH a AS (SELECT * FROM sqlite_attach('made.sqlite')) SELECT 1",
          "SELECT * FROM people WHERE id IN (SELECT 1 FROM sqlite_attach('made.sqlite'))",
          "SELECT * FROM sqlite_query('made.sqlite', 'DELETE FROM people')",
          "SELECT * FROM query('SELECT * FROM sqlite_attach(''made.sqlite'')')", "SELECT * FROM checkpoint()",
          "SELECT * FROM force_checkpoint()", "SELECT * FROM enable_logging()",
          "EXPLAIN ANALYZE SELECT * FROM sqlite_attach('made.sqlite')",
          # auditoria 1.5.1: EXPLAIN ANALYZE roda o comando; um COPY ... TO gravava o arquivo (a transacao so de leitura
          # nao impede), como o Tauri ja recusava
          "EXPLAIN ANALYZE COPY people TO 'made.csv'", "explain analyse copy (select 1) to 'made2.csv'",
          "EXPLAIN (ANALYZE) COPY people TO 'made3.csv'", "EXPLAIN ANALYZE SELECT 1; SELECT 2",
          "EXPLAIN ANALYZE /* x */ COPY people TO 'made4.csv'", "EXPLAIN (FORMAT 'json') SELECT 1",
          "EXPLAIN ANALYZE (FORMAT JSON) COPY people TO 'made5.csv'")  # 1.5.1: o texto de dentro nao e comando
# o tipo e de leitura (EXPLAIN, PRAGMA), mas rodariam uma escrita: o motor recusa (transacao so de leitura)
ENGINE_REFUSED = ("EXPLAIN ANALYZE CREATE TABLE made AS SELECT 1", "EXPLAIN ANALYZE DELETE FROM people",
                  "IMPORT DATABASE 'made'", "CREATE TABLE made AS PIVOT people ON name USING count(*)")
# PIVOT (tipo MULTI) roda; um CREATE TEMP ... AS PIVOT roda na transacao so de leitura, desfeita: nada fica (conferido
# no catalogo no fim do teste)
LEFT_NOTHING = ("CREATE TEMP TABLE made AS PIVOT people ON name USING count(*)",
                "CREATE TEMP TABLE people AS PIVOT people ON name USING count(*)")


@pytest.mark.parametrize("kind", ["duckdb", "sqlite"])
def test_sql_tab_runs_only_read_statements_and_nothing_changes(tmp_path: Path, people_db: Path, kind: str, monkeypatch) -> None:
    # arquivo DuckDB (so leitura) e arquivo SQLite (anexado so leitura a um DuckDB em memoria, onde dava para criar)
    import sqlite3

    monkeypatch.chdir(tmp_path)  # um COPY/EXPORT que passasse gravaria aqui
    db_file = people_db
    if kind == "sqlite":
        db_file = tmp_path / "people.sqlite"
        with sqlite3.connect(db_file) as lite:
            lite.execute("CREATE TABLE people (id INTEGER, name TEXT, score REAL)")
            lite.executemany("INSERT INTO people VALUES (?, ?, ?)", [(1, "Ana", 9.5), (2, "Bruno", None)])
        sqlite3.connect(db_file).close()
    before = sorted(p.name for p in tmp_path.iterdir())
    manager = DBManager(str(db_file))
    rows = manager.get_row_count("people")
    with manager.cursor() as cursor:
        catalog = cursor.execute("SELECT database_name, schema_name, table_name FROM duckdb_tables()"
                                 " UNION ALL SELECT database_name, schema_name, view_name FROM duckdb_views()"
                                 " WHERE NOT internal ORDER BY ALL").fetchall()

    for query in READS:
        columns, _rows, _more = manager.execute_query(query)
        assert columns, query
    for query in WRITES:
        with pytest.raises(PermissionError, match="only reads the database"):
            manager.execute_query(query)
    for query in ENGINE_REFUSED:
        with pytest.raises((PermissionError, duckdb.Error)):
            manager.execute_query(query)
    for query in LEFT_NOTHING:
        manager.execute_query(query)
    assert manager.execute_query("SELECT name FROM people ORDER BY id")[0] == ["name"]  # a tabela do arquivo, nao a temporaria
    with pytest.raises(duckdb.ParserException):  # erro de sintaxe continua sendo o erro do motor
        manager.execute_query("selec 1")

    with manager.cursor() as cursor:
        assert cursor.execute("SELECT database_name, schema_name, table_name FROM duckdb_tables()"
                              " UNION ALL SELECT database_name, schema_name, view_name FROM duckdb_views()"
                              " WHERE NOT internal ORDER BY ALL").fetchall() == catalog
        assert cursor.execute("SELECT count(*) FROM duckdb_databases()").fetchone()[0] in (2, 3, 4)
        assert cursor.execute("SELECT current_setting('threads')").fetchone()[0] != 1
    assert manager.get_row_count("people") == rows
    manager.close()
    assert sorted(p.name for p in tmp_path.iterdir()) == before


def test_duckdb_real_query_sample(sample_database_path: Path) -> None:
    if not sample_database_path.exists():
        pytest.skip("sample.duckdb not found")

    manager = DBManager()

    manager.connect(str(sample_database_path))
    try:
        tables = manager.list_tables()
        assert {"RANGER_SOACCU", "RANGER_SOGEN", "RANGER_SOVARS"}.issubset(set(tables))

        rows = manager.query_table("RANGER_SOACCU", limit=5)
        assert len(rows) > 0
        count = manager.get_row_count("RANGER_SOACCU")
        assert count >= len(rows)
    finally:
        manager.close()


def test_window_alive_at_exit_keeps_no_duckdb_type_alive(tmp_path: Path) -> None:
    # F5: o PyQt segura a janela ate o fim do processo (lambdas nos sinais); as anotacoes do DBManager que ela alcanca
    # nao podem prender os tipos do duckdb, senao o nanobind avisa "leaked 27 instances" ao sair (sem conexao aberta)
    import os
    import subprocess
    import sys

    code = ("from PyQt6.QtWidgets import QApplication; from ui.main_window import MainWindow;"
            " app = QApplication([]); win = MainWindow()")
    # a pasta temporaria tambem e a do teste: a janela que nunca fecha deixaria a sessao dela no %TEMP% do usuario
    env = {**os.environ, "QT_QPA_PLATFORM": "offscreen", "MDB2SQL_SETTINGS": str(tmp_path / "settings.ini"),
           "TEMP": str(tmp_path), "TMP": str(tmp_path), "TMPDIR": str(tmp_path),
           "PYTHONPATH": str(Path(__file__).resolve().parents[1] / "src")}
    done = subprocess.run([sys.executable, "-c", code], env=env, capture_output=True, text=True, timeout=120,
                          creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    assert done.returncode == 0, done.stderr
    assert "nanobind: leaked" not in done.stderr, done.stderr
