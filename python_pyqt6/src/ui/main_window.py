# Janela principal: a montagem (acoes, barra de cima, abas, menus) e a ligacao dos eventos da janela; cada dominio fica
# no seu modulo de ui/ (sidebar, data_tab, schema_tab, sql_tab, terms_tab, preferences, exporting, database, grids,
# log_panel), herdado aqui
# !T: QMainWindow with toolbar + table sidebar + data/schema/SQL views; database work runs on QThreadPool.
# !T: Every visible text comes from the language catalog (shared.i18n.tr)

import threading
from pathlib import Path
from typing import Any, Callable

from PyQt6.QtCore import QEvent, QPoint, QSize, Qt, QThreadPool, QTimer
from PyQt6.QtGui import QAction, QActionGroup, QGuiApplication, QIcon, QKeySequence
from PyQt6.QtWidgets import (
    QApplication,
    QHBoxLayout,
    QLabel,
    QMainWindow,
    QMenu,
    QProxyStyle,
    QPushButton,
    QSizePolicy,
    QStackedWidget,
    QStyle,
    QStyleFactory,
    QTabWidget,
    QToolBar,
    QWidget,
)

from backend import temp_store
from backend.db_manager import DBManager
from shared import i18n
from shared.about import app_title
from shared.bundle import resource
from shared.i18n import counted, every_language, tr
from ui.data_tab import ROW_LIMITS, DataTab
from ui.database import DatabaseFile
from ui.dialogs import MAIN_BUTTON_STYLE, AboutDialog, ChoiceBox
from ui.exporting import Exporting
from ui.grids import Grids
from ui.log_panel import LogPanel
from ui.preferences import MATCHES, SCOPES, THEMES, SettingsMenu, app_settings
from ui.schema_tab import SchemaTab
from ui.sidebar import TABLES_STYLE, Sidebar
from ui.sql_tab import SqlTab
from ui.terms_tab import TermsTab
from ui.widgets import PathEdit, TabBar
from ui.worker import DatabaseWorker

SEARCH_DELAY_MS = 300
# faixa de cima do mockup v8 (y a partir do topo da area interna): menu 0-30 com a linha (do estilo, no topo da barra
# de cima); barra de cima 30-78, com o campo do caminho e os botoes de 29 px em y=40; abas de 33 px em y=86
MENU_HEIGHT = 30
TOP_BAR_HEIGHT = 48
CONTROL_HEIGHT = 29  # campo do caminho e todos os botoes da barra de cima e da Pesquisa Avancada
TAB_HEIGHT = 33
# respostas das perguntas ao sair (SQLite convertido do Access nao salvo; exportacao em andamento)
SAVE, BACK, EXIT = "save", "back", "exit"


class MenuBarStyle(QProxyStyle):
    """Estilo do app com os itens da barra de menu de no maximo `height` px (mockup v8: 30; o windows11 dava 32).

    !T: QMenuBar hides the items taller than the bar, so a 30 px bar needs items of at most 30 px
    """

    def __init__(self, height: int) -> None:
        super().__init__(QStyleFactory.create(QApplication.style().name()))
        self.item_height = height

    def sizeFromContents(self, kind, option, size, widget=None) -> QSize:  # noqa: N802 (Qt)
        result = super().sizeFromContents(kind, option, size, widget)
        if kind == QStyle.ContentsType.CT_MenuBarItem:
            result.setHeight(min(result.height(), self.item_height))
        return result


