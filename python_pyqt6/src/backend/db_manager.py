# Gerenciador de conexoes - abre .accdb/.mdb, .sqlite/.sqlite3/.db e .duckdb, lista tabelas, executa queries
# !T: Every format ends up in one DuckDB connection: Access converted once into a SQLite file, SQLite attached
# !T: read-only through the bundled sqlite extension (read directly, or through typed views when a column needs a
# !T: cast), DuckDB file read-only. Each call uses its own cursor (threads); close() waits for the cursors still in use

# anotacoes como texto: o PyQt segura a janela ate o fim do processo, e por ela as funcoes daqui; com o tipo
# DuckDBPyConnection nas anotacoes o nanobind avisava "leaked 27 instances" ao sair
from __future__ import annotations

import json
import re
import shutil
import sqlite3
import tempfile
import threading
import unicodedata
from contextlib import contextmanager
from pathlib import Path
from typing import Any, Callable, Dict, Iterable, Iterator, List, Optional, Sequence

import duckdb

from backend.access import Progress, convert_access, quote
from shared.bundle import bundled
from shared.i18n import tr

ACCESS_EXT = {".accdb", ".mdb"}
SQLITE_EXT = {".sqlite", ".sqlite3", ".db"}
DUCKDB_EXT = {".duckdb"}
SUPPORTED_EXT = ACCESS_EXT | SQLITE_EXT | DUCKDB_EXT
SQLITE_EXTENSION = "duckdb_ext/sqlite_scanner.duckdb_extension"
INT64_MIN, INT64_MAX = -(2**63), 2**63 - 1  # o inteiro que o SQLite guarda e a grade mostra como numero (1.5.3: um lugar)
# tipo declarado no SQLite que o DuckDB le como DOUBLE/BIGINT e volta ao tipo certo pela view
_DECIMAL = re.compile(r"\s*(?:DECIMAL|NUMERIC)\s*\(\s*(\d+)\s*(?:,\s*(\d+)\s*)?\)\s*", re.IGNORECASE)
_BOOLEAN = re.compile(r"\s*BOOL(?:EAN)?\s*", re.IGNORECASE)


def sql_string(text: str) -> str:
    return "'" + text.replace("'", "''") + "'"


# tipos de comando do DuckDB que so leem: SELECT (tambem WITH, VALUES, FROM, TABLE, SHOW, DESCRIBE, SUMMARIZE),
# EXPLAIN, PRAGMA e MULTI (o PIVOT sem lista de valores)
READ_STATEMENTS = {"SELECT", "EXPLAIN", "PRAGMA", "MULTI"}
# coluna com a identidade da linha (linhas marcadas da aba Dados); vem nas linhas da grade, nunca na tela
MARK_KEY = "mdb2sql_mark"


# funcoes que um SELECT pode chamar e que anexam, gravam, rodam outro SQL ou mudam o estado do motor: sqlite_attach
# (e qualquer *_attach) troca ou cria as views da memoria; sqlite_query/*_query/*_execute e query() rodam um SQL que a
# checagem nao ve; checkpoint, logs, perfil e recursos externos mexem no arquivo ou no motor
_WRITING_FUNCTIONS = re.compile(
    r"\w+_(?:attach|query|execute)|query|checkpoint|force_checkpoint|\w*external_resource\w*"
    r"|(?:enable|disable)_(?:logging|profiling)|truncate_duckdb_logs",
    re.IGNORECASE,
)


def _function_names(node: Any) -> Iterator[str]:
    """Nomes das funcoes (de tabela e escalares) na arvore do comando, inclusive em subconsultas e CTEs."""
    if isinstance(node, dict):
        if isinstance(node.get("function_name"), str):
            yield node["function_name"]
        for value in node.values():
            yield from _function_names(value)
    elif isinstance(node, list):
        for value in node:
            yield from _function_names(value)


def _calls_writer(conn: duckdb.DuckDBPyConnection, statement: str) -> bool:
    tree = json.loads(conn.execute("SELECT json_serialize_sql(?)", [statement]).fetchone()[0])
    if tree.get("error"):
        # !T: json_serialize_sql only takes a plain SELECT; for EXPLAIN ANALYZE, PRAGMA and MULTI the call is looked
        # !T: for in the text (a name in a string or a comment also counts: refused, never run)
        return re.search(rf"\b(?:{_WRITING_FUNCTIONS.pattern})\s*\(", statement, re.IGNORECASE) is not None
    return any(_WRITING_FUNCTIONS.fullmatch(name) for name in _function_names(tree))


def _explained(text: str) -> str | None:
    """O comando que um EXPLAIN explica: o texto depois de EXPLAIN [ANALYZE | ANALYSE | (opcoes)]; None se o texto nao
    comeca assim ou se as opcoes tem algo alem de palavras e virgulas (a aba SQL recusa), como no Tauri."""
    match = re.match(r"\s*EXPLAIN\b\s*(?:(ANALYZE|ANALYSE)\b|(\()[\w\s,]*\))?", text, re.IGNORECASE)
    if match is None:
        return None
    rest = text[match.end():].lstrip()
    return None if rest.startswith("(") and match.group(1) is None and match.group(2) is None else rest


