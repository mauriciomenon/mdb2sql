# /// script
# requires-python = ">=3.12"
# ///
"""Gera o SQLite das capturas do Zig (`mdb2sql-zig --capture <pasta> --db <arquivo>`), so com dados inventados.

As conferencias da captura (src/gui/capture_frames.zig) usam os nomes de src/capture.zig: first_table, second_table,
fav_tables, late_table (depois da coluna 10.000 do catalogo), filter_column/filter_value e mark_terms. Num banco sem
essas tabelas 6 conferencias falhavam sempre e 24 cenas eram puladas (auditoria 15/12). Tambem grava ao lado a lista de
termos para MDB2SQL_CAPTURE_TERMS. Mudou um nome em capture.zig: muda aqui.

Uso: uv run --script zig_imgui/scripts/make_capture_db.py <saida.sqlite>
"""

import sqlite3
import sys
from pathlib import Path

FIRST, SECOND, LATE = "RANGER_SOSTAT", "RANGER_SOANLG", "RANGER_SOXAGC"
FAVORITES = ("RANGER_SOSTAT", "RANGER_SOEQID", "RANGER_SOTEXT")
MARK_TERMS = (
    "TURBINA CGI VIBRACION ANORMAL 1 CANAL 1",
    "GENERADOR GGB ALIMENTACION CONTROL 24VCC",
    "GENERADOR GGB INTERRUPTORES CONTROL CIRCUITO 2",
    "GENERADOR COJ EMP VIBRACION",
)
LATE_TERM = "ELSUL"
SUBNAMS = ("U01", "U02", "U9A", "U18A")
ROWS = 1000  # a pagina 2 (linhas 101 a 200) existe com Linhas 100 mesmo com o filtro SUBNAM = U02 (1 linha em 4)
WIDE_TABLES, WIDE_COLUMNS = 6, 1800  # 10.800 colunas antes de LATE no catalogo (o SQLite aceita 2.000 por tabela)


def points(table: str, n: int) -> list[tuple]:
    rows = [(i, f"PONTO {table[-4:]} {i:04d}", SUBNAMS[i % len(SUBNAMS)], f"descricao {i}", i * 1.5) for i in range(1, n + 1)]
    for k, term in enumerate(MARK_TERMS):  # um ponto por termo, espalhados pelas paginas (tabela curta: no comeco)
        i = 10 + 60 * k if n >= ROWS else 10 + k
        rows[i - 1] = (i, term, SUBNAMS[1], f"descricao {i}", i * 1.5)
    return rows


def make(path: Path) -> None:
    path.unlink(missing_ok=True)
    con = sqlite3.connect(path)
    point_tables = {FIRST: ROWS, SECOND: 150, FAVORITES[1]: 40, FAVORITES[2]: 40}
    for table, n in point_tables.items():
        con.execute(f'CREATE TABLE "{table}" (ID INTEGER PRIMARY KEY, PNTNAM TEXT, SUBNAM TEXT, DESCR TEXT, VALOR REAL)')
        con.executemany(f'INSERT INTO "{table}" VALUES (?, ?, ?, ?, ?)', points(table, n))
    # o termo da busca global em 3 tabelas, uma delas depois da coluna 10.000
    for table in (FIRST, SECOND):
        con.execute(f'UPDATE "{table}" SET DESCR = ? WHERE ID = 5', (f"linha {LATE_TERM} 5",))
    for w in range(1, WIDE_TABLES + 1):
        cols = ", ".join(f"C{c:04d} TEXT" for c in range(1, WIDE_COLUMNS + 1))
        con.execute(f'CREATE TABLE "RANGER_SOW{w:02d}" (ID INTEGER, {cols})')
        con.execute(f'INSERT INTO "RANGER_SOW{w:02d}" (ID, C0001) VALUES (1, ?)', (f"larga {w}",))
    con.execute(f'CREATE TABLE "{LATE}" (ID INTEGER, AGCNAM TEXT)')
    con.executemany(f'INSERT INTO "{LATE}" VALUES (?, ?)', [(1, f"AGC {LATE_TERM}"), (2, "AGC OUTRA")])
    con.commit()
    con.close()
    # a lista da aba Pesquisa Avancada (MDB2SQL_CAPTURE_TERMS): os termos marcados e um que nao existe
    # newline="": o \r\n vai como esta (no Windows o modo texto fazia \r\r\n, uma linha vazia a mais por termo; PR 35)
    terms = "\r\n".join([*MARK_TERMS, LATE_TERM, "TERMO QUE NAO EXISTE"]) + "\r\n"
    path.with_suffix(".terms.txt").write_text(terms, encoding="utf-8", newline="")


def self_check(path: Path) -> None:
    con = sqlite3.connect(path)
    names = [r[0] for r in con.execute("SELECT name FROM sqlite_master WHERE type = 'table' ORDER BY name")]
    before_late = sum(len(con.execute(f'PRAGMA table_info("{n}")').fetchall()) for n in names if n < LATE)
    assert before_late > 10_000, before_late
    assert con.execute(f'SELECT COUNT(*) FROM "{FIRST}"').fetchone()[0] > 200
    for term in MARK_TERMS:
        assert con.execute(f'SELECT COUNT(*) FROM "{FIRST}" WHERE PNTNAM = ?', (term,)).fetchone()[0] == 1, term
    assert con.execute(f"SELECT COUNT(*) FROM \"{FIRST}\" WHERE SUBNAM = 'U02'").fetchone()[0] > 200
    con.close()
    assert b"\r\r" not in path.with_suffix(".terms.txt").read_bytes()


if __name__ == "__main__":
    out = Path(sys.argv[1])
    make(out)
    self_check(out)
    print(f"{out} ({out.stat().st_size} bytes) e {out.with_suffix('.terms.txt').name}")
