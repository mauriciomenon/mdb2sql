import sqlite3
import threading
from pathlib import Path

import duckdb
import openpyxl
import pytest

from backend.db_manager import MARK_KEY, DBManager
from backend.export import Cancelled, csv_names, export_csv_folder, export_sheets
from backend.terms import (
    _pipeline_cte, active_terms, not_found, number_readings, parse_terms, report_sheets, search_steps, search_terms,
    surviving_marks, table_hits, term_lines,
)


def _noop(*_args) -> None:
    pass


@pytest.fixture(params=[".duckdb", ".sqlite"])
def points(request, tmp_path: Path):
    # a mesma tabela em DuckDB e em SQLite (o Access convertido tambem e lido como SQLite)
    rows = [(50, 238, "U9A", " GENERADOR CGS "), (50, 242, "U9A", "turbina cgi"), (51, 7, "U18A", "Generador cgs x"),
            (52, 8, "u9a", None)]
    path = tmp_path / f"points{request.param}"
    if request.param == ".duckdb":
        with duckdb.connect(str(path)) as conn:
            conn.execute("CREATE TABLE pts (RTUNO INTEGER, PNTNO INTEGER, SUBNAM VARCHAR, PNTNAM VARCHAR)")
            conn.executemany("INSERT INTO pts VALUES (?, ?, ?, ?)", rows)
            conn.execute("CREATE TABLE other (txt VARCHAR)")
            conn.execute("INSERT INTO other VALUES ('turbina CGI'), ('nada')")
    else:
        with sqlite3.connect(path) as conn:
            conn.execute("CREATE TABLE pts (RTUNO INTEGER, PNTNO INTEGER, SUBNAM TEXT, PNTNAM TEXT)")
            conn.executemany("INSERT INTO pts VALUES (?, ?, ?, ?)", rows)
            conn.execute("CREATE TABLE other (txt TEXT)")
            conn.executemany("INSERT INTO other VALUES (?)", [("turbina CGI",), ("nada",)])
        conn.close()
    with DBManager(str(path)) as manager:
        yield manager


def test_parse_terms_trims_skips_empty_and_counts_repeated() -> None:
    # a 1a linha colada do Excel (cabecalho) e um termo como os outros; repetidos sem diferenciar maiusculas
    text = "PNTNAM\r\n  generador cgs  \n\n\tU9A\nGENERADOR CGS\nu9a \n"
    assert parse_terms(text) == (["PNTNAM", "generador cgs", "U9A"], 2)
    assert parse_terms(" \n\n") == ([], 0)


@pytest.mark.parametrize("contains", [False, True])
def test_terms_ignore_accents_as_the_data_tab(tmp_path: Path, contains: bool) -> None:
    # dono 16/12 (pedido 98): "acao" acha "Ação" nos 2 modos, e "ação" depois de "acao" e repetido
    path = tmp_path / "acentos.duckdb"
    with duckdb.connect(str(path)) as conn:
        conn.execute("CREATE TABLE t (id INTEGER, txt VARCHAR)")
        conn.execute("INSERT INTO t VALUES (1, 'Ação'), (2, ' AÇÃO '), (3, 'reação x'), (4, 'outra')")
    with DBManager(str(path)) as manager:
        ids = {r["id"] for r in manager.fetch_rows(*table_hits(search_terms(manager, ["acao"], contains, ["t"], _noop), "t"))}
    assert ids == ({1, 2, 3} if contains else {1, 2})
    assert parse_terms("acao\nAÇÃO\n") == (["acao"], 1)
    with DBManager(str(path)) as manager:  # PR 35: so um acento solto nao acha toda linha
        assert search_terms(manager, ["\u0301"], contains, ["t"], _noop)["hits"] == []


def test_preferences_ignore_blank_and_dash_only_lines() -> None:
    # BRIEF 22: " - " e a linha em branco saem por padrao; "CGS-1" fica; desligadas, viram termo (o vazio uma vez so)
    text = "a\n - \n\nCGS-1\n  \n-\n"
    assert parse_terms(text) == (["a", "CGS-1"], 0)
    assert parse_terms(text, ignore_dash=False) == (["a", "-", "CGS-1"], 1)
    assert parse_terms(text, ignore_blank=False) == (["a", "", "CGS-1"], 1)


