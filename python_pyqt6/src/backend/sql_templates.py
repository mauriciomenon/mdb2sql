# Modelos da aba SQL (1.5.0): 7 consultas so de leitura com a tabela aberta e a 1a coluna dela
# !T: Pure: no query and no Qt; `tr` gives the label and the placeholder words of the current language

from typing import Callable

from backend.access import quote

# (chave do rotulo, SQL): {t} a tabela, {c} a 1a coluna, {text} o texto a filtrar, {empty} o nome da contagem de vazios.
# CAST(... AS VARCHAR): ILIKE numa coluna numerica da Binder Error no DuckDB 2.0. Sem JOIN e so SELECT (dono 01/12)
TEMPLATES = (
    ("sql.tpl.preview", "SELECT * FROM {t} LIMIT 100;"),
    ("sql.tpl.filter", "SELECT * FROM {t} WHERE CAST({c} AS VARCHAR) ILIKE '%{text}%' LIMIT 100;"),
    ("sql.tpl.sort", "SELECT * FROM {t} ORDER BY {c} DESC NULLS LAST LIMIT 100;"),
    ("sql.tpl.count", "SELECT {c}, COUNT(*) AS total FROM {t} GROUP BY {c} ORDER BY total DESC LIMIT 100;"),
    ("sql.tpl.duplicates",
     "SELECT {c}, COUNT(*) AS total FROM {t} GROUP BY {c} HAVING COUNT(*) > 1 ORDER BY total DESC LIMIT 100;"),
    ("sql.tpl.distinct", "SELECT DISTINCT {c} FROM {t} ORDER BY {c} LIMIT 100;"),
    ("sql.tpl.empty",
     "SELECT COUNT(*) AS total, COUNT(*) FILTER (WHERE {c} IS NULL OR trim(CAST({c} AS VARCHAR)) = '') AS {empty}"
     " FROM {t};"),
)


def sql_templates(table: str | None, column: str | None, tr: Callable[[str], str]) -> list[tuple[str, str]]:
    """(rotulo, SQL) dos 7 modelos; sem tabela ou coluna aberta, a palavra do idioma (table, column) no lugar."""
    words = {"t": quote(table or tr("sql.tpl.word_table")), "c": quote(column or tr("sql.tpl.word_column")),
             "text": tr("sql.tpl.word_text"), "empty": tr("sql.tpl.word_empty")}
    return [(tr(key), sql.format(**words)) for key, sql in TEMPLATES]