def reads_only(query: str) -> bool:
    """A aba SQL so le: todo comando de query e de leitura, pelo tipo que o DuckDB da a ele (nao pelo texto), e
    nenhum chama uma funcao que anexa, grava ou roda outro SQL (_WRITING_FUNCTIONS).

    !T: The engine also runs the query in a read-only transaction (execute_query), which refuses what these types can
    !T: still write: EXPLAIN ANALYZE of a write, IMPORT DATABASE (a PRAGMA)
    """
    try:
        statements = duckdb.extract_statements(query)
        with duckdb.connect() as conn:  # uma conexao em memoria para todos os comandos (antes uma por comando)
            if not all(statement.type.name in READ_STATEMENTS and not _calls_writer(conn, statement.query)
                       for statement in statements):
                return False
        if all(statement.type.name != "EXPLAIN" for statement in statements):
            return True
        # EXPLAIN so de uma consulta, sozinho e sem comentario, como no Tauri: EXPLAIN ANALYZE roda o comando que explica,
        # e um COPY ... TO gravava um arquivo (auditoria 1.5.1: a transacao so de leitura nao impede)
        inner = _explained(query)
        if len(statements) != 1 or "--" in query or "/*" in query or inner is None:
            return False
        try:
            explained = duckdb.extract_statements(inner)
        except duckdb.Error:
            return False  # o de dentro nao e comando: EXPLAIN ANALYZE (FORMAT JSON) COPY ... TO roda (1.5.1)
        return len(explained) == 1 and reads_only(inner)
    except duckdb.ParserException:
        return True  # erro de sintaxe: a consulta roda e mostra o erro do motor
    except ValueError:
        return False  # tipo de comando que esta versao do duckdb nao sabe nomear (UPDATE EXTENSIONS)


def unique_names(names: Iterable[str]) -> list[str]:
    """Nomes de coluna sem repeticao (SELECT a, a, A: a, a_2, A_3), na tela e nos arquivos: as linhas sao dicts por nome,
    e o SQLite e o DuckDB nao diferenciam maiusculas."""
    columns: list[str] = []
    seen: set[str] = set()  # a busca no conjunto, nao na lista (muitas colunas: O(n), nao O(n^2))
    for name in names:
        unique, n = name, 2
        while unique.lower() in seen:
            unique, n = f"{name}_{n}", n + 1
        columns.append(unique)
        seen.add(unique.lower())
    return columns


Filters = Sequence[tuple[str, Any]]  # (coluna, valor) do clique direito "Filtrar por este valor"


def filter_where(filters: Filters) -> tuple[str, list[Any]]:
    """' WHERE "a" = ? AND "b" IS NULL' e os parametros; sem filtros, ('', []).

    !T: The column name is always quoted (double quotes doubled) and the value is always a bound parameter,
    !T: never text inside the SQL. The value is the Python value read from that column, so DuckDB compares it
    !T: in the column type (number, text, date) for DuckDB, SQLite and Access files alike
    """
    if not filters:
        return "", []
    parts = [f"{quote(column)} IS NULL" if value is None else f"{quote(column)} = ?" for column, value in filters]
    return " WHERE " + " AND ".join(parts), [value for _, value in filters if value is not None]


def fold(text: str) -> str:
    """Minusculas e sem acentos: 'TENSÃO' -> 'tensao', 'ç' -> 'c', 'ñ' -> 'n' (o lower(strip_accents()) do motor)."""
    text = text.lower()
    if text.isascii():
        return text  # caminho rapido: a maioria das celulas
    return "".join(c for c in unicodedata.normalize("NFD", text) if not unicodedata.combining(c))


def search_where(columns: Sequence[str], query: str) -> tuple[str, list[Any]]:
    """Condicao da pesquisa na tabela inteira: uma celula tem todas as palavras, qualquer ordem, sem caixa/acento.

    !T: Runs in the database before LIMIT, so rows beyond the loaded ones are found. Each word is a bound
    !T: parameter folded by the same lower(strip_accents()) as the cell; contains() has no LIKE wildcards
    """
    words = query.split()
    if not words or not columns:
        return "", []
    word = "contains(lower(strip_accents(CAST({} AS VARCHAR))), lower(strip_accents(?)))"
    cells = ["(" + " AND ".join(word.format(quote(column)) for _ in words) + ")" for column in columns]
    return "(" + " OR ".join(cells) + ")", words * len(columns)


def where_clause(filters: Filters, columns: Sequence[str], query: str) -> tuple[str, list[Any]]:
    """Filtros coluna = valor (AND) e a pesquisa de palavras juntos num WHERE so."""
    where, params = filter_where(filters)
    search, words = search_where(columns, query)
    if not search:
        return where, params
    return (f"{where} AND {search}" if where else f" WHERE {search}"), params + words