def test_box_lines_are_split_like_the_other_three() -> None:
    # revisao 30/11: \r\n, \n ou \r quebram a linha (Go, Tauri e Zig tambem); a quebra no fim nao abre linha; a caixa
    # vazia nao tem linha; "N linhas de entrada" conta todas, a em branco, o "-" e a repetida incluidos
    assert term_lines("") == [] and term_lines("\n") == [""] and term_lines("a\r\n") == ["a"]
    assert term_lines("a\r\n\nb\rc\n") == ["a", "", "b", "c"]
    assert term_lines("a\u2028b") == ["a\u2028b"]  # str.splitlines quebrava aqui; as outras 3 nao
    assert len(term_lines("a\n - \n\nb\na\n")) == 5


def test_contains_lists_the_cells_only_with_the_empty_term() -> None:
    # revisao 30/11: como Go e Tauri, Contem so monta a lista das celulas quando ha o termo vazio
    def sql(columns, terms) -> str:
        return _pipeline_cte("t", columns, [{"terms": terms, "contains": True}], [])[0]

    assert "list_contains" not in sql(["a", "b"], ["x"])
    assert "list_contains" in sql(["a", "b"], [""])
    assert "list_contains" not in sql(["a"], ["x"])
    assert "list_contains" in sql(["a"], ["x", ""])


@pytest.mark.parametrize("contains", [False, True])
def test_a_lone_accent_line_is_not_the_blank_line_repeated(tmp_path: Path, contains: bool) -> None:
    # PR 35 (C, as 4): a linha so com um acento solto (U+0301) e a linha em branco tinham a mesma chave (o fold
    # das duas e ""): a em branco saia como repetida e o termo vazio nao achava as celulas vazias; e a quebra do fim: so a
    # ultima sai, como Go e Rust (o $ do re.sub tirava as duas e a linha em branco sumia)
    assert term_lines("a\n\n") == ["a", ""]
    assert parse_terms("\u0301\n\n", ignore_blank=False) == (["\u0301", ""], 0)
    path = tmp_path / "accent.duckdb"
    with duckdb.connect(str(path)) as conn:
        conn.execute("CREATE TABLE t (id INTEGER, txt VARCHAR)")
        conn.execute("INSERT INTO t VALUES (1, ''), (2, 'x')")
    with DBManager(str(path)) as manager:
        result = search_terms(manager, parse_terms("\u0301\n\n", ignore_blank=False)[0], contains, ["t"], _noop)
        assert [r["id"] for r in manager.fetch_rows(*table_hits(result, "t"))] == [1]


@pytest.mark.parametrize("contains", [False, True])
def test_empty_and_dash_terms_find_empty_and_dash_cells(tmp_path: Path, contains: bool) -> None:
    # o termo vazio acha a celula vazia (sem espacos nas pontas), nunca toda linha, nos 2 modos; "-" e termo comum
    path = tmp_path / "blank.duckdb"
    with duckdb.connect(str(path)) as conn:
        conn.execute("CREATE TABLE t (id INTEGER, txt VARCHAR)")
        conn.execute("INSERT INTO t VALUES (1, ''), (2, '  '), (3, '-'), (4, 'CGS-1'), (5, NULL), (6, 'x')")
    with DBManager(str(path)) as manager:
        result = search_terms(manager, ["", "-"], contains, ["t"], _noop)
        ids = {r["id"] for r in manager.fetch_rows(*table_hits(result, "t"))}
    assert ids == ({1, 2, 3, 4} if contains else {1, 2, 3})


