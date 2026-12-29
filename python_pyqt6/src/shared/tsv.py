# Texto separado por TAB para a area de transferencia (cola em colunas no Excel/LibreOffice)
# !T: A value with TAB, line break or quote goes inside double quotes, with inner quotes doubled


def value_text(value: object) -> str:
    """O texto de um valor como nas outras versoes e no CSV: true e false em minusculas (o str do Python da True)."""
    return str(value).lower() if isinstance(value, bool) else str(value)


def tsv_field(value: object) -> str:
    text = "" if value is None else value_text(value)
    if any(char in text for char in '\t\n\r"'):
        return '"' + text.replace('"', '""') + '"'
    return text


def rows_to_tsv(rows: list[list[object]], header: list[str] | None = None) -> str:
    lines = ([header] if header is not None else []) + rows
    return "\n".join("\t".join(tsv_field(value) for value in line) for line in lines)
