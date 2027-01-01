# Exportacao: banco inteiro ou uma lista de consultas para .duckdb, .sqlite ou .xlsx (uma tabela/aba por item) ou
# para uma pasta de .csv; tabela/consulta para .csv, .xlsx, .sqlite ou .duckdb
# !T: Runs in a worker thread; progress(done, total, text) reports, cancel (threading.Event) stops between chunks
# !T: and only the temporary file is deleted; the target is replaced only when the export finished

import csv
import errno
import os
import re
import shutil
import sqlite3
import tempfile
import threading
import uuid
from contextlib import contextmanager
from datetime import date, datetime, time, timedelta
from decimal import Decimal
from pathlib import Path
from typing import Any, Callable, Iterable, Iterator, Sequence

import duckdb
import xlsxwriter

from backend.access import quote
from backend.db_manager import INT64_MAX, INT64_MIN, DBManager, sql_string, unique_names
from shared.i18n import num, tr
from shared.tsv import bytes_text, value_text

Progress = Callable[[int, int, str], None]
Sheet = tuple[str, str, Sequence[Any]]  # (nome da aba, da tabela ou do arquivo; consulta; parametros)
MAX_SHEET_ROWS = 1_048_575  # linhas de dados por aba: 1.048.576 do Excel menos o cabecalho
MAX_SHEET_NAME = 31
MAX_CELL_TEXT = 32_767  # caracteres (UTF-16) que uma celula do Excel aceita
MAX_COLUMN_WIDTH = 80  # caracteres: um Memo longo nao vira uma coluna da largura da tela inteira
CHUNK = 5_000
_BAD_SHEET_CHARS = re.compile(r"[\[\]:*?/\\]")
_BAD_FILE_CHARS = re.compile(r'[<>:"/\\|?*\x00-\x1f]')
_RESERVED_FILE = re.compile(r"(?i)con|prn|aux|nul|com[1-9]|lpt[1-9]")  # nomes de dispositivo do Windows
_EXCEL_TYPES = (str, int, float, Decimal, bool, datetime, date, time, timedelta)
DATABASE_FORMATS = (".duckdb", ".sqlite", ".xlsx")
RESULT_FORMATS = (".csv", *DATABASE_FORMATS)


class Cancelled(Exception):
    pass


class Written(int):
    """Quantas linhas ou tabelas foram gravadas; cut: quantos textos o limite da celula do Excel cortou."""

    cut = 0

    def __new__(cls, count: int, cut: int = 0) -> "Written":
        written = super().__new__(cls, count)
        written.cut = cut
        return written


class WideIntegers(Exception):
    """Inteiros alem dos 64 bits do SQLite (dono 28/12); nada foi gravado."""

    # columns: (tabela, coluna, quantos, o mais longe do limite). A tela pergunta e grava de novo com wide="limit" (o maior
    # valor aceito) ou "text" (o texto exato)
    def __init__(self, columns: list[tuple[str, str, int, int]]) -> None:
        super().__init__(", ".join(f"{table}.{column}" for table, column, _count, _value in columns))
        self.columns = columns


def int64_limit(value: int) -> int:
    """O valor aceito pelo SQLite mais perto de value."""
    return min(max(value, INT64_MIN), INT64_MAX)


def _cut_utf16(text: str, limit: int) -> str:
    """Corta text em no maximo `limit` unidades UTF-16 sem partir code points (regra de nome de aba do Excel)."""
    units, out = 0, []
    for ch in text:
        step = 2 if ord(ch) > 0xFFFF else 1
        if units + step > limit:
            break
        out.append(ch)
        units += step
    return "".join(out)


def sheet_name(table: str, part: int, used: set[str]) -> str:
    """Nome de aba valido e unico (sem diferenciar maiusculas): ate 31 unidades UTF-16, part > 1 vira '<nome> (part)'."""
    base = _BAD_SHEET_CHARS.sub("_", table).strip("'") or "Sheet"
    suffix = f" ({part})" if part > 1 else ""
    tag, n = "", 1
    while True:
        stem = _cut_utf16(base, MAX_SHEET_NAME - len(suffix) - len(tag)).rstrip("'")
        name = stem + tag + suffix
        if name.lower() not in used:
            used.add(name.lower())
            return name
        n += 1
        tag = f"~{n}"


