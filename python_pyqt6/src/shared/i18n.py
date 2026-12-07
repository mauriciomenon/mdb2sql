# Textos da interface: um catalogo JSON por idioma (resources/i18n/<codigo>.json, mesmas chaves). Ingles e o padrao;
# Configuracoes > Idioma grava a escolha (QSettings "language") e vale na hora (MainWindow.retranslate).
# !T: tr("key", name=...) formats the text with str.format; a missing key raises KeyError (caught by the tests)

import json

from shared.bundle import resource

LANGUAGES = ("en", "pt_BR", "es")
DEFAULT = "pt_BR"  # portugues por padrao (dono 07/12)
_catalog: dict[str, str] = {}
_language = ""


def catalog(language: str) -> dict[str, str]:
    return json.loads(resource(f"i18n/{language}.json").read_text(encoding="utf-8"))


def set_language(language: str) -> str:
    """Carrega o catalogo (idioma desconhecido: portugues); devolve o idioma em uso."""
    global _catalog, _language
    _language = language if language in LANGUAGES else DEFAULT
    _catalog = catalog(_language)
    return _language


def language() -> str:
    return _language


def tr(key: str, **values: object) -> str:
    if not _catalog:
        set_language(DEFAULT)
    text = _catalog[key]
    return text.format(**values) if values else text


def every_language(key: str, **values: object) -> list[str]:
    """O texto de `key` nos 3 idiomas (o tamanho de um botao nao muda com o idioma)."""
    return [text.format(**values) if values else text for text in (catalog(code)[key] for code in LANGUAGES)]


def num(value: int) -> str:
    """Inteiro com separador de milhar do idioma: 36,754 (en) ou 36.754 (pt_BR, es)."""
    return f"{value:,}".replace(",", tr("number.thousands"))


def counted(key: str, count: int, **values: object) -> str:
    """Texto com o plural certo: a chave '<key>_one' quando count == 1 ('1 tabela'), '<key>' nos outros casos."""
    return tr(f"{key}_one" if count == 1 else key, count=num(count), **values)