def test_whole_value_ignores_case_and_spaces_and_keeps_the_list_order(points: DBManager) -> None:
    terms = ["u9a", "nothing", "generador cgs", "238"]
    result = search_terms(points, terms, False, points.list_tables(), _noop)
    # numeros como texto; espacos nas pontas da celula e maiusculas nao contam
    assert result["hits"] == [("pts", {0: 3, 2: 1, 3: 1})] and result["rows"] == {"pts": 3}
    rows = points.fetch_rows(*table_hits(result, "pts"))
    # cada linha uma vez, na ordem do primeiro termo que a achou; so as colunas da tabela (BRIEF 19 d)
    assert [r["PNTNO"] for r in rows] == [238, 242, 8]
    assert list(rows[0]) == ["RTUNO", "PNTNO", "SUBNAM", "PNTNAM"]
    assert not_found(result) == ["nothing"]


def test_contains_finds_part_of_the_cell_in_every_table(points: DBManager) -> None:
    result = search_terms(points, ["CGI", "generador"], True, points.list_tables(), _noop)
    assert result["hits"] == [("other", {0: 1}), ("pts", {0: 1, 1: 2})]
    assert [r["PNTNO"] for r in points.fetch_rows(*table_hits(result, "pts"))] == [242, 238, 7]


def test_columns_named_like_our_own_do_not_clash_and_a_late_cancel_cancels(tmp_path: Path) -> None:
    import threading

    from backend.export import Cancelled

    path = tmp_path / "odd.duckdb"
    with duckdb.connect(str(path)) as conn:
        conn.execute("CREATE TABLE t (IDX INTEGER, TERM VARCHAR, mdb2sql_q VARCHAR, q VARCHAR)")
        conn.execute("INSERT INTO t VALUES (1, 'abc', 'x', 'same'), (2, 'zabcz', 'y', 'same')")
        conn.execute("CREATE VIEW v AS SELECT * FROM t")
    with DBManager(str(path)) as manager:
        for contains, rows in ((False, 1), (True, 2)):
            result = search_terms(manager, ["ABC"], contains, ["t"], _noop)
            assert result["hits"] == [("t", {0: rows})]
            assert [r["IDX"] for r in manager.fetch_rows(*table_hits(result, "t"))] == [1, 2][:rows]
        # a view com uma coluna q: a identidade e a linha inteira, nao a coluna q
        keys = [r[MARK_KEY] for r in manager.fetch_rows(*manager.select_table("v", keyed=True))]
        assert keys[0] != keys[1]
        # Cancelar durante a ultima (ou unica) tabela: nada de resultado
        cancel = threading.Event()
        with pytest.raises(Cancelled):
            search_terms(manager, ["abc"], False, ["t"], lambda *_a: cancel.set(), cancel)


def test_number_readings_follow_the_loose_rule() -> None:
    # 13 a): com os dois separadores o ultimo e o decimal; um separador repetido e de milhar; um so: as duas leituras
    assert number_readings("1.234,5") == number_readings("1,234.5") == {1234.5}
    assert number_readings("1.234.567") == number_readings("1,234,567") == {1234567}
    assert number_readings("1,234") == number_readings("1.234") == {1.234, 1234}
    assert number_readings(" 216,0 ") == number_readings("216.0") == number_readings("216") == {216}
    assert number_readings("-0,1") == {-0.1}
    assert number_readings("abc") == number_readings("1,2,3") == number_readings("U9A") == set()