def _first_dir(*folders: Path | str | None) -> Path:
    """A primeira pasta que existe; nenhuma: a pasta do usuario (1.5.3: uma regra para salvar e abrir)."""
    return next((Path(folder) for folder in folders if folder and Path(folder).is_dir()), Path.home())


def default_save_dir(source: Path | None, last_dir: str | None) -> Path:
    """Pasta padrao do dialogo de salvar: a do arquivo aberto; sem ele, a ultima usada; senao a pasta do usuario."""
    return _first_dir(source.parent if source is not None else None, last_dir)


def default_open_dir(chosen: str | None, downloads: str) -> Path:
    """Pasta em que Arquivo > Abrir comeca (1.5.1): a das Preferencias; sem ela (ou sumida), Downloads; senao a do
    usuario. Nao e mais a ultima pasta usada: uma exportacao a mudava."""
    return _first_dir(chosen, downloads)


def _check(cancel: threading.Event | None) -> None:
    if cancel is not None and cancel.is_set():
        raise Cancelled()


@contextmanager
def _stoppable(cursor, cancel: threading.Event | None) -> Iterator[None]:
    """O Cancelar para tambem a consulta que esta rodando no cursor, e nao so entre um bloco de linhas e outro."""
    done = threading.Event()

    def watch() -> None:
        while cancel is not None and not done.wait(0.1):
            if cancel.is_set():
                cursor.interrupt()  # !T: Repeated: one that lands before the engine starts the query is lost

    watcher = threading.Thread(target=watch, daemon=True)
    watcher.start()
    try:
        yield
    except duckdb.InterruptException:
        _check(cancel)
        raise
    finally:
        done.set()
        watcher.join()


def _each_sheet(sheets: Sequence[Sheet], progress: Progress, cancel: threading.Event | None) -> Iterator[Sheet]:
    """Cada aba (nome, consulta, parametros) depois de conferir o cancelamento e avisar o progresso (1.5.3: um lugar
    para as 4 exportacoes de varias abas)."""
    for done, sheet in enumerate(sheets):
        _check(cancel)
        progress(done, len(sheets), sheet[0])
        yield sheet


def _remove(path: Path) -> None:
    for leftover in (path, path.with_name(path.name + ".wal")):
        leftover.unlink(missing_ok=True)


@contextmanager
def _cannot_write() -> Iterator[None]:
    """Pasta sem permissao ou destino aberto em outro programa (WinError 5 e 32 sao PermissionError): a frase do
    catalogo na primeira linha (a barra), o texto do sistema na de baixo (o Log), igual nas 4."""
    try:
        yield
    except OSError as exc:
        if isinstance(exc, PermissionError) or exc.errno == errno.EROFS:
            raise PermissionError(f"{tr('error.cannot_write')}\n{exc}") from exc
        raise


@contextmanager
def _staged(out: Path, cancel: threading.Event | None) -> Iterator[Path]:
    """Grava num arquivo temporario so desta exportacao e so no sucesso troca o destino.

    !T: Error or cancel removes only the temporary file: an existing file with the target name is kept. The
    !T: cancel check after the work makes a cancel during the last table/chunk count as a cancel
    """
    temp = out.with_name(f"{out.stem}.{uuid.uuid4().hex[:12]}.partial{out.suffix}")
    try:
        with _cannot_write():
            # !T: Probe: a folder without permission fails here with the OS error, the same for every format (SQLite
            # !T: and DuckDB would give their own engine text)
            temp.touch(exist_ok=False)
            temp.unlink()
            yield temp
            _check(cancel)
            os.replace(temp, out)
    finally:
        _remove(temp)


