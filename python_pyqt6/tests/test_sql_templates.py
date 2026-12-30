"""Modelos da aba SQL (1.5.0): o SQL gerado e cada modelo rodando num SQLite e num Access convertido."""
import shutil
import sqlite3
from pathlib import Path

import pytest

from backend import access, export
from backend.db_manager import DBManager
from backend.sql_templates import sql_templates
from shared.i18n import catalog, tr

SAMPLE = Path(__file__).with_name("data") / "sample.mdb"


def test_names_with_space_accent_and_quote_are_quoted() -> None:
    made = dict(sql_templates('Peças "A" 1', "Nº do item", str))  # str: a chave no lugar do texto do idioma
    assert made["sql.tpl.preview"] == 'SELECT * FROM "Peças ""A"" 1" LIMIT 100;'
    assert made["sql.tpl.filter"] == ('SELECT * FROM "Peças ""A"" 1" WHERE CAST("Nº do item" AS VARCHAR)'
                                      " ILIKE '%sql.tpl.word_text%' LIMIT 100;")
    assert made["sql.tpl.empty"].endswith('AS sql.tpl.word_empty FROM "Peças ""A"" 1";')
    assert len(made) == 7 and all(sql.startswith("SELECT ") and sql.endswith(";") for sql in made.values())
    # sem tabela aberta: as palavras do idioma no lugar, e os rotulos do catalogo
    labels, sqls = zip(*sql_templates(None, None, tr))
    assert sqls[5] == 'SELECT DISTINCT "column" FROM "table" ORDER BY "column" LIMIT 100;'
    assert labels == ("Preview rows", "Filter by text", "Sort by column", "Count by value", "Duplicate values",
                      "Distinct values", "Count empty or null")


def _sqlite(tmp_path: Path) -> tuple[DBManager, str]:
    db_file, table = tmp_path / "parts.sqlite", 'Peças "A" 1'
    with sqlite3.connect(db_file) as lite:
        lite.execute(f"CREATE TABLE {access.quote(table)} (\"Nº do item\" INTEGER, nome TEXT)")
        lite.executemany(f"INSERT INTO {access.quote(table)} VALUES (?, ?)",
                         [(1, "texto"), (1, " "), (2, None), (None, "Ana")])
    sqlite3.connect(db_file).close()
    return DBManager(str(db_file)), table


def _access(tmp_path: Path) -> tuple[DBManager, str]:
    if access.mdbtools_dir() is None and not access.odbc_available():
        pytest.skip("sem leitor de Access (.tools/mdbtools ou driver ODBC)")
    copy = tmp_path / "sample.mdb"
    shutil.copy2(SAMPLE, copy)
    manager = DBManager()
    manager.connect(str(copy), work_dir=tmp_path)
    return manager, "points"


@pytest.mark.parametrize("opened", [_sqlite, _access])
def test_every_template_runs_whatever_the_type_of_the_column(tmp_path: Path, opened) -> None:
    manager, table = opened(tmp_path)
    try:
        columns = [column["column_name"] for column in manager.get_table_schema(table)]
        assert len(columns) >= 2
        for column in columns:  # numerica, texto, data...: o ILIKE e o trim passam pelo CAST
            for label, sql in sql_templates(table, column, tr):
                names, rows, _more = manager.execute_query(sql)
                assert names and len(rows) <= 100, (label, column)
        if opened is _sqlite:
            _names, rows, _more = manager.execute_query(sql_templates(table, "nome", tr)[6][1])
            assert rows == [{"total": 4, "empty": 2}]  # o NULL e o so com espaco
            # em espanhol o apelido tem acento e vai sem aspas no SQL: o motor aceita e a coluna sai com ele
            _names, rows, _more = manager.execute_query(sql_templates(table, "nome", catalog("es").__getitem__)[6][1])
            assert rows == [{"total": 4, "vacíos": 2}]
            _names, rows, _more = manager.execute_query(sql_templates(table, "Nº do item", tr)[4][1])
            assert rows == [{"Nº do item": 1, "total": 2}]
            # Exportar > Esquema da tabela com aspa no nome (falhava como o PRAGMA)
            assert len(manager.fetch_rows(*export.schema_export_query(manager, [table], by_table=False))) == 2
    finally:
        manager.close()
