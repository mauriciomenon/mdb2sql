import errno
import os
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

import duckdb
import openpyxl
import pytest

from backend import export
from backend.db_manager import DBManager
from backend.export import Cancelled, default_open_dir, default_save_dir, export_database, export_result, sheet_name
from shared import i18n


def test_export_to_sqlite_keeps_decimals_numeric(tmp_path: Path) -> None:
    # DECIMAL exportado como texto faria "> 20", ORDER BY e SUM compararem texto (precos do nwind.mdb)
    source = tmp_path / "prices.duckdb"
    prices = [18, 19, 10, 22, 21.35, 25, 30, 40, 97, 31, 21, 38, 6, 23.25, 15.5, 17.45, 39, 62.5, 9.2, 81, 10, 21.05,
              9, 4.5, 14, 31.23, 43.9, 45.6, 123.79, 25.89, 12.5, 32, 2.5, 14, 18, 19, 26, 263.5]
    with duckdb.connect(str(source)) as conn:
        conn.execute("CREATE TABLE Products (UnitPrice DECIMAL(19,4))")
        conn.executemany("INSERT INTO Products VALUES (?)", [[str(p)] for p in prices])
    out = tmp_path / "prices.sqlite"
    with DBManager(str(source)) as manager:
        export_database(manager, out, _noop)

    lite = sqlite3.connect(out)
    expected = sorted(p for p in prices if p > 20)
    # a coluna com o tipo da origem (o schema: BRIEF 20); as contas abaixo provam que ela tem numero
    assert lite.execute("PRAGMA table_info(Products)").fetchone()[2] == "DECIMAL(19,4)"
    count, total = lite.execute("SELECT count(*), round(sum(UnitPrice), 2) FROM Products WHERE UnitPrice > 20").fetchone()
    assert (count, total) == (len(expected), round(sum(expected), 2))
    top = [r[0] for r in lite.execute("SELECT UnitPrice FROM Products ORDER BY UnitPrice DESC LIMIT 3")]
    lite.close()
    assert top == [263.5, 123.79, 97.0]


def _noop(*_args) -> None:
    pass


def test_every_output_keeps_the_columns_titles_and_types(tmp_path: Path) -> None:
    # BRIEF 19 c: tabela atual, marcadas, resultado do SQL e Salvar como: as mesmas colunas, titulos, ordem e tipos
    # da tabela; no Excel numero e celula numerica, data e data, NULL vazio; nenhuma coluna a mais
    from backend.db_manager import MARK_KEY

    db_file = tmp_path / "typed.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        conn.execute("CREATE TABLE t (RTUNO BIGINT, PNTNO INTEGER, BIAS DOUBLE, PRECO DECIMAL(19,4), QUANDO TIMESTAMP,"
                     " ATIVO BOOLEAN, NOME VARCHAR)")
        conn.execute("INSERT INTO t VALUES (50, 238, 0.5, 12.3456, TIMESTAMP '2026-07-14 10:11:12', true, 'U9A'),"
                     " (51, NULL, NULL, NULL, NULL, NULL, NULL)")
    header = ("RTUNO", "PNTNO", "BIAS", "PRECO", "QUANDO", "ATIVO", "NOME")
    with DBManager(str(db_file)) as manager:
        keys = [row[MARK_KEY] for row in manager.fetch_rows(*manager.select_table("t", keyed=True))]
        outputs = {"table": manager.select_table("t"), "marked": manager.marked_query("t", keys), "sql": ("SELECT * FROM t", [])}
        for name, (query, params) in outputs.items():
            export_result(manager, query, "t", tmp_path / f"{name}.xlsx", _noop, params=params)
        for suffix in (".xlsx", ".duckdb", ".sqlite"):
            export_database(manager, tmp_path / f"saved{suffix}", _noop)
        source_types = manager.column_types()["t"]
    for name in (*outputs, "saved"):
        sheet = openpyxl.load_workbook(tmp_path / f"{name}.xlsx")["t"]
        assert tuple(c.value for c in sheet[1]) == header, name
        assert [c.data_type for c in sheet[2]] == ["n", "n", "n", "n", "d", "b", "s"], name
        assert sheet["A2"].value == 50 and sheet["B2"].value == 238 and sheet["D2"].value == 12.3456, name
        assert [c.value for c in sheet[3]] == [51, None, None, None, None, None, None], name
    with DBManager(str(tmp_path / "saved.duckdb")) as saved:
        assert saved.column_types()["t"] == source_types
    with DBManager(str(tmp_path / "saved.sqlite")) as saved:
        types = saved.column_types()["t"]
        assert list(types) == list(header) and types["NOME"] == "VARCHAR"
        assert all(kind != "VARCHAR" for column, kind in types.items() if column != "NOME"), types
        assert types["PRECO"] == "DECIMAL(19,4)" and types["ATIVO"] == "BOOLEAN" and types["QUANDO"] == "TIMESTAMP"
        row = saved.query_table("t")[0]
        assert (row["RTUNO"], row["PNTNO"], row["ATIVO"], str(row["QUANDO"])) == (50, 238, True, "2026-07-14 10:11:12")