def _refuse_open(manager: DBManager, out: Path) -> None:
    # nunca por cima do arquivo aberto nem do SQLite temporario convertido do Access
    reading = [Path(path).resolve() for path in (manager.current_db, manager.converted) if path]
    if out.resolve() in reading:
        raise ValueError(tr("error.export_self"))


def export_database(manager: DBManager, out: Path, progress: Progress, cancel: threading.Event | None = None,
                    wide: str | None = None) -> int:
    """Grava todas as tabelas em out (.duckdb, .sqlite ou .xlsx) e devolve quantas sao. wide: ver WideIntegers."""
    tables = manager.list_tables()
    if out.suffix.lower() != ".sqlite" or manager.converted is None:
        return export_sheets(manager, [(t, f"SELECT * FROM {quote(t)}", ()) for t in tables], out, progress, cancel, wide)
    _refuse_open(manager, out)
    with _staged(out, cancel) as temp:
        shutil.copyfile(manager.converted, temp)  # Access: o SQLite ja convertido, com os tipos declarados
    progress(len(tables), len(tables), "")
    return len(tables)


def export_sheets(
    manager: DBManager, sheets: Sequence[Sheet], out: Path, progress: Progress, cancel: threading.Event | None = None,
    wide: str | None = None,
) -> Written:
    """Grava o resultado de cada (nome, consulta, parametros) em out: .xlsx (uma aba por item), .sqlite ou .duckdb
    (uma tabela por item); devolve o numero de itens."""
    suffix = out.suffix.lower()
    if suffix not in DATABASE_FORMATS:
        raise ValueError(tr("error.export_format", suffix=suffix))
    _refuse_open(manager, out)
    cut = 0
    with _staged(out, cancel) as temp:
        if suffix == ".xlsx":
            cut = _sheets_to_xlsx(manager, sheets, temp, progress, cancel)
        else:
            _sheets_to_db(manager, sheets, temp, progress, cancel, wide)
    progress(len(sheets), len(sheets), "")
    return Written(len(sheets), cut)


def unique_fold(names: Sequence[str]) -> list[str]:
    """Um nome ja usado, sem diferenciar maiusculas (como nomes de arquivo e de tabela), ganha " (2)", " (3)"..."""
    used: set[str] = set()
    out = []
    for base in names:
        name, n = base, 2
        while name.lower() in used:
            name, n = f"{base} ({n})", n + 1
        used.add(name.lower())
        out.append(name)
    return out


def csv_names(names: Sequence[str]) -> list[str]:
    """Nome do arquivo .csv de cada tabela ou aba (como o CSVNames do Go): caracteres que o Windows nao aceita viram _,
    vazio ou nome de dispositivo ganha _ na frente e um nome ja usado ganha " (2)", " (3)"..."""
    stems = [_BAD_FILE_CHARS.sub("_", name).rstrip(". ") for name in names]
    stems = [f"_{stem}" if not stem or _RESERVED_FILE.fullmatch(stem) else stem for stem in stems]
    return [f"{stem}.csv" for stem in unique_fold(stems)]



