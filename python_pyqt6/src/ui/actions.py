# Acoes e atalhos da janela principal: as QAction dos menus, dos botoes e dos menus de clique direito, com o texto
# pelo catalogo (o idioma troca na hora) e os grupos de Configuracoes
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

from typing import Callable

from PyQt6.QtCore import Qt
from PyQt6.QtGui import QAction, QActionGroup, QGuiApplication, QKeySequence

from shared import i18n
from shared.i18n import tr
from ui.preferences import MATCHES, SCOPES, THEMES


class Actions:
    """Acoes e atalhos."""

    def _action(self, key: str, slot: Callable, shortcut: QKeySequence | str | None = None, checkable: bool = False) -> QAction:
        action = QAction(self, checkable=checkable)
        self._t(action.setText, key)
        if shortcut is not None:
            action.setShortcut(QKeySequence(shortcut))
        action.triggered.connect(slot)
        return action

    def _create_actions(self) -> None:
        self.open_action = self._action("action.open", self.choose_database, QKeySequence.StandardKey.Open)
        self._t(self.open_action.setToolTip, "tip.open")
        self.open_typed_action = self._action("action.open_typed", self.open_typed_path)  # = Enter no caminho
        self._t(self.open_typed_action.setToolTip, "tip.open_path")
        self.reload_action = self._action("action.reload", self.load_database, "F5")
        self._t(self.reload_action.setToolTip, "tip.reload")
        self.close_db_action = self._action("action.close", self.release_database, "Ctrl+W")
        self.quit_action = self._action("action.quit", self.close, "Ctrl+Q")

        # Salvar / Salvar como...: o banco inteiro em SQLite, DuckDB ou Excel (uma aba por tabela), com qualquer
        # banco aberto; Exportar fica com o que e mais especifico
        self.save_action = self._action("action.save", lambda: self.save_database(), QKeySequence.StandardKey.Save)
        self.save_as_action = self._action("action.save_as", lambda: self.save_database(save_as=True), "Ctrl+Shift+S")

        def formats(slot: Callable[[str], None]) -> list[QAction]:
            # CSV... / Excel (.xlsx)... de um submenu de Exportar
            return [self._action(key, lambda _c=False, s=suffix: slot(s))
                    for suffix, key in ((".csv", "export.csv"), (".xlsx", "export.xlsx"))]

        self.export_table_actions = formats(self.export_table_as)
        self.export_marked_actions = formats(self.export_marked_as)
        self.export_table_schema_actions = formats(self.export_table_schema_as)
        self.export_db_schema_actions = formats(self.export_db_schema_as)
        self.export_all_csv_action = self._action("export.all_csv", self.export_all_csv)
        self.export_sql_actions = formats(self.export_sql_as)
        self.export_search_action = self._action("export.search_all", self.export_search_all)
        self.copy_log_action = self._action(
            "action.copy_log", lambda: QGuiApplication.clipboard().setText(self.log_view.toPlainText())
        )
        self.copy_log_action.setEnabled(False)  # Log vazio: nada a copiar (como no Tauri); a 1a linha habilita (log)

        # linhas marcadas (aba Dados): Espaco na grade, Editar e o menu da celula marcam/desmarcam a linha atual
        self.mark_action = self._action("action.mark", self.toggle_current_mark, "Space")
        self.mark_action.setShortcutContext(Qt.ShortcutContext.WidgetWithChildrenShortcut)
        self.unmark_all_action = self._action("action.unmark_all", self.unmark_all)
        self.only_marked_action = self._action("action.only_marked", self.set_only_marked, checkable=True)
        # linhas marcadas exclusivas da Pesquisa Avancada (independentes da aba Dados)
        self.terms_mark_action = self._action("action.mark", self.toggle_current_term_mark, "Space")
        self.terms_mark_action.setShortcutContext(Qt.ShortcutContext.WidgetWithChildrenShortcut)
        self.terms_unmark_all_action = self._action("action.unmark_all", self.unmark_all_terms)

        self.copy_action = self._action("action.copy_value", self.copy_selection, QKeySequence.StandardKey.Copy)
        # !T: Scoped to the tables so Ctrl+C keeps working in the text fields
        self.copy_action.setShortcutContext(Qt.ShortcutContext.WidgetWithChildrenShortcut)
        self.copy_row_action = self._action("action.copy_row", lambda: self.copy_rows())
        self.copy_row_header_action = self._action("action.copy_row_header", lambda: self.copy_rows(header=True))

        # clique direito numa celula da aba Data: filtro coluna = valor feito na consulta ao banco
        self.filter_value_action = self._action("action.filter_value", self.filter_by_current_cell)
        self.clear_filters_action = self._action("action.clear_filters", self.clear_filters)
        self.clear_filters_action.setEnabled(False)
        # uma acao so para o botao da aba Data e o menu do cabecalho (nada duplicado)
        self.columns_action = self._action("action.columns", self.choose_columns)
        self._t(self.columns_action.setIconText, "action.columns")  # !T: The default iconText drops the "..."
        self._t(self.columns_action.setToolTip, "tip.columns")

        self.find_action = self._action("action.find", self._focus_search, QKeySequence.StandardKey.Find)
        self.tables_action = self._action("action.go_tables", self._focus_tables)
        self.favorite_action = self._action("action.fav_toggle", lambda: self.toggle_favorite(), "Ctrl+D")
        self.data_tab_action = self._action("tab.data_menu", lambda: self.tabs.setCurrentIndex(0))
        self.schema_tab_action = self._action("tab.schema_menu", lambda: self.tabs.setCurrentIndex(1))
        self.sql_tab_action = self._action("tab.sql_menu", self._focus_sql)
        # Ctrl+Enter so na caixa do SQL (dono 10/12; o menu mostra "Ctrl+Enter"); Ctrl com o Enter principal tambem vale
        self.run_sql_action = self._action("action.run_sql", self.run_sql)
        self.run_sql_action.setShortcuts([QKeySequence("Ctrl+Enter"), QKeySequence("Ctrl+Return")])
        self.run_sql_action.setShortcutContext(Qt.ShortcutContext.WidgetWithChildrenShortcut)
        self._t(self.run_sql_action.setToolTip, "tip.run_sql")
        # Exibir > Modelos...: a aba SQL com a lista do botao aberta
        self.templates_action = self._action("button.templates", lambda: (self._focus_sql(), self.templates_button.click()))
        self.terms_tab_action = self._action("tab.terms_menu", self._focus_terms)
        self.run_terms_action = self._action("terms.run", self.run_terms)
        # o menu mostra "Enter", o da caixa dos termos (nela o Ctrl+Enter quebra a linha): o texto depois da tabulacao
        # aparece no lugar do atalho
        self._t(lambda text: self.run_terms_action.setText(f"{text}\tEnter"), "terms.run")
        self.copy_hits_action = self._action("terms.copy_hits", self.copy_term_hits)
        self.export_terms_actions = []
        for suffix, key in ((".xlsx", "export.xlsx"), (".csv", "export.csv"), (".sqlite", "export.sqlite"),
                            (".duckdb", "export.duckdb")):
            self.export_terms_actions.append(self._action(key, lambda _c=False, s=suffix: self.export_terms_as(s)))
        # Exato | Contem na aba Termos; o padrao em Configuracoes > Comparacao dos termos (gravado)
        match = self.default_match()
        self.match_group = QActionGroup(self)
        self.match_actions: dict[str, QAction] = {}
        self.default_match_group = QActionGroup(self)
        self.default_match_actions: dict[str, QAction] = {}
        for name, key in MATCHES.items():
            action = self._action(key, lambda _checked=False: None, checkable=True)
            self._t(action.setToolTip, "terms.match_tip")
            action.setChecked(name == match)
            self.match_group.addAction(action)
            self.match_actions[name] = action
            default = self._action(key, lambda _checked=False, n=name: self.set_default_match(n), checkable=True)
            default.setChecked(name == match)
            self.default_match_group.addAction(default)
            self.default_match_actions[name] = default

        # Nova pesquisa | No resultado na Pesquisa Avancada (filtro sobre filtro)
        self.terms_target_group = QActionGroup(self)
        self.terms_target_actions: dict[str, QAction] = {}
        for name, key in (("new", "terms.new_search"), ("results", "terms.in_results")):
            action = self._action(key, lambda _checked=False, n=name: self._on_terms_target(n), checkable=True)
            action.setChecked(name == "new")
            self.terms_target_group.addAction(action)
            self.terms_target_actions[name] = action

        # Configuracoes > Tema: Sistema, Claro, Escuro (gravado entre execucoes)
        self.theme_group = QActionGroup(self)
        self.theme_actions: dict[str, QAction] = {}
        saved = str(self.settings.value("theme", "system"))
        for name in THEMES:
            action = self._action(f"theme.{name}", lambda _checked=False, n=name: self.set_theme(n), checkable=True)
            action.setChecked(name == saved)
            self.theme_group.addAction(action)
            self.theme_actions[name] = action

        # Configuracoes > Idioma: English (padrao), Portugues (Brasil), Espanol; vale na hora (igual nas 4 versoes)
        self.language_group = QActionGroup(self)
        self.language_actions: dict[str, QAction] = {}
        for code in i18n.LANGUAGES:
            action = QAction(tr(f"language.{code}"), self, checkable=True)
            action.setChecked(code == i18n.language())
            # o idioma que ja esta nao refaz a tela (o Schema perderia as ocultas e larguras, como nas outras 3)
            action.triggered.connect(lambda _checked=False, c=code: c != i18n.language() and self.set_language(c))
            self.language_group.addAction(action)
            self.language_actions[code] = action

        # pesquisa da aba Data: Tabela atual | Todas as tabelas junto ao campo; o escopo inicial vem de
        # Configuracoes > Escopo padrao da busca (gravado entre execucoes)
        scope = self.default_scope()
        self.scope_group = QActionGroup(self)
        self.scope_actions: dict[str, QAction] = {}
        self.default_scope_group = QActionGroup(self)
        self.default_scope_actions: dict[str, QAction] = {}
        # o mesmo par na Pesquisa Avancada, com o padrao proprio dela (Configuracoes > Preferencias > Pesquisa
        # Avancada, inicial Todas as tabelas: BRIEF 17 e 22); as linhas que nao viram termo, idem
        terms_defaults = self.terms_defaults()
        self.terms_ignore = {key: terms_defaults[key] for key in ("ignore_blank", "ignore_dash")}
        self.terms_scope_group = QActionGroup(self)
        self.terms_scope_actions: dict[str, QAction] = {}
        for name, key in SCOPES.items():
            action = self._action(key, lambda _checked=False: self._scope_changed(), checkable=True)
            action.setChecked(name == scope)
            self.scope_group.addAction(action)
            self.scope_actions[name] = action
            terms = self._action(key, lambda _checked=False: None, checkable=True)
            terms.setChecked(name == terms_defaults["scope"])
            self.terms_scope_group.addAction(terms)
            self.terms_scope_actions[name] = terms
            default = self._action(key, lambda _checked=False, n=name: self.set_default_scope(n), checkable=True)
            default.setChecked(name == scope)
            self.default_scope_group.addAction(default)
            self.default_scope_actions[name] = default

        # Configuracoes > Exibir NULL (padrao desligado = celula vazia, como antes; gravado entre execucoes)
        self.show_null_action = QAction(self, checkable=True)
        self._t(self.show_null_action.setText, "settings.show_null")
        self.show_null_action.setChecked(self.settings.value("show_null", False, type=bool))
        self.show_null_action.toggled.connect(self.set_show_null)