def test_sheet_name_rules() -> None:
    used = {"history"}
    long_name = "RANGER_SOSTAT_WITH_A_VERY_LONG_TABLE_NAME"

    assert sheet_name("a/b:c*d?e[f]g\\h", 1, used) == "a_b_c_d_e_f_g_h"
    assert sheet_name(long_name, 1, used) == long_name[:31]
    assert sheet_name(long_name, 2, used) == long_name[:27] + " (2)"
    # mesmo nome depois de cortar (ou so com maiusculas diferentes): ganha ~2, ~3 sem passar de 31
    assert sheet_name(long_name.lower(), 1, used) == long_name.lower()[:29] + "~2"
    assert sheet_name(long_name, 1, used) == long_name[:29] + "~3"
    assert sheet_name("History", 1, used) == "History~2"
    assert sheet_name("'quoted'", 1, used) == "quoted"
    # Emoji (2 unidades UTF-16) nao pode estourar 31 unidades UTF-16 no Excel
    emoji_name = sheet_name("X" * 30 + "\U0001F600", 1, used)
    assert len(emoji_name.encode("utf-16-le")) // 2 <= 31
    assert export._sqlite_type("HUGEINT") == "TEXT"
    assert export._sqlite_type("UHUGEINT") == "TEXT"
    assert export._sqlite_type("UBIGINT") == "TEXT"
    assert all(len(name.encode("utf-16-le")) // 2 <= 31 for name in used)


def test_default_save_dir(tmp_path: Path) -> None:
    source = tmp_path / "db" / "base.accdb"
    source.parent.mkdir()
    last = tmp_path / "last"
    last.mkdir()

    assert default_save_dir(source, str(last)) == source.parent
    assert default_save_dir(None, str(last)) == last
    assert default_save_dir(None, str(tmp_path / "gone")) == Path.home()
    assert default_save_dir(None, None) == Path.home()


def test_default_open_dir(tmp_path: Path) -> None:
    # 1.5.1: Arquivo > Abrir comeca na pasta das Preferencias; sem ela (ou sumida), em Downloads; senao na do usuario
    chosen, downloads = tmp_path / "bancos", tmp_path / "Downloads"
    chosen.mkdir()
    downloads.mkdir()
    assert default_open_dir(str(chosen), str(downloads)) == chosen
    assert default_open_dir("", str(downloads)) == downloads
    assert default_open_dir(str(tmp_path / "gone"), str(downloads)) == downloads
    assert default_open_dir(None, str(tmp_path / "gone")) == Path.home()


@pytest.fixture
def manager(people_db: Path):
    with DBManager(str(people_db)) as opened:
        yield opened


@pytest.mark.parametrize("suffix", [".duckdb", ".sqlite"])
def test_export_database_keeps_tables_and_rows(manager: DBManager, tmp_path: Path, suffix: str) -> None:
    out = tmp_path / f"copy{suffix}"
    steps = []

    assert export_database(manager, out, lambda *a: steps.append(a)) == 2
    assert steps[-1] == (2, 2, "")
    with DBManager(str(out)) as copy:
        assert copy.list_tables() == ["empty_table", "people"]
        assert copy.get_row_count("people") == 3
        assert copy.execute_query("SELECT name, score FROM people ORDER BY id")[1][2] == {"name": "carla", "score": 7.25}
    # o ATTACH da exportacao nao fica preso ao banco aberto
    with manager.cursor() as cursor:
        assert "export_db" not in {row[0] for row in cursor.execute("SHOW DATABASES").fetchall()}


def test_sqlite_big_integers_stay_numbers_when_they_fit(tmp_path: Path) -> None:
    # sum() de inteiros da HUGEINT: ia sempre como TEXT e no SQLite "3" > "100". O que passa de 64 bits para a gravacao,
    # que recomeca com a escolha: o maior valor aceito ou o texto exato (dono 28/12)
    src, out = tmp_path / "big.duckdb", tmp_path / "big.sqlite"
    with duckdb.connect(str(src)) as conn:
        conn.execute("CREATE TABLE t (h HUGEINT, u UBIGINT, big HUGEINT)")
        conn.execute("INSERT INTO t VALUES (100, 9223372036854775807, 9223372036854775809), (20, 1, 2), (3, NULL, NULL)")
    with DBManager(str(src)) as manager:
        with pytest.raises(export.WideIntegers) as asked:
            export_database(manager, out, _noop)
        assert asked.value.columns == [("t", "big", 1, 9223372036854775809)]
        assert [p.name for p in tmp_path.iterdir()] == ["big.duckdb"]
        for wide, kind, saved in (("limit", "INTEGER", 2**63 - 1), ("text", "TEXT", "9223372036854775809")):
            export_database(manager, out, _noop, wide=wide)
            lite = sqlite3.connect(out)
            try:
                assert [r[2] for r in lite.execute("PRAGMA table_info(t)")] == ["INTEGER", "INTEGER", kind]
                assert lite.execute("SELECT h FROM t ORDER BY h").fetchall() == [(3,), (20,), (100,)]
                assert lite.execute("SELECT u, big FROM t WHERE h = 100").fetchone() == (2**63 - 1, saved)
            finally:
                lite.close()


def test_export_database_xlsx_one_sheet_per_table_and_split(manager: DBManager, tmp_path: Path, monkeypatch) -> None:
    monkeypatch.setattr(export, "MAX_SHEET_ROWS", 2)  # 3 linhas de people viram 2 abas
    out = tmp_path / "all.xlsx"

    export_database(manager, out, _noop)

    book = openpyxl.load_workbook(out, read_only=True)
    assert book.sheetnames == ["empty_table", "people", "people (2)"]
    rows = {name: list(book[name].iter_rows(values_only=True)) for name in book.sheetnames}
    assert rows["empty_table"] == [("code", "label")]
    assert rows["people"] == [("id", "name", "score"), (1, "Ana", 9.5), (2, "Bruno", None)]
    assert rows["people (2)"] == [("id", "name", "score"), (10, "carla", 7.25)]
    book.close()


def test_export_result_csv_utf8_bom(manager: DBManager, tmp_path: Path) -> None:
    out = tmp_path / "people.csv"

    assert export_result(manager, "SELECT id, name FROM people ORDER BY id", "people", out, _noop) == 3
    data = out.read_bytes()
    assert data.startswith(b"\xef\xbb\xbf")
    assert data.decode("utf-8-sig").splitlines() == ["id,name", "1,Ana", "2,Bruno", "10,carla"]


@pytest.mark.parametrize("suffix", [".sqlite", ".duckdb"])
def test_one_result_goes_to_a_new_database_file(manager: DBManager, tmp_path: Path, suffix: str) -> None:
    # tabela, marcadas e SQL em SQLite e DuckDB (dono 31/12, nas 5): uma tabela so, os nomes de coluna como na tela, sem
    # repetir (SQLite e DuckDB nao diferenciam maiusculas); o ; e o comentario do fim, varios comandos e PRAGMA tambem gravam
    def rows(name: str, query: str, params=()) -> tuple[int, list[str], list[tuple]]:
        out = tmp_path / f"out_{name}{suffix}"
        count = export_result(manager, query, name, out, _noop, params=params)
        with (duckdb if suffix == ".duckdb" else sqlite3).connect(str(out)) as conn:
            found = conn.execute(f'SELECT * FROM "{name}"')
            return count, [c[0] for c in found.description], found.fetchall()

    assert rows("people", "SELECT id, name FROM people WHERE id > ? ORDER BY id", [1])[:2] == (2, ["id", "name"])
    assert rows("twice", "SELECT 1 AS a, 2 AS a, 3 AS A") == (1, ["a", "a_2", "A_3"], [(1, 2, 3)])
    assert rows("last", "SELECT 1 AS x; SELECT count(*) AS n, sum(id) - sum(id) AS z FROM people; -- fim") == (1, ["n", "z"], [(3, 0)])
    assert rows("info", "PRAGMA table_info('people')")[0] == 3
    with pytest.raises(ValueError, match="open database|aberto"):  # nunca por cima do arquivo aberto
        export_result(manager, "SELECT 1 AS n", "n", Path(manager.current_db), _noop)


def test_texts_over_the_excel_limit_are_cut_and_counted(manager: DBManager, tmp_path: Path) -> None:
    # 32.767 unidades UTF-16 por celula: o emoji (2 unidades) no limite sai inteiro; a tela avisa quantos foram cortados
    query = ("SELECT * FROM (VALUES (1, repeat('a', 40000)), (2, repeat('a', 32767)),"
             " (3, repeat('a', 32766) || chr(128512))) t(id, txt)")
    done = export_result(manager, query, "t", tmp_path / "t.xlsx", _noop)
    assert (done, done.cut) == (3, 2)
    book = openpyxl.load_workbook(tmp_path / "t.xlsx", read_only=True)
    assert [len(row[1]) for row in list(book.active.values)[1:]] == [32767, 32767, 32766]
    book.close()
    assert export.export_sheets(manager, [("t", query, ()), ("u", query, ())], tmp_path / "all.xlsx", _noop).cut == 4


def test_csv_folder_gives_each_table_its_own_file(manager: DBManager, tmp_path: Path) -> None:
    # nomes que so diferem no que um arquivo nao aceita (ou nas maiusculas) davam o mesmo arquivo: o CSVNames do Go
    folder = tmp_path / "csv"
    folder.mkdir()
    sheets = [(name, "SELECT ? AS n", (index,)) for index, name in enumerate(["a/b", "a:b", "X", "x"])]
    assert export.export_csv_folder(manager, sheets, folder, _noop) == 4
    assert {p.name: p.read_text(encoding="utf-8-sig").splitlines() for p in folder.iterdir()} == {
        "a_b.csv": ["n", "0"], "a_b (2).csv": ["n", "1"], "X.csv": ["n", "2"], "x (2).csv": ["n", "3"]}
    assert export.csv_names(["a/b", "A_B", "CON", "x.", 'q:"*?<>|\\']) == [
        "a_b.csv", "A_B (2).csv", "_CON.csv", "x.csv", "q" + "_" * 8 + ".csv"]


def test_csv_folder_keeps_the_old_files_when_one_cannot_be_replaced(manager: DBManager, tmp_path: Path, monkeypatch) -> None:
    # b.csv preso por outro programa (aberto no Excel): a pasta fica como estava, sem a.csv novo nem sobra
    folder = tmp_path / "csv"
    folder.mkdir()
    for name in ("a.csv", "b.csv"):
        (folder / name).write_text("old")
    replace = os.replace

    def held(src, dst) -> None:  # o Windows nao renomeia o arquivo aberto sem compartilhar a exclusao, nem para ele
        if folder / "b.csv" in (Path(src), Path(dst)):
            raise PermissionError("held by another program")
        replace(src, dst)

    monkeypatch.setattr(export.os, "replace", held)
    with pytest.raises(PermissionError) as failed:
        export.export_csv_folder(manager, [(name, "SELECT 1 AS n", ()) for name in ("a", "b")], folder, _noop)
    assert str(failed.value).partition("\n")[0] == i18n.tr("error.cannot_write")
    assert [(p.name, p.read_text()) for p in sorted(folder.iterdir())] == [("a.csv", "old"), ("b.csv", "old")]


# disco so leitura (EROFS): tambem a frase de nao poder gravar na 1a linha e a pasta guardada na de baixo
@pytest.mark.parametrize("failure", [lambda: PermissionError("held by another program"),
                                     lambda: OSError(errno.EROFS, "read-only")], ids=["held", "read-only"])
def test_csv_folder_undo_tries_every_file_and_keeps_the_backup(manager: DBManager, tmp_path: Path, monkeypatch, failure) -> None:
    # o desfazer nao para no primeiro erro (b.csv e c.csv voltam); o a.csv antigo, que nao voltou, fica na pasta
    # temporaria e a mensagem diz qual
    folder = tmp_path / "csv"
    folder.mkdir()
    for name in ("a.csv", "b.csv", "c.csv"):
        (folder / name).write_text("old")
    replace = os.replace

    def failing(src, dst) -> None:  # o c.csv novo nao entra (desfaz tudo) e o a.csv antigo nao volta
        if (Path(src).name, Path(dst)) in {("c.csv", folder / "c.csv"), ("a.csv.old", folder / "a.csv")}:
            raise failure()
        replace(src, dst)

    monkeypatch.setattr(export.os, "replace", failing)
    with pytest.raises(PermissionError) as failed:
        export.export_csv_folder(manager, [(name, "SELECT 1 AS n", ()) for name in "abc"], folder, _noop)
    assert [(p.name, p.read_text()) for p in sorted(folder.glob("*.csv"))] == [("b.csv", "old"), ("c.csv", "old")]
    kept = next(folder.glob(".mdb2sql-export-*"))
    assert (kept / "a.csv.old").read_text() == "old"
    assert str(failed.value).splitlines()[:2] == [i18n.tr("error.cannot_write"), i18n.tr("error.old_files_kept", path=kept)]


def test_csv_folder_keeps_a_user_folder_with_the_temporary_name(manager: DBManager, tmp_path: Path, monkeypatch) -> None:
    # o primeiro nome sorteado e o de uma pasta do usuario: o mkdtemp tenta outro (antes o finally a apagava)
    mine = tmp_path / "csv" / ".mdb2sql-export-taken"
    mine.mkdir(parents=True)
    (mine / "keep.txt").write_text("mine")
    monkeypatch.setattr(tempfile, "_get_candidate_names", lambda: iter(["taken", "free"]))
    assert export.export_csv_folder(manager, [("a", "SELECT 1 AS n", ())], mine.parent, _noop) == 1
    assert (mine / "keep.txt").read_text() == "mine"


def test_export_result_xlsx_keeps_text_that_looks_like_formula(tmp_path: Path) -> None:
    db_file = tmp_path / "f.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        conn.execute(
            "CREATE TABLE t AS SELECT '=1+1' AS formula, 'http://x' AS url, TIMESTAMP '2026-07-14 01:02:03' AS ts, "
            "'\\x00\\x01'::BLOB AS bin, TIMESTAMP '1800-01-02 03:04:05' AS old, 1.5::DECIMAL(10,2) AS dec"
        )
    with DBManager(str(db_file)) as manager:
        export_result(manager, "SELECT * FROM t", "t", tmp_path / "t.xlsx", _noop)
        export_result(manager, "SELECT bin, true AS ok FROM t", "t", tmp_path / "t.csv", _noop)
        # a data com fuso: o duckdb so a entrega com o pytz, e a tabela nao abria
        assert manager.fetch_rows("SELECT TIMESTAMPTZ '2026-12-31 12:00:00+00' AS t")[0]["t"].timestamp() == 1798718400
    sheet = openpyxl.load_workbook(tmp_path / "t.xlsx")["t"]
    assert [c.value for c in sheet[2]][:2] == ["=1+1", "http://x"]
    assert sheet["A2"].data_type == "s"
    assert str(sheet["C2"].value) == "2026-07-14 01:02:03"
    # binario em hex e data que o Excel nao representa como texto, em vez de erro ou numero negativo
    assert [c.value for c in sheet[2]][3:] == ["0001", "1800-01-02 03:04:05", 1.5]
    assert (tmp_path / "t.csv").read_text(encoding="utf-8-sig").splitlines() == ["bin,ok", "0001,true"]
    # BRIEF 19 c: o numero e celula numerica, a data e data (nada vira texto)
    assert sheet["F2"].data_type == "n" and sheet["C2"].is_date