def export_csv_folder(
    manager: DBManager, sheets: Sequence[Sheet], folder: Path, progress: Progress,
    cancel: threading.Event | None = None,
) -> int:
    """Um <nome>.csv por item em folder; devolve o numero de itens. Ficam prontos numa pasta temporaria dentro de
    folder e so no fim vao para os seus nomes: cancelada ou com erro no meio, a exportacao nao deixa parte deles nem
    troca os que ja estavam la (como no Go; 1.5.1)."""
    files = csv_names([name for name, *_ in sheets])
    with _cannot_write():
        tmp = Path(tempfile.mkdtemp(prefix=".mdb2sql-export-", dir=folder))
    kept = False  # um passo do desfazer falhou: a pasta temporaria guarda os arquivos antigos e fica
    try:
        for (name, query, params), file in zip(_each_sheet(sheets, progress, cancel), files):
            export_result(manager, query, name, tmp / file, lambda *_args: None, cancel, params)
        backups, moved = [], []
        with _cannot_write():
            try:
                # copia dos que ja existem: um arquivo preso por outro programa falha aqui, antes de trocar qualquer um
                for file in files:
                    if (folder / file).is_file():
                        os.replace(folder / file, tmp / f"{file}.old")
                        backups.append(file)
                for file in files:
                    os.replace(tmp / file, folder / file)
                    moved.append(file)
            except OSError as error:
                # desfaz todos, sem parar no primeiro que falha
                for file in moved:
                    try:
                        (folder / file).unlink(missing_ok=True)
                    except OSError:
                        kept = True
                for file in backups:
                    try:
                        os.replace(tmp / f"{file}.old", folder / file)
                    except OSError:
                        kept = True
                if kept:  # a linha abaixo da de "nao foi possivel gravar" diz onde estao os antigos
                    # o erro novo perde o errno: EROFS vai como PermissionError (continua "nao foi possivel gravar")
                    kind = PermissionError if error.errno == errno.EROFS else type(error)
                    raise kind(f"{tr('error.old_files_kept', path=tmp)}\n{error}") from error
                raise
    finally:
        if not kept:
            shutil.rmtree(tmp, ignore_errors=True)
    progress(len(sheets), len(sheets), "")
    return len(sheets)


def schema_export_query(manager: DBManager, tables: Sequence[str], by_table: bool = True,
                        key: bool = False) -> tuple[str, list[Any]]:
    """Schema como na aba Schema: Coluna, Tipo, Aceita nulo (Sim/Nao no idioma da tela) e, com key, Chave primaria;
    by_table: com a Tabela antes."""
    source, params = manager.schema_query(tables)
    names = [quote(tr(key)) for key in ("tables.column_table", "schema.column", "schema.type", "schema.nullable")]
    first = f"table_name AS {names[0]}, " if by_table else ""
    last = f", nullif(pk, 0) AS {quote(tr('schema.key'))}" if key else ""
    query = (f"SELECT {first}column_name AS {names[1]}, data_type AS {names[2]}, CASE WHEN required THEN ? ELSE ? END"
             f" AS {names[3]}{last} FROM ({source})")
    return query, [tr("schema.no"), tr("schema.yes"), *params]


def _sheets_to_db(
    manager: DBManager, sheets: Sequence[Sheet], out: Path, progress: Progress, cancel: threading.Event | None,
    wide: str | None,
) -> int:
    """Uma tabela por item em out (.sqlite ou .duckdb); devolve quantas linhas gravou."""
    if out.suffix.lower() == ".sqlite":
        return _sheets_to_sqlite(manager, sheets, out, progress, cancel, wide)
    rows = 0
    with manager.cursor() as cursor:
        cursor.execute(f"ATTACH {sql_string(str(out))} AS export_db (READ_WRITE)")
        try:
            with _stoppable(cursor, cancel):
                for name, query, params in _each_sheet(sheets, progress, cancel):
                    table, source = f"export_db.{quote(name)}", _relation(cursor, query, params)
                    columns = ", ".join(quote(column) for column in unique_names(source.columns))
                    source.query("mdb2sql_q", f"CREATE TABLE {table} AS SELECT * FROM mdb2sql_q AS q({columns})")
                    rows += cursor.execute(f"SELECT count(*) FROM {table}").fetchall()[0][0]
        finally:
            # o ATTACH vale para todos os cursores do banco: soltar o arquivo mesmo em erro/cancelamento
            cursor.execute("DETACH export_db")
    return rows


def _relation(cursor, query: str, params: Sequence[Any]):
    """A consulta para ler dentro de outra, sem rodar: tambem um PRAGMA ou EXPLAIN da aba SQL, que nao cabem num FROM."""
    # !T: No duckdb type in the annotations: PyQt keeps them alive at exit and nanobind reports a leak
    # !T: DuckDB refuses the ; of the last command and a comment after it there; tokenize counts in bytes
    text = duckdb.extract_statements(query)[-1].query.encode()
    tokens = [start for start, kind in duckdb.tokenize(text.decode()) if kind != duckdb.token_type.comment]
    while text[tokens[-1]:].startswith(b";"):
        text = text[:tokens.pop()]
    return cursor.sql(text.decode(), params=list(params))


