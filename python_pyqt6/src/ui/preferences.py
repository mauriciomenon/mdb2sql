# Configuracoes da janela principal: Tema, Idioma, Escopo padrao da busca, Comparacao dos termos, Exibir NULL e o
# dialogo Configuracoes > Preferencias... (Geral e os padroes da Pesquisa Avancada), gravados em QSettings
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

import os

from PyQt6.QtCore import QCoreApplication, QLibraryInfo, QLocale, QSettings, Qt, QTranslator
from PyQt6.QtGui import QGuiApplication

from shared import i18n
from shared.i18n import tr
from ui import theme
from ui.dialogs import TERMS_DEFAULTS, Preferences

# onde a pesquisa da aba Data procura (valor gravado em QSettings "search_scope" -> texto)
SCOPES = {"table": "scope.table", "all": "scope.all"}
# comparacao da pesquisa de termos (valor gravado em QSettings "terms_match" -> texto)
MATCHES = {"whole": "terms.whole", "contains": "terms.contains"}
# Configuracoes > Tema: valor gravado em QSettings -> esquema de cores do Qt
THEMES = {"system": Qt.ColorScheme.Unknown, "light": Qt.ColorScheme.Light, "dark": Qt.ColorScheme.Dark}


def app_settings() -> QSettings:
    """Configuracoes do usuario (no Windows, o registro); MDB2SQL_SETTINGS=<arquivo.ini> usa esse arquivo no lugar."""
    path = os.environ.get("MDB2SQL_SETTINGS")
    return QSettings(path, QSettings.Format.IniFormat) if path else QSettings()


_qt_texts: QTranslator | None = None


def load_qt_texts(language: str) -> None:
    """Textos do proprio Qt (menu de contexto dos campos, botoes de dialogo) no idioma escolhido; ingles sem arquivo."""
    global _qt_texts
    app = QCoreApplication.instance()
    if app is None:
        return
    if _qt_texts is not None:
        app.removeTranslator(_qt_texts)
    _qt_texts = QTranslator(app)
    if _qt_texts.load(QLocale(language), "qtbase", "_", QLibraryInfo.path(QLibraryInfo.LibraryPath.TranslationsPath)):
        app.installTranslator(_qt_texts)


def apply_theme(name: str) -> None:
    # !T: Unknown = follow the system; Qt 6.8+ restyles every window when the scheme changes
    hints = QGuiApplication.styleHints()
    hints.setColorScheme(THEMES.get(name, Qt.ColorScheme.Unknown))
    # as cores e formas das 4 versoes (theme.py); "sistema" so escolhe entre o claro e o escuro delas
    theme.apply(name == "dark" or (name != "light" and hints.colorScheme() == Qt.ColorScheme.Dark))


class SettingsMenu:
    """Menu Configuracoes e o dialogo Preferencias."""

    def set_theme(self, name: str) -> None:
        self.settings.setValue("theme", name)
        self.theme_actions[name].setChecked(True)
        apply_theme(name)

    def default_scope(self) -> str:
        # padrao Todas as tabelas (BRIEF 18 a): com Tabela atual, a busca com a 1a tabela aberta nao achava nada
        scope = str(self.settings.value("search_scope", "all"))
        return scope if scope in SCOPES else "all"

    def set_default_scope(self, name: str) -> None:
        # grava o padrao e ja vale na aba Dados (a Pesquisa Avancada nao segue: BRIEF 17)
        self.settings.setValue("search_scope", name)
        self.default_scope_actions[name].setChecked(True)
        self.scope_actions[name].setChecked(True)
        self._scope_changed()

    def default_match(self) -> str:
        match = str(self.settings.value("terms_match", "whole"))
        return match if match in MATCHES else "whole"

    def set_default_match(self, name: str) -> None:
        # Configuracoes > Comparacao dos termos: grava e ja vale na aba Termos
        self.settings.setValue("terms_match", name)
        self.default_match_actions[name].setChecked(True)
        self.match_actions[name].setChecked(True)

    def terms_defaults(self) -> dict:
        """Padroes da Pesquisa Avancada gravados (Configuracoes > Preferencias > Pesquisa Avancada; BRIEF 22)."""
        scope = str(self.settings.value("terms_scope", TERMS_DEFAULTS["scope"]))
        return {"match": self.default_match(), "scope": scope if scope in SCOPES else TERMS_DEFAULTS["scope"],
                **{key: self.settings.value(f"terms_{key}", TERMS_DEFAULTS[key], type=bool)
                   for key in ("ignore_blank", "ignore_dash")}}

    def show_preferences(self) -> None:
        """Configuracoes > Preferencias...: Geral aplica como o menu; Pesquisa Avancada grava os padroes e ja vale."""
        general = {"theme": str(self.settings.value("theme", "system")), "language": i18n.language(),
                   "scope": self.default_scope(), "rows": self.default_rows(), "show_null": self.show_null_action.isChecked(),
                   "default_dir": str(self.open_dir())}
        box = Preferences(general, self.terms_defaults(), self.tabs.currentWidget() is self.terms_page, self)
        box.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose)
        box.accepted.connect(lambda: self._apply_preferences(general, box.general(), box.terms.values()))
        box.open()

    def _apply_preferences(self, before: dict, general: dict, terms: dict) -> None:
        if general["theme"] != before["theme"]:
            self.set_theme(general["theme"])
        if general["rows"] != before["rows"]:
            self.set_default_rows(general["rows"])
        if general["scope"] != before["scope"]:
            self.set_default_scope(general["scope"])
        self.show_null_action.setChecked(general["show_null"])  # toggled grava e aplica
        if general["default_dir"] != before["default_dir"]:  # so a troca grava: sem ela o padrao segue o sistema
            self.settings.setValue("default_dir", general["default_dir"])
        self.set_default_match(terms["match"])
        for key in ("scope", "ignore_blank", "ignore_dash"):
            self.settings.setValue(f"terms_{key}", terms[key])
        self.set_terms_options(terms)
        if general["language"] != before["language"]:  # por ultimo: refaz os textos da tela
            self.set_language(general["language"])

    def set_show_null(self, show: bool) -> None:
        # so a grade: ligado mostra o texto NULL, desligado a celula fica vazia; copiar, filtrar e exportar nao mudam. No
        # Schema nao ha NULL do banco: a coluna fora da chave primaria fica vazia
        self.settings.setValue("show_null", bool(show))
        # e a grade da Pesquisa Avancada (criada depois da 1a chamada, em _create_terms_page)
        for model in (self.table_model, self.sql_model, getattr(self, "terms_model", None)):
            if model is not None:
                model.set_null_text(tr("grid.null") if show else "")

    def set_language(self, code: str) -> None:
        # vale na hora, igual nas 4 versoes: textos, menus, dicas, as barras e os textos do proprio Qt
        self.settings.setValue("language", code)
        self.language_actions[code].setChecked(True)
        i18n.set_language(code)
        load_qt_texts(code)
        self.retranslate()