def test_excel_columns_fit_their_content(manager: DBManager, tmp_path: Path) -> None:
    # BRIEF 19 g: cada coluna com a largura do maior texto (cabecalho ou celula) + margem, sem arrastar no Excel
    out = tmp_path / "people.xlsx"
    export_result(manager, "SELECT id, name || ' da Silva Sauro' AS name, score FROM people", "people", out, _noop)
    sheet = openpyxl.load_workbook(out)["people"]
    widths = {column: sheet.column_dimensions[column].width for column in "ABC"}
    assert widths["A"] == pytest.approx(len("10") + 2, abs=1)  # "id" e 10: dois caracteres
    assert widths["B"] == pytest.approx(len("Bruno da Silva Sauro") + 2, abs=1)
    assert widths["C"] == pytest.approx(len("score") + 2, abs=1)


@pytest.fixture
def locked_folder(tmp_path: Path):
    """Pasta sem permissao de gravar: no Windows a escrita negada na ACL (como uma pasta protegida), no Linux modo 555."""
    folder = tmp_path / "locked"
    folder.mkdir()
    if sys.platform == "win32":
        user = os.environ["USERNAME"]
        subprocess.run(["icacls", str(folder), "/deny", f"{user}:(OI)(CI)(W)"], check=True, capture_output=True)
        yield folder
        subprocess.run(["icacls", str(folder), "/remove:d", user], check=True, capture_output=True)
    else:
        if os.geteuid() == 0:
            pytest.skip("root grava em qualquer pasta")
        folder.chmod(0o555)
        yield folder
        folder.chmod(0o755)