# numero quando todo valor cabe em 64 bits; senao a pessoa escolhe (_beyond_int64)
_WIDE_TYPES = ("HUGEINT", "UHUGEINT", "UBIGINT")
_SQLITE_KEPT = re.compile(r"(?:(?:U?(?:TINY|SMALL)|BIG)?INT(?:EGER)?|UINTEGER|DOUBLE|FLOAT|REAL|BOOLEAN|DATE|TIME|BLOB"
                          r"|DECIMAL\(\d+,\d+\))")


def _sqlite_type(kind: str) -> str:
    """Tipo declarado no SQLite para um tipo do DuckDB, como o Access convertido (BRIEF 19 c): o leitor do app (e
    outros programas) le de volta o mesmo tipo. O DuckDB gravaria DECIMAL e TIMESTAMP como texto e BOOLEAN como
    BIGINT."""
    kind = kind.upper()
    if _SQLITE_KEPT.fullmatch(kind):
        return kind
    return "DATETIME" if kind.startswith("TIMESTAMP") else "TEXT"


def _sqlite_value(value: object) -> object:
    # como a conversao do Access: o tipo declarado da coluna decide como o SQLite guarda (BRIEF 20), Decimal vai como
    # o texto exato; data e hora no formato do Access convertido; o que o SQLite nao guarda (lista, uuid...) como texto
    if isinstance(value, Decimal):
        return str(value)
    if isinstance(value, datetime):  # a fracao de segundo fica, sem zeros no fim (como as outras 3)
        text = value.strftime("%Y-%m-%d %H:%M:%S")
        return f"{text}.{value.microsecond:06d}".rstrip("0") if value.microsecond else text
    if isinstance(value, (date, time)):
        return value.isoformat()
    if isinstance(value, int) and not INT64_MIN <= value <= INT64_MAX:
        return str(value)  # HUGEINT alem do inteiro do SQLite: texto exato
    if value is None or isinstance(value, (str, int, float, bytes)):
        return value
    return str(value)


def _farthest(count: int, low: int, high: int) -> tuple[int, int] | None:
    if not count:
        return None
    return count, high if high > INT64_MAX else low


def _beyond_int64(cursor, query: str, params: Sequence[Any]) -> dict[int, tuple[str, int, int] | None]:
    """Cada coluna _WIDE_TYPES: None quando todo valor cabe em 64 bits; senao o nome dela, quantos nao cabem e o mais longe
    do limite."""
    source = _relation(cursor, query, params)
    wide = [i for i, kind in enumerate(source.types) if str(kind).upper() in _WIDE_TYPES]
    if not wide:
        return {}
    names = ", ".join(f"c{i}" for i in range(len(source.columns)))
    ranges = ", ".join(f"count(c{i}) FILTER (WHERE TRY_CAST(c{i} AS BIGINT) IS NULL), min(c{i}), max(c{i})" for i in wide)
    limits = source.query("mdb2sql_q", f"SELECT {ranges} FROM mdb2sql_q AS q({names})").fetchall()[0]
    farthest = [_farthest(*limits[3 * n:3 * n + 3]) for n in range(len(wide))]
    return {i: each and (source.columns[i], *each) for i, each in zip(wide, farthest)}