@pytest.mark.parametrize("kind", [".duckdb", ".sqlite"])
def test_whole_value_numbers_match_with_the_loose_rule(tmp_path: Path, kind: str) -> None:
    # 13 a) corrigido pelo BRIEF 20: a leitura frouxa vale so para o TERMO contra as colunas NUMERICAS do schema:
    # 216 acha 216.0 (DOUBLE) e 216 (INTEGER); 0,1 acha 0.10 (DECIMAL); o DOUBLE 1.234 nao casa com 1234. Coluna de
    # texto compara como texto: "216,0", "1.234,5" e "1,234" nao sao lidos como numero
    rows = [(1, 216.0, None, None, None), (2, None, "0.10", None, None), (3, None, None, 216, None),
            (4, None, None, None, "216,0"), (5, None, None, None, "1.234,5"), (6, None, None, None, "2160"),
            (7, None, None, None, "216.5"), (8, 1.234, None, None, None), (9, None, None, None, "1,234"),
            (10, None, None, None, "abc")]
    path = tmp_path / f"n{kind}"
    if kind == ".duckdb":
        with duckdb.connect(str(path)) as conn:
            conn.execute("CREATE TABLE n (id INTEGER, d DOUBLE, m DECIMAL(10,2), i INTEGER, s VARCHAR)")
            conn.executemany("INSERT INTO n VALUES (?, ?, ?, ?, ?)", rows)
    else:
        with sqlite3.connect(path) as conn:
            conn.execute("CREATE TABLE n (id INTEGER, d DOUBLE, m DECIMAL(10,2), i INTEGER, s TEXT)")
            conn.executemany("INSERT INTO n VALUES (?, ?, ?, ?, ?)", rows)
        conn.close()
    with DBManager(str(path)) as manager:
        terms = ["216", "0,1", "1234.5", "1234", "abc", "nothing"]
        result = search_terms(manager, terms, False, ["n"], _noop)
        hits = [r["id"] for r in manager.fetch_rows(*table_hits(result, "n"))]
        assert hits == [1, 3, 2, 10]  # 216: 1, 3; 0,1: 2; abc: 10 (texto igual)
        assert not_found(result) == ["1234.5", "1234", "nothing"]


def test_the_examples_of_the_hint_and_of_the_question_dialog_hold_in_the_engine(tmp_path: Path) -> None:
    # pedido 102 (dono 16/12): cada exemplo da caixa vazia e do ? acha exatamente o que diz e nao acha o resto; dono 16/12
    # 14h: dois ou mais em encontra e em nao encontra. No exemplo de numero do Exato as celulas sem {text} ficam numa
    # coluna numerica; as outras, numa de texto
    from ui.dialogs import EXAMPLES

    path, cells = tmp_path / "examples.duckdb", []
    with duckdb.connect(str(path)) as conn:
        for n, (mode, term, finds, misses) in enumerate(EXAMPLES):
            assert min(len(finds.split(", ")), len(misses.split(", "))) >= 2, (mode, term)
            cells.append(finds.split(", ") + misses.split(", "))
            number = mode == "whole" and number_readings(term)
            conn.execute(f"CREATE TABLE e{n} (id INTEGER, txt VARCHAR, num DOUBLE)")
            conn.executemany(f"INSERT INTO e{n} VALUES (?, ?, ?)", [(i, None, float(v)) if number and "{text}" not in v else (i, v.replace(" {text}", ""), None) for i, v in enumerate(cells[n])])
    with DBManager(str(path)) as manager:
        for n, (mode, term, finds, _misses) in enumerate(EXAMPLES):
            result = search_terms(manager, parse_terms(term)[0], mode == "contains", [f"e{n}"], _noop)
            assert [cells[n][r["id"]] for r in manager.fetch_rows(*table_hits(result, f"e{n}"))] == finds.split(", "), (mode, term)