@pytest.mark.parametrize("suffix", [".csv", ".xlsx", ".sqlite", ".duckdb"])
def test_a_folder_without_permission_gives_the_catalog_sentence(manager: DBManager, locked_folder: Path, suffix: str) -> None:
    # decisao 8 (01/12, igual nas 4): pasta sem permissao (ou arquivo aberto em outro programa) da a frase do catalogo
    # na primeira linha, no idioma do app, em todos os formatos; o texto do sistema vem na linha de baixo (Log)
    out = locked_folder / f"people{suffix}"
    i18n.set_language("pt_BR")
    try:
        with pytest.raises(OSError) as failed:
            if suffix in (".csv", ".xlsx"):
                export_result(manager, "SELECT * FROM people", "people", out, _noop)
            else:
                export_database(manager, out, _noop)
    finally:
        i18n.set_language("en")
    first, _, system = str(failed.value).partition("\n")
    assert first == ("Não foi possível gravar o arquivo: ele está aberto em outro programa ou a pasta é somente"
                     " leitura")
    assert system.startswith("[Errno 13]") and "people." in system and not out.exists()


def test_cancel_removes_partial_file(manager: DBManager, tmp_path: Path) -> None:
    cancel = threading.Event()
    cancel.set()
    for out in (tmp_path / "c.duckdb", tmp_path / "c.xlsx"):
        with pytest.raises(Cancelled):
            export_database(manager, out, _noop, cancel)
        assert not out.exists()
    with pytest.raises(Cancelled):
        export_result(manager, "SELECT * FROM people", "people", tmp_path / "c.csv", _noop, cancel)
    assert not (tmp_path / "c.csv").exists()