def load_sqlite_extension(conn: duckdb.DuckDBPyConnection) -> None:
    # extensao embutida no exe (offline); fora dele, a de .tools\ ou a instalada no DuckDB do usuario
    path = bundled(SQLITE_EXTENSION)
    conn.execute(f"LOAD {sql_string(path.as_posix()) if path.is_file() else 'sqlite'}")


def declared_type(name: str, declared: str) -> tuple[str, str] | None:
    """(tipo, flag) de uma coluna DECIMAL(p,s) ou BOOLEAN declarada no SQLite; None nas outras. O flag (SQL do SQLite)
    da 1 quando um valor guardado nao cabe no tipo: o SQLite nao impoe o tipo declarado e o CAST mudaria o valor."""
    column = quote(name)
    decimal = _DECIMAL.fullmatch(declared or "")
    if decimal and int(decimal[1]):  # DECIMAL(0,0) daria um tipo que o DuckDB recusa: fica sem o tipo declarado
        p, s = min(int(decimal[1]), 38), min(int(decimal[2] or 0), int(decimal[1]), 38)  # DECIMAL(p): s = 0
        limit = 10 ** (p - s) if p - s <= 18 else f"1e{p - s}"
        exact = f"1125899906842624e-{s}" if s else "1125899906842624"  # 2^50 / 10^s: acima, o CAST (em double) erra
        whole = (2**53 - 1) // 5**s  # inteiro com |c| * 5^s < 2^53: o CAST e exato (s > 22 da 0)
        return f"DECIMAL({p},{s})", (
            f"max(CASE WHEN {column} IS NULL THEN 0 WHEN typeof({column}) NOT IN ('integer', 'real') THEN 1"
            f" WHEN ({column} >= {limit} OR {column} <= -{limit}) THEN 1"
            f" WHEN typeof({column}) = 'integer' AND {column} <= {whole} AND {column} >= -{whole} THEN 0"
            f" WHEN ({column} >= {exact} OR {column} <= -{exact}) THEN 1"
            f" WHEN round({column}, {s}) <> {column} THEN 1 ELSE 0 END)")
    if _BOOLEAN.fullmatch(declared or ""):
        return "BOOLEAN", f"max(CASE WHEN {column} IS NULL OR {column} IN (0, 1) THEN 0 ELSE 1 END)"
    return None


def column_expr(name: str, declared: str) -> str:
    """Coluna da view sobre o SQLite: DECIMAL(p,s) e BOOLEAN declarados voltam ao tipo (o DuckDB le DOUBLE/BIGINT)."""
    typed = declared_type(name, declared)
    return f"CAST({quote(name)} AS {typed[0]}) AS {quote(name)}" if typed else quote(name)


def sqlite_views(path: str) -> tuple[list[tuple[str, str, str | None, bool]], dict[str, str]]:
    """(nome, SELECT ..., SELECT com o rowid na coluna MARK_KEY ou None, precisa de view) de cada tabela e view do
    SQLite, lidas por source_db, com os tipos declarados. Sem rowid: view e tabela WITHOUT ROWID. Precisa de view: uma
    coluna DECIMAL/BOOLEAN (o cast), uma view do SQLite (o DuckDB nao da as colunas dela no information_schema) ou uma
    tabela WITHOUT ROWID (todo indice FTS5 tem duas: o DuckDB pede o rowid dela para contar as linhas, e falha).
    Uma coluna DECIMAL/BOOLEAN so ganha o tipo quando todo valor guardado cabe nele (uma consulta por tabela).
    Devolve tambem as views que nao se leem (a tabela delas foi apagada) com o erro de cada uma (pendencia 412)."""
    lite = sqlite3.connect(Path(path).as_uri() + "?mode=ro", uri=True)
    broken: dict[str, str] = {}
    try:
        found = lite.execute(
            "SELECT name, type = 'table' AND upper(sql) NOT LIKE '%WITHOUT ROWID%', type = 'view' FROM sqlite_master"
            " WHERE type IN ('table', 'view') AND name NOT LIKE 'sqlite~_%' ESCAPE '~'"
        ).fetchall()
        views = []
        for name, rowid, is_view in found:
            try:
                columns = lite.execute(f"PRAGMA table_info({quote(name)})").fetchall()
            except sqlite3.Error as error:  # view sobre uma tabela apagada: so ela falha, o arquivo abre (como o Rust)
                broken[name] = str(error)
                continue
            typed = [declared_type(column[1], column[2]) for column in columns]
            flags = [kind[1] for kind in typed if kind]
            # 1 = um valor nao cabe: a coluna fica sem o CAST, como sem o tipo (tabela vazia da NULL: cabe)
            try:
                misfit = iter(lite.execute(f"SELECT {', '.join(flags)} FROM {quote(name)}").fetchone() if flags else ())
            except sqlite3.Error:  # a consulta falhou (view com erro nos dados): todas sem o CAST, e a abertura segue
                misfit = iter([1] * len(flags))
            exprs = [column_expr(column[1], column[2]) if kind and next(misfit) != 1 else quote(column[1])
                     for column, kind in zip(columns, typed)]
            select = ", ".join(exprs) or "*"
            keyed = f"SELECT rowid AS {MARK_KEY}, {select} FROM source_db.{quote(name)}" if rowid else None
            cast = exprs != [quote(column[1]) for column in columns]
            # !T: Always true, but it makes the engine read a column, not the rowid (a plain "true" is dropped)
            count = "" if rowid or is_view else f" WHERE ({quote(columns[0][1])} IS NULL) IS NOT NULL"
            views.append((name, f"SELECT {select} FROM source_db.{quote(name)}{count}", keyed, not rowid or cast))
        return views, broken
    finally:
        lite.close()


