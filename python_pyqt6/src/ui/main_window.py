# Janela principal: a montagem (init_ui, abas, largura dos botoes) e a ligacao dos eventos da janela; cada dominio fica
# no seu modulo de ui/ (actions, menus, top_bar, exit_flow, sidebar, data_tab, data_marks, data_filters, schema_tab,
# sql_tab, terms_tab, preferences, exporting, database, grids, log_panel), herdado aqui
# !T: QMainWindow with toolbar + table sidebar + data/schema/SQL views; database work runs on QThreadPool.
# !T: Every visible text comes from the language catalog (shared.i18n.tr)

import threading
from pathlib import Path
from typing import Any, Callable

from PyQt6.QtCore import QEvent, Qt, QThreadPool, QTimer
from PyQt6.QtGui import QAction, QGuiApplication, QIcon
from PyQt6.QtWidgets import QLabel, QLineEdit, QMainWindow, QPushButton, QStackedWidget, QStyle, QTabWidget, QWidget

from backend import temp_store
from backend.db_manager import DBManager
from shared.about import app_title
from shared.bundle import resource
from shared.i18n import counted, tr
from ui import theme
from ui.actions import Actions
from ui.data_filters import DataFilters
from ui.data_marks import DataMarks
from ui.data_tab import DataTab
from ui.database import DatabaseFile
from ui.dialogs import MAIN_BUTTON_STYLE
from ui.exit_flow import ExitFlow
from ui.exporting import Exporting
from ui.grids import Grids
from ui.log_panel import LogPanel
from ui.menus import Menus
from ui.preferences import SettingsMenu, app_settings
from ui.schema_tab import SchemaTab
from ui.sidebar import TABLES_STYLE, Sidebar
from ui.sql_tab import SqlTab
from ui.terms_tab import TermsTab
from ui.top_bar import CONTROL_HEIGHT, TAB_HEIGHT, TopBar, bar_width
from ui.widgets import GRID_SUBMENU_WIDTH, MENU_WIDTH, SUBMENU_WIDTH, Menu, TabBar, selectable
from ui.worker import DatabaseWorker

SEARCH_DELAY_MS = 300