OLD = b"previous export, must survive"


def _previous(path: Path) -> Path:
    path.write_bytes(OLD)
    return path


def test_failed_or_cancelled_export_keeps_previous_file(manager: DBManager, tmp_path: Path) -> None:
    # auditoria item 1: erro ou cancelamento nao pode apagar o arquivo que ja existia com esse nome
    cancel = threading.Event()
    cancel.set()
    for suffix in (".duckdb", ".sqlite", ".xlsx"):
        out = _previous(tmp_path / f"db{suffix}")
        with pytest.raises(Cancelled):
            export_database(manager, out, _noop, cancel)
        assert out.read_bytes() == OLD
    for suffix in (".csv", ".xlsx"):
        out = _previous(tmp_path / f"r{suffix}")
        with pytest.raises(Cancelled):
            export_result(manager, "SELECT * FROM people", "people", out, _noop, cancel)
        assert out.read_bytes() == OLD
        with pytest.raises(duckdb.Error):
            export_result(manager, "SELECT * FROM missing_table", "x", out, _noop)
        assert out.read_bytes() == OLD
    # nenhum temporario sobra; o sucesso troca o arquivo antigo pelo novo
    assert [p.name for p in tmp_path.iterdir() if "partial" in p.name or p.suffix == ".wal"] == []
    export_result(manager, "SELECT * FROM people", "people", tmp_path / "r.csv", _noop)
    assert (tmp_path / "r.csv").read_text(encoding="utf-8-sig").startswith("id,name,score")


