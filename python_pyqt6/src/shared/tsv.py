# Texto separado por TAB para a area de transferencia (cola em colunas no Excel/LibreOffice)
# !T: A value with TAB, line break or quote goes inside double quotes, with inner quotes doubled


def bytes_text(value: bytes) -> str:
    """Binario como texto: o que e legivel fica como esta; o resto em hexadecimal, como no Go."""
    try:
        text = value.decode("utf-8")
    except UnicodeDecodeError:
        return value.hex().upper()
    return value.hex().upper() if any(char < " " and char not in "\t\n\r" for char in text) else text


def value_text(value: object) -> str:
    """O texto de um valor como nas outras versoes e no CSV: true e false em minusculas (o str do Python da True)."""
    if isinstance(value, bytes):
        return bytes_text(value)
    return str(value).lower() if isinstance(value, bool) else str(value)


def tsv_field(value: object) -> str:
    text = "" if value is None else value_text(value)
    if any(char in text for char in '\t\n\r"'):
        return '"' + text.replace('"', '""') + '"'
    return text


def rows_to_tsv(rows: list[list[object]], header: list[str] | None = None) -> str:
    lines = ([header] if header is not None else []) + rows
    return "\n".join("\t".join(tsv_field(value) for value in line) for line in lines)