class MainWindow(Actions, Menus, TopBar, ExitFlow, DatabaseFile, DataTab, DataMarks, DataFilters, Exporting,
                 SettingsMenu, TermsTab, SqlTab, SchemaTab, Grids, Sidebar, LogPanel, QMainWindow):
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
        self.loaded_manager: DBManager | None = None  # o banco das linhas da grade (o anterior durante um F5)
        # a tabela da grade com os filtros, ocultas, ordem, "So as marcadas" e pagina que o clique em outra tirou: a
        # outra que falha devolve tudo, como o Zig, que nada muda ate a tabela chegar (revisao 16/12)
        self.left_view: tuple[str, list[tuple[str, Any]], set[str], tuple[str, bool] | None, bool, int] | None = None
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
        self.loaded_sort: tuple[str, bool] | None = None  # ordem usada na consulta da tabela carregada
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
        self.terms_shown = ""  # a tabela dela na grade (Linhas refaz a mesma com as ocultas e larguras)
        # a lista pediu outra tabela que a da grade: a que vier comeca de novo (A, B e A antes de B chegar), como o Zig
        self.terms_left = False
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
        # dono 09/12: toda espera (barra; tabela e pagina: "Carregando {loading_name}") so depois de 1 s, nas 4
        self.busy_timer = QTimer(self, singleShot=True, interval=1000, timeout=self._show_busy)
        self.loading_name, self.terms_loading, self.fit_widths = "", "", True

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
        self.resize(1264, 761)  # a janela de 1280x800 com a moldura do Windows (16x39), a do Go; igual nas 4

        self._create_actions()
        self._create_central()
        self._create_sidebar()
        self._create_log()
        self._create_top_bar()
        self._create_menus()
        self._create_status_bar()
        self._update_export_actions()
        selectable(*(label for label in self.findChildren(QLabel) if label is not self.status_label))  # o clique reabre o Log

        # Ordem do Tab: filtro de tabelas, lista, busca, dados
        QWidget.setTabOrder(self.table_filter, self.table_list)
        QWidget.setTabOrder(self.table_list, self.search_edit)
        QWidget.setTabOrder(self.search_edit, self.back_button)  # a seta de voltar a lista (pedido 100), quando aparece
        QWidget.setTabOrder(self.back_button, self.data_table.horizontalHeader())  # o titulo (Enter ordena), depois as celulas
        QWidget.setTabOrder(self.data_table.horizontalHeader(), self.data_table)

    def _t(self, apply: Callable[[str], object], key: str, plain: bool = False) -> None:
        """Texto fixo da tela pelo catalogo (plain: sem o & do atalho), lembrado para o idioma trocar na hora."""
        self._texts.append((apply, key, plain))
        text = tr(key)
        apply(text.replace("&", "") if plain else text)

    def _create_central(self) -> None:
        self._create_data_grid()
        self._create_schema_page()
        self._create_sql_page()
        self.set_show_null(self.show_null_action.isChecked())

        self.tabs = QTabWidget()
        self.tabs.setTabBar(TabBar(TAB_HEIGHT))
        self.tabs.setDocumentMode(True)
        self.tabs.tabBar().setDrawBase(False)  # 1.5.3: a caixa fraca do windows11 em volta das abas (TabBar faz a linha)
        self.tabs.addTab(self._create_data_page(), "")
        self.tabs.addTab(self.schema_table, "")
        self._t(lambda text: self.tabs.setTabText(0, text), "tab.data")
        self._t(lambda text: self.tabs.setTabText(1, text), "tab.schema")
        self.tabs.addTab(self.sql_page, "SQL")
        self.tabs.addTab(self._create_terms_page(), "")
        self._t(lambda text: self.tabs.setTabText(3, text), "tab.terms")
        self.tabs.currentChanged.connect(lambda _index: (self._update_run_actions(), self.show_hidden_count()))
        self._count_terms()  # "0 linhas de entrada" desde o inicio (revisao 29/11)
        # !T: On the tabs for the shortcut scope, on each view for its right-click menu
        copy_actions = [self.copy_action, self.copy_row_action, self.copy_row_header_action]
        self.tabs.addActions(copy_actions)
        # grade da aba Termos: os 3 copiar (sem a coluna Termo nas linhas), copiar os acertos e o relatorio
        # o submenu de Exportar >, o do Exportar... da aba (BRIEF 22) e o do menu da celula, com a largura do Tauri de cada
        self.terms_report_menu, self.terms_button_menu, self.terms_cell_menu = (Menu(self, w) for w in (SUBMENU_WIDTH, MENU_WIDTH, GRID_SUBMENU_WIDTH))
        for menu in (self.terms_report_menu, self.terms_button_menu, self.terms_cell_menu):
            self._t(menu.setTitle, "export.terms")
            menu.addActions(self.export_terms_actions)
        # menu da celula igual nas 4 versoes (Go): na aba Data primeiro os filtros por valor, depois copiar e as linhas
        # marcadas; na Pesquisa Avancada, copiar, marcar/desmarcar proprias e o relatorio por ultimo
        separators = [QAction(self) for _ in range(4)]
        for separator in separators:
            separator.setSeparator(True)
        self.terms_table.addActions([*copy_actions, self.copy_hits_action, separators[2], self.terms_mark_action,
                                     self.terms_unmark_all_action, separators[3], self.terms_cell_menu.menuAction()])
        self.data_table.addActions([self.filter_value_action, self.clear_filters_action, separators[0]])
        for view in (self.data_table, self.schema_table, self.sql_table):
            view.addActions(copy_actions)
        for view in (self.data_table, self.schema_table, self.sql_table, self.terms_table):
            view.installEventFilter(self)
            view.viewport().installEventFilter(self.fit_watch)  # Ajustar a janela (data_tab)
            view.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)  # o menu da celula: _popup_cell_menu
            view.customContextMenuRequested.connect(self._popup_cell_menu)
        self.marked_menu = Menu(self, GRID_SUBMENU_WIDTH)  # "Exportar linhas marcadas >" (de Exportar > Linhas marcadas)
        self._t(self.marked_menu.setTitle, "mark.export")
        self.marked_menu.addActions(self.export_marked_actions)
        # Marcar, Exportar marcadas, Desmarcar todas: a ordem das outras 3 (revisao 30/11)
        self.data_table.addActions([separators[1], self.mark_action, self.marked_menu.menuAction(), self.unmark_all_action])
        # dono 14/12: o menu do cabecalho em toda grade, nas 4; a barra de baixo conta as ocultas da grade na tela (a
        # grade nova de outra tabela ou resultado mostra todas)
        for view in (self.data_table, self.schema_table, self.sql_table, self.terms_table):
            view.horizontalHeader().setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
            # !T: The slot must not hold the header itself: header wrapper <-> slot is a cycle only the GC sees, and
            # !T: after a gc.collect() the slot was gone (no menu) or freed (crash on right-click, 1.3.0)
            view.horizontalHeader().customContextMenuRequested.connect(lambda pos, v=view: self._popup_header_menu(v, pos))
            view.model().modelReset.connect(lambda v=view: self._grid_reset(v))

        self.empty_label = QLabel()
        self._t(self.empty_label.setText, "status.empty")
        self.empty_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.empty_label.setEnabled(False)  # texto esmaecido pela paleta do sistema

        self.stack = QStackedWidget()
        # dono 10/12: 4 px entre a barra de cima e as abas; 1.5.3: as 4 abas a 16 px da lista (os 2 dela + o separador do
        # dock: 6 px no Fusion, 4 no windows11) e a SIDE da borda, como Go, Rust e Zig; as paginas sem margem dos lados
        separator = self.style().pixelMetric(QStyle.PixelMetric.PM_DockWidgetSeparatorExtent, None, self)
        self.stack.setContentsMargins(theme.SIDE - 2 - separator, theme.TIGHT, theme.SIDE, 0)
        self.stack.addWidget(self.empty_label)
        self.stack.addWidget(self.tabs)
        self.setCentralWidget(self.stack)

    def _size_buttons(self) -> None:
        # BRIEF 22: os botoes da barra de cima e da Pesquisa Avancada com a mesma largura e altura: o maior texto nos 3
        # idiomas com 16 px de cada lado, nunca do tamanho do proprio texto; medido de novo quando a fonte muda
        # (changeEvent), a altura e a do mockup
        # (os textos em BAR_KEYS; os botoes de dialogo nunca ficam mais estreitos que estes)
        width = bar_width(self.open_button.fontMetrics())
        for button in (self.open_button, self.export_button, self.terms_clear_button, self.terms_back_button,
                       self.terms_run_button, self.terms_prefs_button, self.terms_export_button,
                       self.terms_copy_rows_button, self.terms_save_button, self.not_found_copy):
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
        self.fit_tables_to_window()  # a lista de tabelas volta para dentro dos limites dela (sidebar.py, as 4)

    def eventFilter(self, watched, event) -> bool:  # noqa: N802 (Qt)
        # !T: Checks the event type first: an exception here aborts the process, and the filter already runs while
        # !T: the window is still being built (status_label does not exist yet)
        # clique na mensagem da barra de status reexibe o log
        # caixa dos termos (BRIEF 21): Enter pesquisa; Ctrl+Enter quebra a linha. No caminho, na busca e no filtro (os
        # QLineEdit daqui) o Ctrl+Enter nao faz o Enter: ele so vale na caixa do SQL (dono 10/12)
        self.style_new_menu(event)
        if event.type() == QEvent.Type.KeyPress and event.key() in (Qt.Key.Key_Return, Qt.Key.Key_Enter):
            ctrl = bool(event.modifiers() & (Qt.KeyboardModifier.ControlModifier | Qt.KeyboardModifier.ShiftModifier))
            if watched is getattr(self, "terms_edit", None):
                if ctrl:
                    self.terms_edit.insertPlainText("\n")
                else:
                    self.run_terms()
                return True
            if isinstance(watched, QLineEdit) and event.modifiers() & Qt.KeyboardModifier.ControlModifier:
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

    def _run(self, request_id: int, task: Callable[[Callable[[int, int, str], None]], object],
             on_success: Callable[[int, object], None], on_error: Callable[[int, str], None],
             on_progress: Callable[[int, int, str], None] | None = None) -> None:
        worker = DatabaseWorker(request_id, task)
        worker.signals.success.connect(on_success)
        worker.signals.error.connect(on_error)
        if on_progress is not None:
            worker.signals.progress.connect(on_progress)
        worker.signals.finished.connect(self._on_worker_finished)
        self._busy += 1
        self.busy_timer.start() if on_progress is None else self.progress.show()  # dono 09/12: abrir e exportar na hora
        self.thread_pool.start(worker)

    def _on_worker_finished(self) -> None:
        self._busy -= 1
        if self._busy == 0:
            self.busy_timer.stop()
            self.progress.hide()