def _write_sqlite_table(
    lite: sqlite3.Connection, cursor, name: str, beyond: dict[int, tuple[str, int, int] | None], limit: bool,
    cancel: threading.Event | None,
) -> int:
    """Cria a tabela name com as linhas do cursor e devolve quantas sao; beyond: _beyond_int64; limit: o maior valor
    aceito, e nao o texto."""
    numbers = {i for i, each in beyond.items() if each is None or limit}
    limited = {i for i in numbers if beyond[i]}
    names = unique_names(c[0] for c in cursor.description)
    columns = ", ".join(f"{quote(names[i])} {'INTEGER' if i in numbers else _sqlite_type(str(c[1]))}"
                        for i, c in enumerate(cursor.description))
    lite.execute(f"CREATE TABLE {quote(name)} ({columns})")
    insert, written = f"INSERT INTO {quote(name)} VALUES ({', '.join('?' * len(names))})", 0
    for rows in _chunks(cursor):
        _check(cancel)
        if limited:
            rows = [[int64_limit(v) if i in limited and v is not None else v for i, v in enumerate(row)] for row in rows]
        lite.executemany(insert, [tuple(_sqlite_value(v) for v in row) for row in rows])
        written += len(rows)
    return written


def _sheets_to_sqlite(
    manager: DBManager, sheets: Sequence[Sheet], out: Path, progress: Progress, cancel: threading.Event | None,
    wide: str | None,
) -> int:
    # cada tabela com os tipos declarados da origem e os valores nas classes do SQLite (sqlite3 do Python, como a
    # conversao do Access)
    lite, found, written = sqlite3.connect(out), [], 0
    try:
        lite.execute("PRAGMA journal_mode = OFF")
        lite.execute("PRAGMA synchronous = OFF")
        with manager.cursor() as cursor, _stoppable(cursor, cancel):
            for name, query, params in _each_sheet(sheets, progress, cancel):
                beyond = _beyond_int64(cursor, query, params)
                if wide is None and (found or any(beyond.values())):  # so junta as colunas das outras, para uma pergunta so
                    found += [(name, *each) for each in beyond.values() if each]
                    continue
                cursor.execute(query, list(params))
                written += _write_sqlite_table(lite, cursor, name, beyond, wide == "limit", cancel)
        if found:
            _check(cancel)  # cancelado durante a contagem: cancela, sem perguntar
            raise WideIntegers(found)
        lite.commit()
        return written
    finally:
        lite.close()


def _excel_value(value: object) -> object:
    # binario: bytes_text; data antes de 1900 (o Excel nao representa) como texto ISO; resto que o Excel nao tem, texto
    if isinstance(value, (bytes, bytearray, memoryview)):
        return bytes_text(bytes(value))
    if isinstance(value, date) and value.year < 1900:
        return value.isoformat(sep=" ") if isinstance(value, datetime) else value.isoformat()
    return value if value is None or isinstance(value, _EXCEL_TYPES) else str(value)


def _workbook(out: Path) -> xlsxwriter.Workbook:
    # constant_memory: cada linha vai para o disco; texto nunca vira formula nem link
    return xlsxwriter.Workbook(
        str(out),
        {
            "constant_memory": True,
            "strings_to_formulas": False,
            "strings_to_urls": False,
            "strings_to_numbers": False,
            "nan_inf_to_errors": True,
            "remove_timezone": True,
            "default_date_format": "yyyy-mm-dd hh:mm:ss",
        },
    )


def _cell_width(value: object) -> int:
    """Largura do texto da celula em caracteres, como o Excel mostra (data e hora: 19; numero: os digitos)."""
    if isinstance(value, str):
        return len(value)
    if isinstance(value, datetime):
        return 19
    if isinstance(value, date):
        return 10
    if isinstance(value, float):
        return min(len(repr(value)), 12)  # o formato Geral mostra no maximo ~11 digitos
    return 0 if value is None else len(str(value))