@pytest.mark.parametrize("suffix", [".duckdb", ".csv"])
def test_cancel_stops_the_query_that_is_running(manager: DBManager, tmp_path: Path, suffix: str, monkeypatch) -> None:
    # uma consulta de minutos: antes o Cancelar so valia quando ela acabava
    cancel, stoppable, asked = threading.Event(), export._stoppable, []

    def watched(cursor, event):  # o Cancelar 0,3 s depois de a consulta ir para o motor
        asked.append(event)
        threading.Timer(0.3, cancel.set).start()
        return stoppable(cursor, event)

    monkeypatch.setattr(export, "_stoppable", watched)
    start = time.monotonic()
    with pytest.raises(Cancelled):
        export_result(manager, "SELECT sum(a.range * b.range) AS n FROM range(1000000) a, range(1000000) b", "n",
                      tmp_path / f"n{suffix}", _noop, cancel)
    assert asked == [cancel] and 0.3 <= time.monotonic() - start < 20 and not list(tmp_path.glob("n*"))
    assert manager.fetch_rows("SELECT 1 AS n") == [{"n": 1}]  # o banco continua aberto


@pytest.mark.parametrize("suffix", [".csv", ".duckdb"])
def test_the_table_goes_in_the_order_of_the_grid(manager: DBManager, tmp_path: Path, suffix: str) -> None:
    # dono 31/12: a coluna do titulo clicado, os NULL no fim e os empates na ordem da tabela
    with duckdb.connect(str(tmp_path / "o.duckdb")) as conn:
        conn.execute("CREATE TABLE t AS SELECT * FROM (VALUES (1, 'b'), (2, NULL), (3, 'c'), (4, 'b')) v(id, k)")
    with DBManager(str(tmp_path / "o.duckdb")) as ordered:
        out = tmp_path / f"t{suffix}"
        for sort, ids in ((("k", True), [3, 1, 4, 2]), (("k", False), [1, 4, 3, 2]), (None, [1, 2, 3, 4])):
            query, params = ordered.select_table("t", sort=sort)
            export_result(ordered, query, "t", out, _noop, params=params)
            if suffix == ".csv":
                lines = out.read_text(encoding="utf-8-sig").splitlines()
                assert lines[0] == "id,k" and [int(line.split(",")[0]) for line in lines[1:]] == ids
            else:
                with duckdb.connect(str(out), read_only=True) as conn:
                    assert [row[0] for row in conn.execute("SELECT id FROM t").fetchall()] == ids