class DBManager:
    """
    Classe que gerencia acesso aos bancos (todos lidos por uma conexao DuckDB).

    Funcionalidades:
    - Conectar ao banco (DuckDB, SQLite ou Access)
    - Listar tabelas disponiveis
    - Executar queries e retornar resultados como lista de dicts
    - Fechar conexao de forma segura
    """

    def __init__(self, db_path: Optional[str] = None):
        # Inicializa manager sem conectar - db_path pode ser None
        self.conn: Optional[duckdb.DuckDBPyConnection] = None
        self.current_db: Optional[str] = None
        self.reader = ""  # caminho usado para abrir: Access ODBC, mdbtools, SQLite ou DuckDB
        self.converted: Optional[Path] = None  # SQLite convertido do Access (pasta propria, apagada em release())
        self.sqlite_file: Optional[str] = None  # o arquivo SQLite lido (o proprio .sqlite ou o convertido do Access)
        self._tables: Optional[List[str]] = None
        self._keyed: Dict[str, str] = {}  # tabela com rowid -> SELECT com ele na coluna MARK_KEY
        self._broken: Dict[str, str] = {}  # view do SQLite que nao se le (a tabela dela foi apagada) -> o erro dela
        self._direct = False  # SQLite sem views: cada cursor le as tabelas do anexo (USE source_db)
        # em uso (outras threads): os cursores e a conexao sqlite3 da contagem; close() interrompe e espera
        self._cursors: set[duckdb.DuckDBPyConnection | sqlite3.Connection] = set()
        self._idle = threading.Condition()

        if db_path:
            self.connect(db_path)

    def connect(self, db_path: str, progress: Optional[Progress] = None, work_dir: Optional[Path] = None) -> None:
        """
        Abre o banco especificado - fecha conexao anterior se existir.

        Args:
            db_path: Caminho para .accdb/.mdb, .sqlite/.sqlite3/.db ou .duckdb
            progress: chamado (feitas, total, tabela) durante a conversao do Access
            work_dir: onde criar a pasta do SQLite convertido do Access (padrao: pasta temporaria do sistema)
        """
        # !T: Close existing connection to avoid resource leak
        self.release()

        # Valida caminho do banco
        # !T: Prevent path traversal and validate file extension
        validated_path = self._validate_database_path(db_path)
        suffix = Path(validated_path).suffix.lower()
        if suffix == ".db":
            # .db e usado pelos dois formatos: decide pelo cabecalho do arquivo
            with open(validated_path, "rb") as handle:
                suffix = ".sqlite" if handle.read(16) == b"SQLite format 3\x00" else ".duckdb"

        # read_only / READ_ONLY: o arquivo de origem nunca e modificado
        if suffix in DUCKDB_EXT:
            self.conn = duckdb.connect(validated_path, read_only=True)
            self.reader = "DuckDB"
            tables = self.conn.execute(
                "SELECT table_name FROM information_schema.tables WHERE table_type = 'BASE TABLE'"
                " AND table_catalog = current_database() AND table_schema = current_schema()"
            ).fetchall()
            self._keyed = {name: f"SELECT rowid AS {MARK_KEY}, * FROM {quote(name)}" for (name,) in tables}
        else:
            sqlite_path = validated_path
            if suffix in ACCESS_EXT:
                # uma conversao so, para um arquivo SQLite numa pasta propria (o nome e o do Access)
                folder = Path(tempfile.mkdtemp(prefix="conv-", dir=work_dir))
                self.converted = folder / f"{Path(validated_path).stem}.sqlite"
                try:
                    self.reader = convert_access(Path(validated_path), self.converted, progress)
                except BaseException:
                    self.release()
                    raise
                sqlite_path = str(self.converted)
            else:
                self.reader = "SQLite"
            try:
                self.conn = self._open_sqlite(sqlite_path)
            except BaseException:
                self.release()
                raise
            self.sqlite_file = sqlite_path
        self.current_db = validated_path

    def _open_sqlite(self, path: str) -> duckdb.DuckDBPyConnection:
        conn = duckdb.connect(":memory:")
        try:
            load_sqlite_extension(conn)
            conn.execute(f"ATTACH {sql_string(path)} AS source_db (TYPE sqlite, READ_ONLY)")
            views, self._broken = sqlite_views(path)
            self._keyed = {name: keyed for name, _select, keyed, _needed in views if keyed}
            # uma view que nao se le derrubava o SHOW TABLES do anexo: as outras ganham uma view cada, ela fica so na lista
            if self._broken or any(needed for *_, needed in views):
                # !T: A view only for the tables that need one would leave the same name in two catalogs (SHOW TABLES
                # !T: and information_schema list it twice): every name gets one. One transaction: 287 single
                # !T: CREATE VIEW took 1.5 s on a 287-table file, one transaction 0.3 s
                conn.execute("BEGIN")
                for name, select, _keyed, _needed in views:
                    conn.execute(f"CREATE VIEW {quote(name)} AS {select}")
                conn.execute("COMMIT")
                if self._broken:  # o SHOW TABLES tambem le o anexo e cai na view quebrada: a lista vem dos nomes lidos,
                    # com ela (sem contagem e com o erro ao abrir, como no Rust)
                    self._tables = sorted([name for name, *_ in views] + list(self._broken))
            else:
                # o caso comum (SQLite/Access convertido: nenhum DECIMAL/BOOLEAN): as tabelas do anexo direto,
                # como Go e Zig (USE src), sem uma view por tabela
                conn.execute("USE source_db")
                self._direct = True
        except BaseException:
            conn.close()
            raise
        return conn

    def _validate_database_path(self, db_path: str) -> str:
        """
        Valida caminho do banco de dados contra path traversal.
        !T: Prevents path traversal and validates file extension.

        Raises:
            ValueError: Se extensao nao suportada
            FileNotFoundError: Se arquivo nao existe
        """
        # Converte para caminho absoluto
        abs_path = Path(db_path).resolve()

        # Valida extensao do arquivo
        if abs_path.suffix.lower() not in SUPPORTED_EXT:
            raise ValueError(tr("error.extension", suffix=abs_path.suffix or "-"))

        # Verifica se arquivo existe
        if not abs_path.exists():
            raise FileNotFoundError(tr("error.not_found", name=abs_path.name))

        return str(abs_path)

    @contextmanager
    def _tracked(self, open_handle: Callable[[duckdb.DuckDBPyConnection], Any]) -> Iterator[Any]:
        # !T: Tracked so close() interrupts it and waits: never pulls the connection (or the converted SQLite file)
        # !T: from under a query in another thread
        with self._idle:
            if not self.conn:
                raise RuntimeError(tr("error.no_database"))
            handle = open_handle(self.conn)
            self._cursors.add(handle)
        try:
            yield handle
        finally:
            with self._idle:
                handle.close()
                self._cursors.discard(handle)
                self._idle.notify_all()

    @contextmanager
    def cursor(self) -> Iterator[duckdb.DuckDBPyConnection]:
        # !T: A DuckDB connection must not be shared between threads; a cursor is a new connection to the same db
        with self._tracked(lambda conn: conn.cursor()) as cursor:
            if self._direct:  # close() so limpa _direct depois que este cursor sair
                cursor.execute("USE source_db")  # o USE vale por conexao, e o cursor e uma conexao nova
            yield cursor

    def list_tables(self) -> List[str]:
        """
        Retorna lista de nomes de tabelas no banco atual.
        """
        if not self.conn:
            return []

        # lida uma vez por conexao: no SQLite anexado cada SHOW TABLES custa dezenas de ms
        if self._tables is None:
            with self.cursor() as cursor:
                names = [row[0] for row in cursor.execute("SHOW TABLES").fetchall()]
            # SQLite lido direto: sem as tabelas internas dele (sqlite_sequence, sqlite_stat1), como pelas views
            self._tables = [name for name in names if not (self._direct and name.lower().startswith("sqlite_"))]
        return list(self._tables)

    def _validate_table_name(self, table_name: str) -> None:
        """
        Valida se tableName existe no banco.
        !T: Prevents SQL injection by checking against known tables.
        """
        tables = self.list_tables()
        if table_name not in tables:
            raise ValueError(tr("error.table_not_found", name=table_name))
        if table_name in self._broken:  # a view que nao se le: o erro do SQLite ao abrir (a tabela dela foi apagada)
            raise ValueError(self._broken[table_name])

    def get_table_schema(self, table_name: str) -> List[Dict[str, Any]]:
        """
        Retorna schema de uma tabela (colunas, tipos, nullable).
        """
        if not self.conn:
            return []

        # Valida tableName contra lista de tabelas
        # !T: Prevent SQL injection by validating input
        self._validate_table_name(table_name)
        with self.cursor() as cursor:
            result = cursor.execute(*self.schema_query([table_name])).fetchall()
        has_key = any(row[4] for row in result)  # "key", so com chave primaria: a posicao da coluna nela; None nas outras
        return [{"column_name": name, "column_type": kind, "null": "NO" if required else "YES",
                 **({"key": key or None} if has_key else {})}
                for _table, name, kind, required, key in result]

    def schema_query(self, tables: Sequence[str]) -> tuple[str, list[Any]]:
        """Tabela, coluna, tipo, NOT NULL e chave primaria (a posicao nela; 0 fora) das colunas de tables, na ordem delas."""
        # SQLite (e o Access convertido): o tipo e o NOT NULL que estao no arquivo (DECIMAL(19,4), DATETIME), como o C++
        names = ", ".join(sql_string(table) for table in tables if table not in self._broken)
        keys = ("(SELECT table_name, unnest(constraint_column_names) AS column_name, 1 AS pk FROM duckdb_constraints() WHERE"
                " constraint_type = 'PRIMARY KEY' AND database_name = current_database() AND schema_name = current_schema())")
        source = ("(SELECT c.table_name, c.column_name, data_type, is_nullable = 'NO' AS required, ordinal_position AS position,"
                  f" coalesce(k.pk, 0) AS pk FROM information_schema.columns c LEFT JOIN {keys} k"
                  " ON k.table_name = c.table_name AND k.column_name = c.column_name WHERE table_catalog = current_database()"
                  f" AND table_schema = current_schema() AND c.table_name IN ({names}))")
        params: list[Any] = [list(tables)]
        if self.sqlite_file:
            inner = (
                "SELECT m.name AS table_name, p.name AS column_name, p.type AS data_type, p.\"notnull\" AS required, p.cid AS"
                " position, p.pk FROM sqlite_master m, pragma_table_info(m.name) p WHERE m.type IN ('table', 'view')"
                f" AND m.name IN ({names})")
            source, params = "sqlite_query('source_db', ?)", [inner, *params]
        # CAST: o sqlite_query devolve como texto ("0", "10") o que o PRAGMA da sem tipo
        query = ("SELECT table_name, column_name, data_type, CAST(required AS BOOLEAN) AS required, CAST(pk AS INTEGER) AS pk"
                 f" FROM {source}"
                 " ORDER BY list_position(?, table_name), CAST(position AS INTEGER)")
        return query, params

    def _where(self, table_name: str, filters: Filters, search: str) -> tuple[str, list[Any]]:
        columns = [column["column_name"] for column in self.get_table_schema(table_name)] if search.split() else []
        return where_clause(filters, columns, search)

    def keyed_table(self, table_name: str) -> str:
        """SELECT da tabela com a identidade de cada linha na coluna MARK_KEY (linhas marcadas): o rowid do motor
        quando a tabela tem um (tabela DuckDB; tabela SQLite, tambem a do Access convertido); numa view ou tabela
        SQLite WITHOUT ROWID, o texto da linha inteira (linhas iguais tem a mesma identidade e marcam juntas)."""
        self._validate_table_name(table_name)
        # !T: The alias is the row itself (a struct); a prefixed name so a column called q is not taken for it
        return (self._keyed.get(table_name)
                or f"SELECT CAST(mdb2sql_q AS VARCHAR) AS {MARK_KEY}, mdb2sql_q.* FROM {quote(table_name)} mdb2sql_q")

    def select_table(
        self, table_name: str, filters: Filters = (), search: str = "", keyed: bool = False,
        sort: tuple[str, bool] | None = None,
    ) -> tuple[str, list[Any]]:
        """SELECT da tabela inteira com os filtros e a pesquisa (o que a grade mostra) e os parametros; keyed: com a
        identidade da linha na coluna MARK_KEY; sort: (coluna, decrescente), os NULL no fim e os empates na ordem da
        tabela."""
        self._validate_table_name(table_name)
        where, params = self._where(table_name, filters, search)
        if sort is None:
            return f"SELECT * FROM {f'({self.keyed_table(table_name)}) t' if keyed else quote(table_name)}{where}", params
        column, desc = sort
        if column not in self.table_columns().get(table_name, ()):
            raise ValueError(tr("error.column_not_found", column=column))
        return (f"SELECT {'*' if keyed else f'* EXCLUDE ({MARK_KEY})'} FROM ({self.keyed_table(table_name)}) t{where}"
                f" ORDER BY {quote(column)} {'DESC' if desc else 'ASC'} NULLS LAST, {MARK_KEY}", params)

    def marked_query(self, table_name: str, keys: Sequence[Any], keyed: bool = False) -> tuple[str, list[Any]]:
        """SELECT das linhas marcadas (identidades `keys`), na ordem da tabela; sem keyed, so as colunas da tabela."""
        # !T: The IN filter over a parallel scan of a big table (several row groups) returns rows out of order: the
        # !T: position in the table is numbered before the filter and the result is ordered by it
        columns = "* EXCLUDE (mdb2sql_pos)" if keyed else f"* EXCLUDE (mdb2sql_pos, {MARK_KEY})"
        numbered = f"SELECT row_number() OVER () AS mdb2sql_pos, * FROM ({self.keyed_table(table_name)}) t"
        return (f"SELECT {columns} FROM ({numbered}) m WHERE {MARK_KEY} IN (SELECT unnest(?)) ORDER BY mdb2sql_pos",
                [list(keys)])

    def fetch_rows(self, query: str, params: Sequence[Any] = (), limit: Optional[int] = None,
                   offset: int = 0) -> List[Dict[str, Any]]:
        """Linhas (dicts por coluna) de uma consulta do proprio app, ate limit, pulando as `offset` primeiras."""
        # !T: Plain Python values, not pandas: DECIMAL(10,0) stays 1 (pandas would show 1.0) and NULL stays None
        # !T: No ORDER BY: DuckDB keeps the insertion order (preserve_insertion_order), so the pages follow the table
        with self.cursor() as cursor:
            page = "" if limit is None else f" LIMIT {int(limit)} OFFSET {int(offset)}"
            cursor.execute(f"{query}{page}", list(params))
            columns = unique_names(column[0] for column in cursor.description)
            return [dict(zip(columns, row)) for row in cursor.fetchall()]

    def query_table(
        self, table_name: str, limit: int = 100, filters: Filters = (), search: str = "", keyed: bool = False,
        offset: int = 0, sort: tuple[str, bool] | None = None,
    ) -> List[Dict[str, Any]]:
        """
        Executa SELECT na tabela e retorna ate limit linhas a partir de offset (so as que passam nos filtros e na
        pesquisa): uma pagina da aba Dados. sort: (coluna, decrescente) ordena a tabela inteira no banco, os NULL no
        fim e os empates na ordem da tabela (as paginas nao repetem nem pulam linhas), como o Zig.
        """
        if not self.conn:
            return []

        # SELECT com LIMIT para nao carregar tabela inteira
        return self.fetch_rows(*self.select_table(table_name, filters, search, keyed, sort), limit, offset)

    def column_types(self) -> Dict[str, Dict[str, str]]:
        """Tipo de cada coluna de cada tabela (o do DuckDB: INTEGER, DOUBLE, DECIMAL(10,2), VARCHAR...)."""
        with self.cursor() as cursor:
            rows = cursor.execute(
                "SELECT table_name, column_name, data_type FROM information_schema.columns WHERE table_catalog ="
                " current_database() AND table_schema = current_schema() ORDER BY ordinal_position"
            ).fetchall()
        types: Dict[str, Dict[str, str]] = {}
        for table, column, kind in rows:
            types.setdefault(table, {})[column] = kind
        return types

    def table_columns(self) -> Dict[str, List[str]]:
        """Colunas de cada tabela, na ordem, numa consulta so (PRAGMA por tabela: ~2.5 s em 287 tabelas)."""
        with self.cursor() as cursor:
            columns = cursor.execute(
                "SELECT table_name, column_name FROM information_schema.columns WHERE table_catalog = current_database()"
                " AND table_schema = current_schema() ORDER BY ordinal_position"
            ).fetchall()
        by_table: Dict[str, List[str]] = {}
        for table, column in columns:
            by_table.setdefault(table, []).append(column)
        return by_table

    def execute_query(self, query: str, limit: int = 1000) -> tuple[List[str], List[Dict[str, Any]], bool]:
        """
        Executa SQL livre, so de leitura; devolve (colunas, ate limit linhas, ha mais linhas).

        Comando que nao e de leitura e recusado antes de rodar (PermissionError): o banco, a copia convertida e a
        memoria nunca mudam.
        """
        if not self.conn:
            return [], [], False
        if not reads_only(query):
            raise PermissionError(tr("error.sql_read_only"))

        with self.cursor() as cursor:
            # !T: The cursor is closed after the query, which rolls this transaction back (temporary objects too)
            cursor.execute("BEGIN TRANSACTION READ ONLY")
            try:
                cursor.execute(query)
            except duckdb.TransactionException as exc:  # o motor recusou uma escrita
                raise PermissionError(tr("error.sql_read_only")) from exc
            if cursor.description is None:  # comando sem resultado (SET, CREATE ...)
                return [], [], False
            columns = unique_names(column[0] for column in cursor.description)
            rows = cursor.fetchmany(limit + 1)
        return columns, [dict(zip(columns, row)) for row in rows[:limit]], len(rows) > limit

    def search_tables(self, search: str, stop: Callable[[], bool] = lambda: False) -> List[tuple[str, int]]:
        """(tabela, linhas encontradas) de cada tabela com a pesquisa; so as que tem alguma.

        !T: Exactly the table search rule (search_where over every column as text: every word in one cell, no case or
        !T: accents), so the count listed is the count the opened table shows. `stop` is checked between tables so
        !T: a newer search ends this one
        """
        by_table = self.table_columns()
        found = []
        for table in self.list_tables():
            if stop():
                break
            where, params = search_where(by_table.get(table, []), search)
            if not where:  # pesquisa vazia: nenhuma tabela entra
                continue
            with self.cursor() as cursor:
                count = cursor.execute(f"SELECT COUNT(*) FROM {quote(table)} WHERE {where}", params).fetchone()[0]
            if count:
                found.append((table, count))
        return found

    def table_counts(self, stop: Callable[[], bool] = lambda: False) -> Dict[str, Optional[int]]:
        """Linhas de cada tabela (lista de tabelas com a contagem, igual nas 4 versoes); None se nao deu para contar.
        `stop` e conferido entre as tabelas: o app conta depois de abrir, em segundo plano, e para ao fechar o arquivo
        ou abrir outro (devolve o que contou ate ali).

        !T: A SQLite file (also the one converted from Access) is counted by sqlite3 straight from the file: through
        !T: the attached DuckDB views of 287 tables took 5.9 s, sqlite3 0.3 s. DuckDB files count in one
        !T: UNION ALL query (0.16 s); a table that fails is counted alone and becomes None
        """
        tables = self.list_tables()
        if self.sqlite_file is not None:
            # a conexao sqlite3 registrada como um cursor: close() a interrompe e espera, antes de apagar o convertido
            with self._tracked(lambda _conn: sqlite3.connect(Path(str(self.sqlite_file)).as_uri() + "?mode=ro",
                                                             uri=True)) as lite:
                return self._count_each(tables, lite.execute, stop)
        with self.cursor() as cursor:
            try:
                union = " UNION ALL ".join(f"SELECT {i}, COUNT(*) FROM {quote(t)}" for i, t in enumerate(tables))
                counts = dict(cursor.execute(union).fetchall()) if tables else {}
                return {table: counts.get(i) for i, table in enumerate(tables)}
            except duckdb.Error:  # a interrupcao de close() tambem: com stop() verdadeiro nada mais e contado
                return self._count_each(tables, cursor.execute, stop)

    @staticmethod
    def _count_each(
        tables: List[str], execute: Callable[[str], Any], stop: Callable[[], bool]
    ) -> Dict[str, Optional[int]]:
        counts: Dict[str, Optional[int]] = {}
        for table in tables:
            if stop():
                break
            try:
                counts[table] = execute(f"SELECT COUNT(*) FROM {quote(table)}").fetchone()[0]
            except (sqlite3.Error, duckdb.Error):
                counts[table] = None  # a tabela que falha fica sem contagem; as outras seguem
        return counts

    def get_row_count(self, table_name: str, filters: Filters = (), search: str = "") -> int:
        """
        Retorna numero total de linhas em uma tabela (com filtros/pesquisa: so as que passam neles).
        """
        if not self.conn:
            return 0

        self._validate_table_name(table_name)

        where, params = self._where(table_name, filters, search)
        with self.cursor() as cursor:
            result = cursor.execute(f"SELECT COUNT(*) FROM {quote(table_name)}{where}", params).fetchone()
        return result[0] if result else 0

    def close(self) -> None:
        """
        Fecha conexao com o banco - sempre chame ao finalizar uso.
        """
        with self._idle:
            # consultas de outras threads (tabela, contagem, busca global, SQL) sao interrompidas, nao esperadas ate o
            # fim: quem fecha ja descarta o resultado delas (uma contagem longa travava a tela ~1,5 s)
            # !T: Repeated: an interrupt that lands between two queries of a worker, or before the engine starts the
            # !T: query, is lost (measured: DuckDB 2.0 and sqlite3 between queries; DuckDB 100 of 100 right as a worker
            # !T: started one).
            # !T: The wait still ends on the signal (notify_all when a handle closes); the 50 ms only repeat the interrupt
            while self._cursors:
                for cursor in self._cursors:
                    cursor.interrupt()
                self._idle.wait(0.05)
            if self.conn:
                # !T: Explicitly close connection to release file handle
                self.conn.close()
            self.conn = None
        self.current_db = None
        self.reader = ""
        self.sqlite_file = None
        self._tables = None
        self._keyed = {}
        self._broken = {}
        self._direct = False

    def release(self) -> None:
        """Fecha; o SQLite convertido do Access e apagado (com a pasta dele)."""
        self.close()
        converted, self.converted = self.converted, None
        if converted is not None:
            shutil.rmtree(converted.parent, ignore_errors=True)

    def __enter__(self):
        # Suporte a context manager (with statement)
        return self

    def __exit__(self, exc_type, exc_val, exc_tb):
        # Fecha conexao automaticamente ao sair do with (e apaga o SQLite convertido)
        # !T: Context manager is the reliable way to manage resources
        self.release()