def _write_sheets(
    book: xlsxwriter.Workbook,
    title: str,
    header: list[str],
    chunks: Iterable[list[tuple]],
    used: set[str],
    cancel: threading.Event | None,
) -> int:
    """As linhas de chunks na aba title; devolve quantos textos o limite da celula cortou."""
    # tabela maior que uma aba continua em '<nome> (2)', '<nome> (3)', ...
    part, row, cut = 1, 0, 0
    sheet = book.add_worksheet(sheet_name(title, part, used))
    sheets = [sheet]
    sheet.write_row(0, 0, header)
    # largura de cada coluna pelo conteudo (best fit, BRIEF 19 g); o autofit do xlsxwriter nao funciona com
    # constant_memory, entao a largura e medida enquanto as linhas passam
    widths = [len(str(name)) for name in header]
    for chunk in chunks:
        _check(cancel)
        for values in chunk:
            if row == MAX_SHEET_ROWS:
                part, row = part + 1, 0
                sheet = book.add_worksheet(sheet_name(title, part, used))
                sheets.append(sheet)
                sheet.write_row(0, 0, header)
            row += 1
            cells = [_excel_value(v) for v in values]
            for index, value in enumerate(cells):
                width = _cell_width(value)
                if width > widths[index]:
                    widths[index] = width
                if isinstance(value, str) and 2 * width > MAX_CELL_TEXT:  # pode passar do limite: conta em UTF-16
                    cells[index] = _cut_utf16(value, MAX_CELL_TEXT)
                    cut += len(cells[index]) < len(value)
            sheet.write_row(row, 0, cells)
    for each in sheets:
        for index, width in enumerate(widths):
            each.set_column(index, index, min(width, MAX_COLUMN_WIDTH) + 2)  # + margem: o texto nunca encosta
    return cut


def _chunks(cursor) -> Iterable[list[tuple]]:
    while rows := cursor.fetchmany(CHUNK):
        yield rows


def _sheets_to_xlsx(
    manager: DBManager, sheets: Sequence[Sheet], out: Path, progress: Progress, cancel: threading.Event | None
) -> int:
    book = _workbook(out)
    used: set[str] = {"history"}  # nome reservado pelo Excel
    cut = 0
    try:
        with manager.cursor() as cursor, _stoppable(cursor, cancel):
            for name, query, params in _each_sheet(sheets, progress, cancel):
                cursor.execute(query, list(params))
                cut += _write_sheets(book, name, [c[0] for c in cursor.description], _chunks(cursor), used, cancel)
        return cut
    finally:
        book.close()


def export_result(
    manager: DBManager,
    query: str,
    title: str,
    out: Path,
    progress: Progress,
    cancel: threading.Event | None = None,
    params: Sequence[Any] = (),
    wide: str | None = None,
) -> Written:
    """Grava o resultado de query (tabela atual, marcadas, schema ou SQL) em out (.csv UTF-8 com BOM, .xlsx, .sqlite ou
    .duckdb, a tabela com o nome title); devolve as linhas.

    params: valores dos ? de query (tabela com a pesquisa e os filtros: so as linhas encontradas); wide: ver WideIntegers
    """
    suffix = out.suffix.lower()
    if suffix not in RESULT_FORMATS:
        raise ValueError(tr("error.export_format", suffix=suffix))
    if suffix in (".sqlite", ".duckdb"):
        _refuse_open(manager, out)
        with _staged(out, cancel) as temp:
            return Written(_sheets_to_db(manager, [(title, query, params)], temp, progress, cancel, wide))
    written = cut = 0
    with _staged(out, cancel) as temp, manager.cursor() as cursor, _stoppable(cursor, cancel):
        cursor.execute(query, list(params))
        if cursor.description is None:
            raise ValueError(tr("error.no_rows"))
        header = [c[0] for c in cursor.description]

        def counted() -> Iterable[list[tuple]]:
            nonlocal written
            for rows in _chunks(cursor):
                yield rows
                written += len(rows)
                progress(written, 0, tr("export.rows_one" if written == 1 else "export.rows", count=num(written)))

        if suffix == ".csv":
            # utf-8-sig: BOM para o Excel reconhecer UTF-8
            with open(temp, "w", encoding="utf-8-sig", newline="") as handle:
                writer = csv.writer(handle)
                writer.writerow(header)
                for rows in counted():
                    _check(cancel)
                    writer.writerows([[value_text(v) if isinstance(v, (bytes, bool)) else v for v in r] for r in rows])
        else:
            book = _workbook(temp)
            try:
                cut = _write_sheets(book, title, header, counted(), {"history"}, cancel)
            finally:
                book.close()
    return Written(written, cut)