def test_report_in_every_format(points: DBManager, tmp_path: Path) -> None:
    result = search_terms(points, ["U9A", "zzz", "turbina cgi"], False, points.list_tables(), _noop)
    sheets = report_sheets(result)
    # BRIEF 19 d: so uma aba por tabela com acerto (sem "Resultado Filtro"), as linhas achadas uma vez cada, com as
    # colunas, titulos e tipos da tabela (sem coluna Termo)
    assert [name for name, _query, _params in sheets] == ["other", "pts"]

    assert export_sheets(points, sheets, tmp_path / "r.xlsx", _noop) == 2
    book = openpyxl.load_workbook(tmp_path / "r.xlsx", read_only=True)
    assert book.sheetnames == ["other", "pts"]
    assert list(book["pts"].values) == [("RTUNO", "PNTNO", "SUBNAM", "PNTNAM"), (50, 238, "U9A", " GENERADOR CGS "),
                                        (50, 242, "U9A", "turbina cgi"), (52, 8, "u9a", None)]  # numeros como numero
    book.close()
    for suffix in (".sqlite", ".duckdb"):
        export_sheets(points, sheets, tmp_path / f"r{suffix}", _noop)
        with DBManager(str(tmp_path / f"r{suffix}")) as saved:
            assert saved.list_tables() == ["other", "pts"]
            assert saved.get_row_count("pts") == 3
            assert saved.column_types()["pts"]["PNTNO"] in ("INTEGER", "BIGINT")
    folder = tmp_path / "csv"
    folder.mkdir()
    assert export_csv_folder(points, sheets, folder, _noop) == 2
    assert sorted(p.name for p in folder.iterdir()) == ["other.csv", "pts.csv"]
    assert (folder / "pts.csv").read_text(encoding="utf-8-sig").splitlines()[:2] == [
        "RTUNO,PNTNO,SUBNAM,PNTNAM", "50,238,U9A, GENERADOR CGS "]
    # 1.5.1: cancelada na 2a tabela, a exportacao da pasta nao deixa a 1a nem troca o arquivo que ja estava la (como
    # no Go); nada temporario fica
    first, second = (folder / name for name in csv_names([sheet[0] for sheet in sheets]))
    first.unlink()
    second.write_text("old")
    stop = threading.Event()
    with pytest.raises(Cancelled):
        export_csv_folder(points, sheets, folder, lambda done, *_: stop.set() if done == 1 else None, stop)
    assert [(p.name, p.read_text()) for p in folder.iterdir()] == [(second.name, "old")]


def test_csv_name_replaces_what_windows_refuses() -> None:
    assert csv_names(['a/b:c*d?"e<f>|g']) == ["a_b_c_d__e_f__g.csv"]
    assert csv_names(["Não encontrados"]) == ["Não encontrados.csv"]


def test_row_identity_is_the_rowid_or_the_whole_row(tmp_path: Path) -> None:
    # tabela: rowid do motor (DuckDB e SQLite); view e tabela SQLite WITHOUT ROWID: o texto da linha inteira
    lite = tmp_path / "k.sqlite"
    with sqlite3.connect(lite) as conn:
        conn.execute("CREATE TABLE t (a INTEGER, b TEXT)")
        conn.executemany("INSERT INTO t VALUES (?, ?)", [(1, "x"), (2, "y"), (1, "x")])
        conn.execute("DELETE FROM t WHERE a = 2")
        conn.execute("INSERT INTO t VALUES (3, 'z')")
        conn.execute("CREATE TABLE w (k TEXT PRIMARY KEY, v INT) WITHOUT ROWID")
        conn.execute("INSERT INTO w VALUES ('k1', 1)")
        conn.execute("CREATE VIEW v AS SELECT * FROM t")
    conn.close()
    with DBManager(str(lite)) as manager:
        rows = manager.fetch_rows(*manager.select_table("t", keyed=True))
        assert [r[MARK_KEY] for r in rows] == [1, 3, 4]  # o rowid do SQLite (a linha 2 foi apagada)
        assert [r[MARK_KEY] for r in manager.fetch_rows(*manager.select_table("w", keyed=True))] == ["{'k': k1, 'v': 1}"]
        assert manager.get_row_count("w") == 1  # a aba Dados conta antes de abrir: falhava em "no such column: ROWID"
        view = [r[MARK_KEY] for r in manager.fetch_rows(*manager.select_table("v", keyed=True))]
        assert view[0] == view[1] != view[2]  # linhas iguais tem a mesma identidade
        # marcadas: na ordem da tabela, so as colunas da tabela
        assert manager.fetch_rows(*manager.marked_query("t", [4, 1])) == [{"a": 1, "b": "x"}, {"a": 3, "b": "z"}]
        assert len(manager.fetch_rows(*manager.marked_query("v", [view[0]]))) == 2
    duck = tmp_path / "k.duckdb"
    with duckdb.connect(str(duck)) as conn:
        conn.execute("CREATE TABLE t AS SELECT * FROM (VALUES (1, 'x'), (2, 'y')) v(a, b)")
        # revisao P1: tabela grande (varios grupos de linhas, varredura paralela) e uma view sobre ela
        conn.execute("CREATE TABLE big AS SELECT i AS id FROM range(1000000) r(i)")
        conn.execute("CREATE VIEW big_v AS SELECT id, id % 7 AS m FROM big")
    with DBManager(str(duck)) as manager:
        assert [r[MARK_KEY] for r in manager.fetch_rows(*manager.select_table("t", keyed=True))] == [0, 1]
        marked = [999_000, 500_123, 10, 250_000, 750_000, 130_000]
        assert [r["id"] for r in manager.fetch_rows(*manager.marked_query("big", marked))] == sorted(marked)
        keys = [r[MARK_KEY] for r in manager.fetch_rows(f"SELECT * FROM ({manager.keyed_table('big_v')}) t"
                                                         " WHERE id IN (999000, 10, 600000)")]
        assert [r["id"] for r in manager.fetch_rows(*manager.marked_query("big_v", keys))] == [10, 600_000, 999_000]


