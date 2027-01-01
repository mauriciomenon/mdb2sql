# Barra de cima da janela principal: o caminho do arquivo, Abrir... e Exportar..., as medidas da faixa de cima e o
# arquivo arrastado para a janela
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

from pathlib import Path
from typing import Iterable

from PyQt6.QtCore import QPoint, QTimer
from PyQt6.QtGui import QFontMetrics
from PyQt6.QtWidgets import QHBoxLayout, QMenu, QPushButton, QSizePolicy, QToolBar, QWidget

from shared.i18n import every_language
from ui import theme
from ui.widgets import SUBMENU_WIDTH, Menu, PathEdit

# faixa de cima do mockup v8 (y a partir do topo da area interna): menu 0-30 com a linha (do estilo, no topo da barra
# de cima); barra de cima 30-78, com o campo do caminho e os botoes de 29 px em y=40; abas de 33 px em y=86
MENU_HEIGHT = 30
TOP_BAR_HEIGHT = 48
CONTROL_HEIGHT = 29  # campo do caminho e todos os botoes da barra de cima e da Pesquisa Avancada
TAB_HEIGHT = 33
# textos dos 9 botoes da barra de cima e da Pesquisa Avancada (Abrir..., Exportar..., Limpar, Pesquisar,
# Preferencias..., Exportar..., Copiar Dados, Salvar, Copiar): a largura comum deles vem do maior
BAR_KEYS = ("button.open", "button.export", "terms.clear", "button.back", "terms.search_button", "terms.preferences",
            "terms.copy_rows", "button.save", "action.copy", "button.templates", "button.run")


def button_width(metrics: QFontMetrics, texts: Iterable[str]) -> int:
    """O maior dos textos com 16 px de cada lado (o & do atalho nao conta)."""
    return max(metrics.horizontalAdvance(text.replace("&", "")) for text in texts) + 32


def bar_width(metrics: QFontMetrics) -> int:
    """A largura comum dos botoes da barra de cima e da Pesquisa Avancada: o maior texto deles nos 3 idiomas."""
    return button_width(metrics, (text for key in BAR_KEYS for text in every_language(key)))


class TopBar:
    """Barra de cima (caminho, Abrir..., Exportar...) e arrastar e soltar."""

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
        self.path_edit.textChanged.connect(self._update_open_typed)
        self._update_open_typed()  # o campo comeca vazio
        self.open_button = QPushButton()
        self._t(self.open_button.setText, "button.open")
        self._t(self.open_button.setToolTip, "tip.open")
        self.open_button.clicked.connect(self.choose_database)

        # Exportar... abre o mesmo menu de Arquivo > Exportar, logo abaixo do botao. Lista fixa, igual nas 4 versoes;
        # o que nao se aplica fica desabilitado
        self.export_menu = Menu(self)
        self._t(self.export_menu.setTitle, "menu.export")
        self.export_submenus: list[QMenu] = []
        for key, actions in (("export.table", self.export_table_actions), ("export.marked", self.export_marked_actions),
                             ("export.table_schema", self.export_table_schema_actions),
                             ("export.db_schema", self.export_db_schema_actions), ("", [self.export_all_csv_action]),
                             ("export.sql", self.export_sql_actions), ("", [self.export_search_action]),
                             ("export.terms", self.export_terms_actions), ("", None),
                             ("export.database", self.export_database_actions)):
            if actions is None:
                self.export_menu.addSeparator()
                continue
            if not key:
                self.export_menu.addActions(actions)
                continue
            submenu = Menu(self, SUBMENU_WIDTH)
            self.export_menu.addMenu(submenu)
            self._t(submenu.setTitle, key)
            submenu.addActions(actions)
            self.export_submenus.append(submenu)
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
        row.setContentsMargins(theme.SIDE, 1, theme.SIDE, 0)  # a barra sem margem propria (theme.SHEET, QToolBar)
        row.setSpacing(theme.BUTTON_GAP)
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
        if self.dropped_file(event) is not None and self._job is None and self._opening is None:  # ocupado: nada abre
            event.acceptProposedAction()

    def dropEvent(self, event) -> None:  # noqa: N802 (Qt)
        path = self.dropped_file(event)
        if path is not None:
            event.acceptProposedAction()
            self.path_edit.setText(str(path))
            QTimer.singleShot(0, self.open_typed_path)  # !T: after the drag ends: the open may ask (Access SQLite)