def test_cancel_during_last_table_or_chunk_is_a_cancel(manager: DBManager, tmp_path: Path) -> None:
    # auditoria item 9: Cancelar durante a ultima tabela terminava como sucesso
    for suffix in (".duckdb", ".sqlite", ".xlsx"):
        cancel = threading.Event()
        out = _previous(tmp_path / f"last{suffix}")

        def on_last_table(_done, _total, table, cancel=cancel) -> None:
            if table == "people":  # ultima tabela (empty_table, people)
                cancel.set()

        with pytest.raises(Cancelled):
            export_database(manager, out, on_last_table, cancel)
        assert out.read_bytes() == OLD
    for suffix in (".csv", ".xlsx"):
        cancel = threading.Event()
        out = _previous(tmp_path / f"last_r{suffix}")
        with pytest.raises(Cancelled):  # cancelado depois do ultimo bloco de linhas
            export_result(manager, "SELECT * FROM people", "people", out, lambda *_a, c=cancel: c.set(), cancel)
        assert out.read_bytes() == OLD


def test_schema_exports_use_the_screen_titles(manager: DBManager, tmp_path: Path) -> None:
    # esquema da tabela (como a aba Esquema) e do banco inteiro, na ordem da lista de tabelas e das colunas
    out = tmp_path / "people_schema.csv"
    query, params = export.schema_export_query(manager, ["people"], by_table=False)
    export_result(manager, query, "people_schema", out, _noop, params=params)
    assert out.read_text(encoding="utf-8-sig").splitlines() == [
        "Column,Type,Nullable", "id,INTEGER,No", "name,VARCHAR,Yes", "score,DOUBLE,Yes"]
    query, params = export.schema_export_query(manager, manager.list_tables())
    assert [tuple(r.values()) for r in manager.fetch_rows(query, params)] == [
        ("empty_table", "code", "INTEGER", "Yes"), ("empty_table", "label", "VARCHAR", "Yes"),
        ("people", "id", "INTEGER", "No"), ("people", "name", "VARCHAR", "Yes"), ("people", "score", "DOUBLE", "Yes")]
    assert list(manager.fetch_rows(query, params)[0]) == ["Table", "Column", "Type", "Nullable"]


def test_export_refuses_to_overwrite_open_database(manager: DBManager) -> None:
    with pytest.raises(ValueError, match="is the open database"):
        export_database(manager, Path(manager.current_db), _noop)
    assert Path(manager.current_db).exists()


def test_sqlite_save_keeps_the_fraction_of_a_second() -> None:
    """Auditoria 1.5.1 (A3): Salvar como SQLite grava a fracao de segundo do TIMESTAMP, sem zeros no fim, como as
    outras 3 (antes cortava: 03:04:05.123456 virava 03:04:05)."""
    from datetime import datetime
    assert export._sqlite_value(datetime(2024, 1, 2, 3, 4, 5, 123456)) == "2024-01-02 03:04:05.123456"
    assert export._sqlite_value(datetime(2024, 1, 2, 3, 4, 5, 500000)) == "2024-01-02 03:04:05.5"
    assert export._sqlite_value(datetime(2024, 1, 2, 3, 4, 5)) == "2024-01-02 03:04:05"