class MainWindow(DatabaseFile, DataTab, Exporting, SettingsMenu, TermsTab, SqlTab, SchemaTab, Grids, Sidebar, LogPanel,
                 QMainWindow):
    def __init__(self):
        super().__init__()
        # icone da barra de titulo, da barra de tarefas e dos dialogos, de onde quer que a janela seja aberta (exe,
        # codigo, testes): .ico com varios tamanhos + PNG 1024 para telas de DPI alto
        icon = QIcon(str(resource("mdb2sql.ico")))
        icon.addFile(str(resource("mdb2sql.png")))
        QGuiApplication.setWindowIcon(icon)
        self.settings = app_settings()
        # textos fixos da tela (aplicar, chave, sem &): Configuracoes > Idioma troca todos na hora
        self._texts: list[tuple[Callable[[str], object], str, bool]] = []
        self.manager: DBManager | None = None
        self.current_db_path: Path | None = None
        self.current_db_key = ""  # tamanho|data do arquivo aberto, lidos ao abrir (Access salvo como SQLite)
        self.pending_table_name: str | None = None
        self.loaded_table: tuple[str, int] | None = None  # (name, total rows in the table)
        self.loaded_schema: list[dict[str, Any]] = []  # schema da tabela carregada, como o backend devolve
        self.table_counts: dict[str, int | None] = {}  # linhas de cada tabela (lista de tabelas)
        self.table_order: list[str] = []  # tabelas na ordem do arquivo
        self.favorites: set[str] = set()  # tabelas favoritas, pelo nome, enquanto o programa estiver aberto
        self.sql_query: str | None = None  # ultima consulta da aba SQL que deu certo (para exportar)
        # filtros coluna = valor (clique direito) e colunas ocultas: valem para view_table, ate trocar de tabela
        self.view_table: str | None = None
        self.filters: list[tuple[str, Any]] = []
        self.hidden_columns: set[str] = set()
        # linhas marcadas da aba Dados: tabela -> identidades (MARK_KEY), enquanto o arquivo estiver aberto
        self.marks: dict[str, set[Any]] = {}
        self.loaded_shown = 0  # linhas da consulta na grade (sem as marcadas que vieram so por estarem marcadas)
        self.loaded_only_marked = False  # a grade carregada mostra so as marcadas
        # paginas da aba Dados: o comeco da pagina pedida e o da pagina carregada (tamanho = a lista Linhas)
        self.page_offset = 0
        self.data_sort: tuple[str, bool] | None = None  # aba Dados: (coluna, decrescente) ordenada no banco
        self.loaded_offset = 0
        self.matched_rows = 0  # linhas da tabela que passam nos filtros e na pesquisa
        self.loaded_search = ""  # pesquisa usada na consulta da tabela carregada
        self.loaded_filters: list[tuple[str, Any]] = []  # filtros usados na consulta da tabela carregada
        self.converted_saved = False  # o banco aberto ja foi gravado por Salvar: nada a perguntar ao sair
        # trabalho longo em andamento (_start_job): o que o cancela e, numa exportacao, o nome do arquivo
        self._job: tuple[threading.Event, str] | None = None
        self._table_request = 0
        self._sql_request = 0
        self._db_request = 0
        self._counts_request = 0  # coluna Linhas da lista: contada depois de abrir, parada ao fechar o arquivo
        self._found_request = 0  # pesquisa em todas as tabelas
        self._terms_request = 0  # grade da aba Termos
        self._copy_request = 0  # Copiar Dados da Pesquisa Avancada (na thread de trabalho)
        self._terms_cache: tuple[object, tuple[list[str], int]] = (None, ([], 0))  # (texto e Preferencias, termos)
        self.terms_result: dict[str, Any] | None = None  # ultima pesquisa de termos (backend.terms.search_terms)
        self._busy = 0
        self.thread_pool: QThreadPool = QThreadPool.globalInstance() or QThreadPool(self)
        # pasta temporaria da sessao (SQLite convertidos): a do usuario, senao a do sistema; sem nenhuma das duas, a
        # do arquivo Access, ao abrir. As sobras de uma sessao anterior que caiu sao apagadas
        folders = temp_store.temp_folders()
        stale = sum(temp_store.remove_stale(folder) for folder in folders)
        self.session = temp_store.open_session(folders)

        # !T: Debounce so arrow-key navigation in the table list does not start one query per row
        self.table_load_timer = QTimer(self)
        self.table_load_timer.setSingleShot(True)
        self.table_load_timer.setInterval(150)
        self.table_load_timer.timeout.connect(self._start_table_worker)

        # pesquisa da aba Data e filtro da lista de tabelas: 300 ms depois da ultima tecla (igual nas 4 versoes)
        self.search_timer = QTimer(self)
        self.search_timer.setSingleShot(True)
        self.search_timer.setInterval(SEARCH_DELAY_MS)
        self.search_timer.timeout.connect(self._search_now)
        self.table_filter_timer = QTimer(self)
        self.table_filter_timer.setSingleShot(True)
        self.table_filter_timer.setInterval(SEARCH_DELAY_MS)
        self.table_filter_timer.timeout.connect(self._filter_tables_now)

        self.init_ui()
        self._log_stale(stale)

    # ------------------------------------------------------------------ UI

    def init_ui(self):
        self.setWindowTitle(app_title())
        self.resize(1200, 800)

        self._create_actions()
        self._create_central()
        self._create_sidebar()
        self._create_log()
        self._create_top_bar()
        self._create_menus()
        self._create_status_bar()
        self._update_export_actions()

        # Ordem do Tab: filtro de tabelas, lista, busca, dados
        QWidget.setTabOrder(self.table_filter, self.table_list)
        QWidget.setTabOrder(self.table_list, self.search_edit)
        QWidget.setTabOrder(self.search_edit, self.data_table)

    def _t(self, apply: Callable[[str], object], key: str, plain: bool = False) -> None:
        """Texto fixo da tela pelo catalogo (plain: sem o & do atalho), lembrado para o idioma trocar na hora."""
        self._texts.append((apply, key, plain))
        text = tr(key)
        apply(text.replace("&", "") if plain else text)

    def _action(self, key: str, slot: Callable, shortcut: QKeySequence | str | None = None,
                checkable: bool = False) -> QAction:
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

        # linhas marcadas (aba Dados): Espaco na grade, Editar e o menu da celula marcam/desmarcam a linha atual
        self.mark_action = self._action("action.mark", self.toggle_current_mark, "Space")
        self.mark_action.setShortcutContext(Qt.ShortcutContext.WidgetWithChildrenShortcut)
        self.unmark_all_action = self._action("action.unmark_all", self.unmark_all)
        self.only_marked_action = self._action("action.only_marked", self.set_only_marked, checkable=True)

        self.copy_action = self._action("action.copy_value", self.copy_selection, QKeySequence.StandardKey.Copy)
        # !T: Scoped to the tables so Ctrl+C keeps working in the text fields
        self.copy_action.setShortcutContext(Qt.ShortcutContext.WidgetWithChildrenShortcut)
        self.copy_row_action = self._action("action.copy_row", lambda: self.copy_rows(), "Ctrl+Shift+C")
        self.copy_row_action.setShortcutContext(Qt.ShortcutContext.WidgetWithChildrenShortcut)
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
        self.tables_action = self._action("action.go_tables", self._focus_tables, "Ctrl+T")
        self.favorite_action = self._action("action.fav_toggle", lambda: self.toggle_favorite(), "Ctrl+D")
        self.data_tab_action = self._action("tab.data_menu", lambda: self.tabs.setCurrentIndex(0), "Ctrl+1")
        self.schema_tab_action = self._action("tab.schema_menu", lambda: self.tabs.setCurrentIndex(1), "Ctrl+2")
        self.sql_tab_action = self._action("tab.sql_menu", self._focus_sql, "Ctrl+3")
        self.run_sql_action = self._action("action.run_sql", self.run_sql, "Ctrl+Return")
        self._t(self.run_sql_action.setToolTip, "tip.run_sql")
        # aba Termos (Ctrl+4); Ctrl+Enter nela pesquisa os termos (a acao do SQL fica desabilitada na aba Termos e a
        # dos termos fora dela: um atalho so valendo de cada vez)
        self.terms_tab_action = self._action("tab.terms_menu", self._focus_terms, "Ctrl+4")
        self.run_terms_action = self._action("terms.run", self.run_terms)
        # o menu mostra "Ctrl+Enter" (o texto das 4 versoes); Ctrl com o Enter principal (Return) tambem vale
        for action in (self.run_sql_action, self.run_terms_action):
            action.setShortcuts([QKeySequence("Ctrl+Enter"), QKeySequence("Ctrl+Return")])
        self.copy_hits_action = self._action("terms.copy_hits", self.copy_term_hits)
        self.export_terms_actions = []
        for suffix, key in ((".xlsx", "export.xlsx"), (".csv", "export.csv"), (".sqlite", "export.sqlite"),
                            (".duckdb", "export.duckdb")):
            self.export_terms_actions.append(self._action(key, lambda _c=False, s=suffix: self.export_terms_as(s)))
        # Valor inteiro | Contem na aba Termos; o padrao em Configuracoes > Comparacao dos termos (gravado)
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
            action.triggered.connect(lambda _checked=False, c=code: self.set_language(c))
            self.language_group.addAction(action)
            self.language_actions[code] = action

        # pesquisa da aba Data: Esta tabela | Todas as tabelas junto ao campo; o escopo inicial vem de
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

    def _create_central(self) -> None:
        self._create_data_grid()
        self._create_schema_page()
        self._create_sql_page()
        self.set_show_null(self.show_null_action.isChecked())

        self.tabs = QTabWidget()
        self.tabs.setTabBar(TabBar(TAB_HEIGHT))
        self.tabs.setDocumentMode(True)
        self.tabs.addTab(self._create_data_page(), "")
        self.tabs.addTab(self.schema_table, "")
        self._t(lambda text: self.tabs.setTabText(0, text), "tab.data")
        self._t(lambda text: self.tabs.setTabText(1, text), "tab.schema")
        self.tabs.addTab(self.sql_page, "SQL")
        self.tabs.addTab(self._create_terms_page(), "")
        self._t(lambda text: self.tabs.setTabText(3, text), "tab.terms")
        self.tabs.currentChanged.connect(lambda _index: self._update_run_actions())
        self._count_terms()  # "0 linhas de entrada" desde o inicio (revisao 29/11)
        # !T: On the tabs for the shortcut scope, on each view for its right-click menu
        copy_actions = [self.copy_action, self.copy_row_action, self.copy_row_header_action]
        self.tabs.addActions(copy_actions)
        # grade da aba Termos: os 3 copiar (sem a coluna Termo nas linhas), copiar os acertos e o relatorio
        self.terms_report_menu = QMenu(self)
        self._t(self.terms_report_menu.setTitle, "export.terms")
        self.terms_report_menu.addActions(self.export_terms_actions)  # tambem o Exportar... da aba (BRIEF 22)
        separator = QAction(self)
        separator.setSeparator(True)
        self.terms_table.setContextMenuPolicy(Qt.ContextMenuPolicy.ActionsContextMenu)
        self.terms_table.addActions([*copy_actions, self.copy_hits_action, separator,
                                     self.terms_report_menu.menuAction()])
        # menu da celula igual nas 4 versoes (Go): na aba Data primeiro os filtros por valor, depois copiar e as linhas
        # marcadas
        separators = [QAction(self) for _ in range(2)]
        for separator in separators:
            separator.setSeparator(True)
        self.data_table.addActions([self.filter_value_action, self.clear_filters_action, separators[0]])
        for view in (self.data_table, self.schema_table, self.sql_table):
            view.setContextMenuPolicy(Qt.ContextMenuPolicy.ActionsContextMenu)
            view.addActions(copy_actions)
        self.marked_menu = QMenu(self)  # "Exportar linhas marcadas >" (as acoes de Exportar > Linhas marcadas)
        self._t(self.marked_menu.setTitle, "mark.export")
        self.marked_menu.addActions(self.export_marked_actions)
        # Marcar, Exportar marcadas, Desmarcar todas: a ordem das outras 3 (revisao 30/11)
        self.data_table.addActions([separators[1], self.mark_action, self.marked_menu.menuAction(),
                                    self.unmark_all_action])
        for view in (self.data_table, self.sql_table):
            view.horizontalHeader().setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
            # !T: The slot must not hold the header itself: header wrapper <-> slot is a cycle only the GC sees, and
            # !T: after a gc.collect() the slot was gone (no menu) or freed (crash on right-click, 1.3.0)
            view.horizontalHeader().customContextMenuRequested.connect(
                lambda pos, v=view: self._popup_header_menu(v, pos)
            )

        self.empty_label = QLabel()
        self._t(self.empty_label.setText, "status.empty")
        self.empty_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.empty_label.setEnabled(False)  # texto esmaecido pela paleta do sistema

        self.stack = QStackedWidget()
        self.stack.setContentsMargins(0, 8, 0, 0)  # mockup v8: 8 px entre a barra de cima e as abas
        self.stack.addWidget(self.empty_label)
        self.stack.addWidget(self.tabs)
        self.setCentralWidget(self.stack)

    def _size_buttons(self) -> None:
        # BRIEF 22: os botoes da barra de cima e da Pesquisa Avancada com a mesma largura e altura: o maior texto nos 3
        # idiomas com 16 px de cada lado, nunca do tamanho do proprio texto; medido de novo quando a fonte muda
        # (changeEvent), a altura e a do mockup
        keys = {self.open_button: "button.open", self.export_button: "button.export",
                self.terms_clear_button: "terms.clear", self.terms_run_button: "terms.search_button",
                self.terms_prefs_button: "terms.preferences", self.terms_export_button: "button.export",
                self.terms_copy_rows_button: "terms.copy_rows", self.terms_save_button: "button.save",
                self.not_found_copy: "action.copy"}
        metrics = self.open_button.fontMetrics()
        width = max(metrics.horizontalAdvance(text.replace("&", "")) for key in keys.values()
                    for text in every_language(key)) + 32
        for button in keys:
            button.setFixedSize(width, CONTROL_HEIGHT)

    def changeEvent(self, event) -> None:  # noqa: N802 (Qt)
        super().changeEvent(event)
        # so com a janela montada (status_label e a ultima parte)
        built = hasattr(self, "status_label")
        # tema trocado (Configuracoes > Tema ou o do sistema): tudo acompanha, igual nas 4 versoes, na hora
        # !T: No deferral needed: palette(...) in a style sheet is read from the application palette (QRenderRule takes
        # !T: QGuiApplication::palette()), already the new one when the window gets its (posted) PaletteChange
        if built and event.type() in (QEvent.Type.PaletteChange, QEvent.Type.ApplicationPaletteChange):
            self._restyle()
        # fonte trocada: a largura dos botoes do mesmo tamanho vem dela
        # !T: Qt 6 font metrics are in logical pixels, so a screen (DPI) change alone keeps them; a font change does not
        if built and event.type() == QEvent.Type.FontChange:
            self._size_buttons()

    def _restyle(self) -> None:
        # !T: A widget style sheet keeps the palette it was polished with: with the windows11 style the table list
        # !T: stayed dark after Dark -> Light. Setting it again polishes it with the new palette
        self.table_list.setStyleSheet("")
        self.table_list.setStyleSheet(TABLES_STYLE)
        for button in self.centralWidget().findChildren(QPushButton):  # os em destaque da janela (emphasize)
            if button.property("main"):
                button.setStyleSheet("")
                button.setStyleSheet(MAIN_BUTTON_STYLE)
        # erro/aviso destacados na cor legivel no tema novo
        for label in (self.status_label, self.info_label, self.sql_info):
            level = label.property("alert")
            if level in ("error", "warning"):
                label.setStyleSheet(f"color: {self._alert_color(level)};")

    def resizeEvent(self, event) -> None:  # noqa: N802 (Qt)
        super().resizeEvent(event)
        self.log_dock.setMaximumHeight(max(self.log_view.minimumHeight() + 32, round(self.height() * 0.25)))

    def eventFilter(self, watched, event) -> bool:  # noqa: N802 (Qt)
        # !T: Checks the event type first: an exception here aborts the process, and the filter already runs while
        # !T: the window is still being built (status_label does not exist yet)
        # clique na mensagem da barra de status reexibe o log
        # caixa dos termos (BRIEF 21): Enter pesquisa; Ctrl+Enter quebra a linha (e nao dispara o atalho da janela)
        keys = (QEvent.Type.KeyPress, QEvent.Type.ShortcutOverride)
        if event.type() in keys and watched is getattr(self, "terms_edit", None):
            if event.key() in (Qt.Key.Key_Return, Qt.Key.Key_Enter):
                ctrl = bool(event.modifiers() & (Qt.KeyboardModifier.ControlModifier | Qt.KeyboardModifier.ShiftModifier))
                if event.type() == QEvent.Type.ShortcutOverride:
                    if ctrl:
                        event.accept()
                        return True
                    return False
                if ctrl:
                    self.terms_edit.insertPlainText("\n")
                else:
                    self.run_terms()
                return True
        if event.type() == QEvent.Type.MouseButtonRelease and watched is getattr(self, "status_label", None):
            if event.button() == Qt.MouseButton.LeftButton and self.log_dock.isHidden():
                self.set_log_visible(True)
        # !T: Text fields take drops of text only; a dragged file over them opens like a drop on the window
        drag = (QEvent.Type.DragEnter, QEvent.Type.DragMove, QEvent.Type.Drop)
        if event.type() in drag and self.dropped_file(event) is not None:
            if event.type() == QEvent.Type.Drop:
                self.dropEvent(event)
            else:
                event.acceptProposedAction()
            return True
        return super().eventFilter(watched, event)

    def _create_top_bar(self) -> None:
        # linha de cima igual nas 4 versoes (Zig): caminho do arquivo ocupando a linha (longo: mostra o fim) e
        # Abrir... (a caixa de escolher arquivo, = Ctrl+O) / Exportar... a direita; o caminho digitado abre com Enter
        # (BRIEF 14); arrastar um arquivo para a janela tambem abre
        self.path_edit = PathEdit()
        self._t(self.path_edit.setPlaceholderText, "path.hint")
        self._t(self.path_edit.setAccessibleName, "path.name")
        self.path_edit.setMinimumWidth(120)
        self.path_edit.setFixedHeight(CONTROL_HEIGHT)
        self.path_edit.returnPressed.connect(self.open_typed_path)
        self.open_button = QPushButton()
        self._t(self.open_button.setText, "button.open")
        self._t(self.open_button.setToolTip, "tip.open")
        self.open_button.clicked.connect(self.choose_database)

        # Exportar... abre o mesmo menu de Arquivo > Exportar, logo abaixo do botao. Lista fixa, igual nas 4 versoes;
        # o que nao se aplica fica desabilitado
        self.export_menu = QMenu(self)
        self._t(self.export_menu.setTitle, "menu.export")
        self.export_submenus: list[QMenu] = []
        for key, actions in (("export.table", self.export_table_actions), ("export.marked", self.export_marked_actions),
                             ("export.table_schema", self.export_table_schema_actions),
                             ("export.db_schema", self.export_db_schema_actions), ("", [self.export_all_csv_action]),
                             ("export.sql", self.export_sql_actions), ("", [self.export_search_action])):
            if not key:
                self.export_menu.addActions(actions)
                continue
            submenu = self.export_menu.addMenu("")
            self._t(submenu.setTitle, key)
            submenu.addActions(actions)
            self.export_submenus.append(submenu)
        self.export_menu.addMenu(self.terms_report_menu)
        self.export_submenus.append(self.terms_report_menu)
        self.export_button = QPushButton()
        self._t(self.export_button.setText, "button.export")
        self._t(self.export_button.setToolTip, "tip.export")
        self.export_button.clicked.connect(
            lambda: self.export_menu.popup(self.export_button.mapToGlobal(QPoint(0, self.export_button.height())))
        )

        bar = QWidget()
        bar.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        row = QHBoxLayout(bar)
        # a barra de 48 px centra esta linha (30 px) em qualquer estilo: o campo e os botoes ficam em y=40 (mockup v8)
        row.setContentsMargins(6, 1, 6, 0)
        row.addWidget(self.path_edit, 1)
        for button in (self.open_button, self.export_button):
            row.addWidget(button)
        self._size_buttons()
        self.top_bar = toolbar = QToolBar(self)
        self._t(toolbar.setWindowTitle, "toolbar.main")
        toolbar.setObjectName("mainToolbar")
        toolbar.setMovable(False)
        toolbar.setFloatable(False)
        toolbar.toggleViewAction().setVisible(False)  # a linha de cima nao some pelo menu de contexto
        toolbar.setFixedHeight(TOP_BAR_HEIGHT)
        toolbar.addWidget(bar)
        self.addToolBar(toolbar)

        # arquivo arrastado para a janela (ou para um campo de texto dela) abre como o Abrir
        self.setAcceptDrops(True)
        for edit in (self.path_edit, self.search_edit, self.table_filter, self.sql_edit.viewport()):
            edit.installEventFilter(self)

    @staticmethod
    def dropped_file(event) -> Path | None:
        """O arquivo local arrastado (um so), ou None."""
        urls = event.mimeData().urls() if event.mimeData() is not None else []
        if len(urls) == 1 and urls[0].isLocalFile():
            return Path(urls[0].toLocalFile())
        return None

    def dragEnterEvent(self, event) -> None:  # noqa: N802 (Qt)
        if self.dropped_file(event) is not None and self._job is None:  # exportando: nada abre
            event.acceptProposedAction()

    def dropEvent(self, event) -> None:  # noqa: N802 (Qt)
        path = self.dropped_file(event)
        if path is not None:
            event.acceptProposedAction()
            self.path_edit.setText(str(path))
            QTimer.singleShot(0, self.open_typed_path)  # !T: after the drag ends: the open may ask (Access SQLite)

    def _create_menus(self) -> None:
        # arvore igual nas 4 versoes (todo botao tem menu); None = separador
        menu_bar = self.menuBar()
        self.menu_style = MenuBarStyle(MENU_HEIGHT)  # !T: setStyle does not take ownership: kept on the window
        self.menu_style.setParent(self)
        menu_bar.setStyle(self.menu_style)
        menu_bar.setFixedHeight(MENU_HEIGHT)
        file_menu = menu_bar.addMenu("")
        self._t(file_menu.setTitle, "menu.file")
        for item in (self.open_action, self.open_typed_action, self.reload_action, None, self.save_action,
                     self.save_as_action, self.export_menu, None, self.close_db_action, None, self.quit_action):
            self._add_item(file_menu, item)
        # !T: Also on the window: Ctrl+Q still works while a job disables the menu bar (closeEvent asks first)
        self.addAction(self.quit_action)

        edit_menu = menu_bar.addMenu("")
        self._t(edit_menu.setTitle, "menu.edit")
        for item in (self.copy_action, self.copy_row_action, self.copy_row_header_action, self.copy_log_action, None,
                     self.find_action, self.filter_value_action, self.clear_filters_action, None, self.mark_action,
                     self.unmark_all_action):
            self._add_item(edit_menu, item)

        # Exibir > Linhas: as mesmas 100 / 500 / 1000 da aba Dados
        self.rows_group = QActionGroup(self)
        self.rows_actions: list[QAction] = []
        for index, limit in enumerate(ROW_LIMITS):
            action = QAction(str(limit), self, checkable=True)
            action.triggered.connect(lambda _checked=False, i=index: self.limit_combo.setCurrentIndex(i))
            self.rows_group.addAction(action)
            self.rows_actions.append(action)
        self.rows_actions[self.limit_combo.currentIndex()].setChecked(True)
        self.limit_combo.currentIndexChanged.connect(lambda index: self.rows_actions[index].setChecked(True))
        view_menu = menu_bar.addMenu("")
        self._t(view_menu.setTitle, "menu.view")
        rows_menu, scope_menu = QMenu(self), QMenu(self)
        self._t(rows_menu.setTitle, "rows.label")
        rows_menu.addActions(self.rows_actions)
        self._t(scope_menu.setTitle, "scope.name")
        scope_menu.addActions(list(self.scope_actions.values()))
        for item in (self.data_tab_action, self.schema_tab_action, self.sql_tab_action, self.terms_tab_action, None,
                     rows_menu, self.columns_action, scope_menu, self.only_marked_action, self.tables_action,
                     self.favorite_action, None,
                     self.run_sql_action, self.run_terms_action, None, self.log_action):
            self._add_item(view_menu, item)

        self.settings_menu = menu_bar.addMenu("")
        self._t(self.settings_menu.setTitle, "menu.settings")
        for key, actions in (("menu.theme", self.theme_actions), ("menu.language", self.language_actions),
                             ("menu.search_scope", self.default_scope_actions),
                             ("menu.terms_match", self.default_match_actions)):
            submenu = self.settings_menu.addMenu("")
            self._t(submenu.setTitle, key)
            submenu.addActions(list(actions.values()))
        self.settings_menu.addAction(self.show_null_action)
        self.settings_menu.addSeparator()
        self._t(self.settings_menu.addAction("", self.show_preferences).setText, "menu.preferences")

        help_menu = menu_bar.addMenu("")
        self._t(help_menu.setTitle, "menu.help")
        self._t(help_menu.addAction("", self.show_about).setText, "menu.about")

    @staticmethod
    def _add_item(menu: QMenu, item: QAction | QMenu | None) -> None:
        if item is None:
            menu.addSeparator()
        elif isinstance(item, QMenu):
            menu.addMenu(item)
        else:
            menu.addAction(item)

    def show_about(self) -> None:
        # !T: open() instead of exec(): no nested event loop, so tests and UI Automation do not block
        box = AboutDialog(self)
        box.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose)
        box.open()

    def retranslate(self) -> None:
        """Textos da tela no idioma atual (as mensagens ja mostradas na barra e no Log ficam como estao)."""
        for apply, key, plain in self._texts:
            text = tr(key)
            apply(text.replace("&", "") if plain else text)
        self._fit_search_minimum()  # a dica tem outro tamanho
        self._show_counts()  # separador de milhar do idioma
        if self.loaded_schema:
            self._show_schema()
            self._fit_columns(self.schema_table)
        self._refresh_filter_bar()
        self._show_reader()
        self._apply_search()
        self._count_terms()
        self._show_terms_summary()
        self._show_term_table(self._term_table())  # coluna Termo e "mostrando X de Y" no idioma novo
        if self.manager is not None and not self.table_list.topLevelItemCount():
            self._set_message(self.info_label, tr("status.no_tables"), log=False)
        if self.data_stack.currentWidget() is self.found_list and self._found_summary is not None:
            count, search = self._found_summary
            self._set_message(self.info_label, counted("status.found", count, search=search), log=False)

    # ------------------------------------------------------------- helpers

    def _run(
        self,
        request_id: int,
        task: Callable[[Callable[[int, int, str], None]], object],
        on_success: Callable[[int, object], None],
        on_error: Callable[[int, str], None],
        on_progress: Callable[[int, int, str], None] | None = None,
    ) -> None:
        worker = DatabaseWorker(request_id, task)
        worker.signals.success.connect(on_success)
        worker.signals.error.connect(on_error)
        if on_progress is not None:
            worker.signals.progress.connect(on_progress)
        worker.signals.finished.connect(self._on_worker_finished)
        self._busy += 1
        self.progress.show()
        self.thread_pool.start(worker)

    def _on_worker_finished(self) -> None:
        self._busy -= 1
        if self._busy == 0:
            self.progress.hide()

    # ------------------------------------------- fechar e sair: SQLite convertido do Access

    def exit_box(self, source: Path) -> ChoiceBox:
        """A pergunta ao sair com o SQLite convertido nao salvo (sem abrir): Salvar a esquerda; Voltar e Sair a
        direita. Esc e o X da caixa: Voltar."""
        return ChoiceBox(tr("converted.title"), tr("exit.text", name=source.name), {SAVE: tr("button.save")},
                         {BACK: tr("button.back"), EXIT: tr("button.exit")}, SAVE, BACK, self,
                         every_language("button.save") + every_language("button.back") + every_language("button.exit"))

    def ask_exit(self, source: Path) -> str:
        box = self.exit_box(source)
        box.exec()
        return box.choice

    def export_running_box(self, name: str) -> ChoiceBox:
        """A pergunta ao sair com uma exportacao em andamento (sem abrir): Voltar ou Sair (cancela a exportacao)."""
        return ChoiceBox(tr("export.run_title"), tr("export.run_text", name=name), {},
                         {BACK: tr("button.back"), EXIT: tr("button.exit")}, BACK, BACK, self,
                         every_language("button.back") + every_language("button.exit"))

    def ask_export_running(self, name: str) -> str:
        box = self.export_running_box(name)
        box.exec()
        return box.choice

    def closeEvent(self, event) -> None:  # noqa: N802 (Qt)
        # sair do programa (X, Arquivo > Sair, Ctrl+Q, Alt+F4). Antes de tudo, a exportacao em andamento: Sair
        # cancela (o arquivo parcial e apagado); a pesquisa de termos em andamento e cancelada sem perguntar
        if self._job is not None:
            cancel, exporting = self._job
            if exporting and self.ask_export_running(exporting) != EXIT:
                event.ignore()
                return
            # !T: No wait here: release_database() below interrupts the query still running (a long table would
            # !T: freeze the window until it ended) and the cancelled export removes its temporary file
            cancel.set()
        # so com Access convertido e nao salvo: Salvar abre a caixa de salvar (cancelada, a pergunta volta) e o
        # programa fecha depois de gravar; Sair apaga o temporario
        while self.unsaved_conversion() and self.current_db_path is not None:
            choice = self.ask_exit(self.current_db_path)
            if choice == EXIT:
                break
            if choice == BACK or self.save_database(then=self.close):
                event.ignore()
                return
        self.release_database()
        # sobra da sessao (conversao ainda em andamento) some quando as threads terminam
        self.thread_pool.waitForDone()
        if self.session is not None:
            self.session.close()
        super().closeEvent(event)