def test_search_steps_filter_on_filter_and_step_missing(points: DBManager) -> None:
    tables = points.list_tables()
    steps = [
        {"terms": ["U9A", "MISSING_1"], "contains": False},
        {"terms": ["generador", "MISSING_2"], "contains": True},
        {"terms": ["50", "MISSING_3"], "contains": False},
    ]
    res = search_steps(points, steps, tables, _noop)
    assert res["rows"] == {"pts": 1}
    assert [name for name, _counts in res["hits"]] == ["pts"]
    assert not_found(res) == ["MISSING_1", "MISSING_2", "MISSING_3"]
    assert active_terms(res) == ["U9A", "MISSING_1", "generador", "MISSING_2", "50", "MISSING_3"]
    rows = points.fetch_rows(*table_hits(res, "pts"))
    assert [r["PNTNO"] for r in rows] == [238]

    # remover a etapa do meio tira na hora os nao encontrados dela e reaplica as restantes na ordem
    without_middle = search_steps(points, [steps[0], steps[2]], tables, _noop)
    assert without_middle["rows"] == {"pts": 2}
    assert not_found(without_middle) == ["MISSING_1", "MISSING_3"]
    assert [r["PNTNO"] for r in points.fetch_rows(*table_hits(without_middle, "pts"))] == [238, 242]


def test_table_hits_and_report_sheets_with_marked_keys(points: DBManager, tmp_path: Path) -> None:
    tables = points.list_tables()
    res = search_terms(points, ["U9A", "turbina cgi"], False, tables, _noop)
    keyed_rows = points.fetch_rows(*table_hits(res, "pts", points, keyed=True))
    assert [r["PNTNO"] for r in keyed_rows] == [238, 242, 8]
    chosen_key = keyed_rows[1][MARK_KEY]  # PNTNO = 242

    filtered = points.fetch_rows(*table_hits(res, "pts", points, marked=[chosen_key]))
    assert [r["PNTNO"] for r in filtered] == [242] and MARK_KEY not in filtered[0]

    sheets = report_sheets(res, points, {"pts": {chosen_key}})
    assert [name for name, _q, _p in sheets] == ["pts"]  # "other" nao tem marcadas: fica de fora
    export_sheets(points, sheets, tmp_path / "marked.xlsx", _noop)
    book = openpyxl.load_workbook(tmp_path / "marked.xlsx", read_only=True)
    assert book.sheetnames == ["pts"]
    assert list(book["pts"].values) == [("RTUNO", "PNTNO", "SUBNAM", "PNTNAM"), (50, 242, "U9A", "turbina cgi")]
    book.close()

    # etapa seguinte que descarta PNTNO=242 poda a marca dela; a que sobrevive continua marcada
    key_238 = keyed_rows[0][MARK_KEY]
    narrowed = search_steps(points, [{"terms": ["U9A"], "contains": False}, {"terms": ["generador"], "contains": True}],
                            tables, _noop)
    kept = surviving_marks(points, narrowed, {"pts": {chosen_key, key_238}, "other": {999}})
    assert kept == {"pts": {key_238}}
    cancel = threading.Event()
    cancel.set()
    with pytest.raises(Cancelled):  # o Cancelar clicado enquanto as marcas sao conferidas
        surviving_marks(points, narrowed, {"pts": {key_238}}, cancel)

