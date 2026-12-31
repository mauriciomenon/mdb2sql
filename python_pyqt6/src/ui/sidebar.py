# Lateral da janela principal: filtro e lista de tabelas (Tabela | Linhas), favoritas, a contagem de linhas depois de
# abrir e a largura do painel
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

from PyQt6.QtCore import Qt
from PyQt6.QtWidgets import QDockWidget, QHeaderView, QLineEdit, QMenu, QStyle, QTreeWidget, QTreeWidgetItem, QVBoxLayout, QWidget

from backend.db_manager import DBManager
from shared.i18n import counted, num, tr
from ui import theme
from ui.table_model import has_words, search_words
from ui.widgets import COPY_MENU_WIDTH, Menu, SelectionTextDelegate

# lista de tabelas: linha selecionada com o destaque da paleta (claro e escuro)
TABLES_STYLE ="QTreeView::item:selected { background: palette(highlight); color: palette(highlighted-text); }"

# Lista de tabelas da esquerda, a mesma regra nas 4 (dono 14/12): ao abrir o arquivo, a largura do nome mais longo e da
# coluna Linhas, entre TABLES_LIST_MIN px e TABLES_LIST_MAX da janela; a janela redimensionada volta a lista para dentro
# desses limites; o arraste da borda vai de TABLES_DRAG_MIN px a TABLES_DRAG_MAX da janela e vale ate abrir outro
# arquivo (nada gravado). Nome maior rola de lado, inteiro. A lista e a caixa Tabela | Linhas, sem as margens do painel.
TABLES_LIST_MIN, TABLES_LIST_MAX, TABLES_DRAG_MIN, TABLES_DRAG_MAX = 262, 0.35, 160, 0.5
TABLES_ROWS_SAMPLE = "0.000.000"  # a coluna Linhas guarda uma contagem de 7 digitos antes das contagens (as 4)


def tables_list_width(needed: float, win: int) -> int:
    return round(min(max(TABLES_LIST_MIN, needed), max(TABLES_LIST_MIN, win * TABLES_LIST_MAX)))


def tables_drag_width(width: float, win: int) -> int:  # numa janela estreita a metade nunca fica abaixo de LIST_MIN
    return round(min(max(TABLES_DRAG_MIN, width), max(TABLES_LIST_MIN, win * TABLES_DRAG_MAX)))


class TableList(QTreeWidget):
    """Tabela | Linhas como Go, Rust e Zig (1.5.3): Linhas na largura da contagem e o nome com o resto ate a borda; nome
    mais longo que o painel: a coluna na largura dele e rolagem horizontal (o nome nunca e cortado)."""

    def updateGeometries(self) -> None:  # noqa: N802 (Qt)
        header = self.header()
        width = max(self.sizeHintForColumn(0), self.viewport().width() - header.sectionSize(1))
        if header.sectionSize(0) != width:
            header.resizeSection(0, width)
        super().updateGeometries()


class Sidebar:
    """Painel de tabelas (lateral esquerda)."""

    def _create_sidebar(self) -> None:
        self.table_filter = QLineEdit()
        self.table_filter.setClearButtonEnabled(True)
        self._t(self.table_filter.setToolTip, "tip.words")
        self.table_filter.textChanged.connect(lambda _text: self.table_filter_timer.start())
        self.table_filter.returnPressed.connect(self._filter_tables_now)  # Enter: na hora, sem os 300 ms

        # lista de tabelas com a contagem de linhas ao lado (igual nas 4 versoes, como o Zig): Tabela | Linhas
        self.table_list = TableList()
        self._t(self.table_list.setAccessibleName, "tables.title")
        self.table_list.setColumnCount(2)
        self._t(lambda text: self.table_list.headerItem().setText(0, text), "tables.column_table")
        self._t(lambda text: self.table_list.headerItem().setText(1, text), "tables.column_rows")
        # os titulos descrevem a lista para o leitor de tela (Table Rows), como o aria-describedby do Go e do Rust
        self._t(lambda text: self.table_list.setAccessibleDescription(f"{text} {tr('tables.column_rows')}"), "tables.column_table")
        self.table_list.header().setFixedHeight(theme.HEADER_H)
        self.table_list.headerItem().setTextAlignment(1, Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter)  # como os numeros
        self.table_list.setRootIsDecorated(False)
        self.table_list.setAlternatingRowColors(True)  # listras como a grade e as outras 3 (revisao 07/12)
        self.table_list.setUniformRowHeights(True)
        self.table_list.setItemDelegate(SelectionTextDelegate(self.table_list))  # linha da altura da grade (10/12)
        self.table_list.setAllColumnsShowFocus(True)
        # selecao como faixa de destaque comum na linha inteira (o estilo windows11 desenha um cinza quase igual ao
        # fundo); cores da paleta: vale para claro e escuro
        self.table_list.setStyleSheet(TABLES_STYLE)
        header = self.table_list.header()
        header.setSectionsMovable(False)
        # Linhas na largura da contagem; o nome com o resto ate a borda (TableList; a faixa da selecao na linha inteira)
        # !T: Not stretchLastSection: that last section never went below 100 px, wider than the counts, which made
        # !T: a horizontal scroll and cut the Rows column with long table names
        header.setStretchLastSection(False)
        header.setMinimumSectionSize(16)
        header.setSectionResizeMode(0, QHeaderView.ResizeMode.Fixed)
        header.setSectionResizeMode(1, QHeaderView.ResizeMode.ResizeToContents)
        # nome de tabela nunca vira "...": o painel cresce ate o nome mais longo (limite: rolagem horizontal)
        self.table_list.setTextElideMode(Qt.TextElideMode.ElideNone)
        self.table_list.setHorizontalScrollMode(QTreeWidget.ScrollMode.ScrollPerPixel)
        # !T: Signal emitido quando usuario seleciona outra tabela
        self.table_list.currentItemChanged.connect(
            lambda current, _previous: self.on_table_selected(self._table_of(current) if current is not None else "")
        )
        self.table_list.itemSelectionChanged.connect(self._sync_current_table)
        self.table_list.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.table_list.customContextMenuRequested.connect(self._popup_tables_menu)

        panel = QWidget()
        layout = QVBoxLayout(panel)
        # 1.5.3: 2 px a direita: a lista fica a 16 px do conteudo, como Go, Rust e Zig; embaixo: a lista termina na linha
        # de baixo da aba, a TIGHT da caixa da barra; em cima (padronizar 16/12) AREA_GAP da linha da barra de cima, como Rust
        layout.setContentsMargins(theme.SIDE, theme.AREA_GAP, 2, 0)  # + o separador do dock + a margem da esquerda das abas = 16
        layout.addWidget(self.table_filter)
        layout.addWidget(self.table_list)

        self._show_filter_hint()
        self.tables_dock = QDockWidget(self)
        self._t(self.tables_dock.setWindowTitle, "tables.title")
        # sem a faixa do titulo "Tabelas" em cima do filtro, como nas outras 3 (o nome fica para a acessibilidade)
        self.tables_dock.setTitleBarWidget(QWidget())
        self.tables_dock.titleBarWidget().setMaximumHeight(0)
        self.tables_dock.setObjectName("tablesDock")
        # o painel de tabelas nao fecha (igual nas 4 versoes: sem o X)
        self.tables_dock.setFeatures(QDockWidget.DockWidgetFeature.NoDockWidgetFeatures)
        self.tables_dock.setWidget(panel)
        self.addDockWidget(Qt.DockWidgetArea.LeftDockWidgetArea, self.tables_dock)
        self.resizeDocks([self.tables_dock], [260], Qt.Orientation.Horizontal)

    def _sync_current_table(self) -> None:
        # !T: UI Automation / screen readers select an item without making it current; follow the selection
        items = self.table_list.selectedItems()
        if items and items[0] is not self.table_list.currentItem():
            self.table_list.setCurrentItem(items[0])

    def _focus_tables(self) -> None:
        self.tables_dock.show()
        self.table_list.setFocus()

    def _filter_tables_now(self) -> None:
        self.table_filter_timer.stop()
        self._filter_tables(self.table_filter.text())

    def _filter_tables(self, text: str) -> None:
        words = search_words(text)
        for row in range(self.table_list.topLevelItemCount()):
            item = self.table_list.topLevelItem(row)
            item.setHidden(not has_words(self._table_of(item), words))  # o nome, sem a estrela da favorita

    @staticmethod
    def _table_of(item: QTreeWidgetItem) -> str:
        """O nome da tabela de um item da lista (o texto mostrado leva "★ " nas favoritas)."""
        return item.data(0, Qt.ItemDataRole.UserRole)

    def _table_item(self, name: str | None) -> QTreeWidgetItem | None:
        for row in range(self.table_list.topLevelItemCount()):
            item = self.table_list.topLevelItem(row)
            if self._table_of(item) == name:
                return item
        return None

    def table_names(self) -> list[str]:
        """Nomes da lista de tabelas, na ordem (as favoritas primeiro)."""
        return [self._table_of(self.table_list.topLevelItem(row)) for row in range(self.table_list.topLevelItemCount())]

    def _fill_tables(self, tables: list[str], counts: dict[str, int | None]) -> None:
        # Tabela | Linhas (numero a direita, com o separador de milhar do idioma; vazio se nao deu para contar);
        # favoritas primeiro, em ordem alfabetica (minusculas, codigo a codigo, como o toLowerCase do Go e do Rust; o
        # casefold trocava o ß por ss), com "★ " antes do nome; as demais na ordem do arquivo
        self.table_order, self.table_counts = list(tables), counts
        favorites = sorted((name for name in tables if name in self.favorites), key=str.lower)
        items = []
        for name in favorites + [name for name in tables if name not in self.favorites]:
            count = counts.get(name)
            item = QTreeWidgetItem([f"★ {name}" if name in self.favorites else name, num(count) if count is not None else ""])
            item.setData(0, Qt.ItemDataRole.UserRole, name)
            item.setToolTip(0, name)  # nome inteiro tambem na dica
            item.setTextAlignment(1, Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter)
            items.append(item)
        self.table_list.blockSignals(True)
        self.table_list.clear()
        self.table_list.addTopLevelItems(items)
        self.table_list.blockSignals(False)
        self._show_filter_hint()

    def toggle_favorite(self, name: str | None = None) -> None:
        """Favoritar ou desfavoritar a tabela `name` (sem ela, a tabela atual). Guardadas pelo nome, so na memoria:
        fechar, abrir outro arquivo e F5 mantem; nome que nao existe no arquivo aberto nao aparece."""
        name = name or (self.loaded_table[0] if self.loaded_table else None)
        if not name or self.manager is None:
            return
        self.favorites ^= {name}
        current = self.table_list.currentItem()
        current_name = self._table_of(current) if current is not None else None
        self._fill_tables(self.table_order, self.table_counts)
        self._filter_tables(self.table_filter.text())
        item = self._table_item(current_name)
        if item is not None:  # a mesma tabela continua a atual, sem recarregar
            self.table_list.blockSignals(True)
            self.table_list.setCurrentItem(item)
            self.table_list.blockSignals(False)

    def _popup_tables_menu(self, pos) -> None:
        # clique direito numa tabela da lista: Favoritar / Desfavoritar
        item = self.table_list.itemAt(pos)
        if item is None:
            return
        self.tables_menu(self._table_of(item)).popup(self.table_list.viewport().mapToGlobal(pos))

    def tables_menu(self, name: str) -> QMenu:
        menu = Menu(self, COPY_MENU_WIDTH)
        menu.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose)
        key = "fav.remove" if name in self.favorites else "fav.add"
        menu.addAction(tr(key), lambda: self.toggle_favorite(name))
        return menu

    def tables_panel_width(self, tables: list[str]) -> int:
        """Largura do painel ao abrir o arquivo: a lista (tables_list_width) mais as margens do painel (SIDE + 2)."""
        tree = self.table_list
        metrics = tree.fontMetrics()
        # o nome com a estrela de favorita, se for uma
        longest = max((metrics.horizontalAdvance(f"★ {name}" if name in self.favorites else name) for name in tables), default=0)
        # margens do item no estilo atual, medidas na propria lista (o windows11 poe mais que o Fusion), em cada coluna
        listed = [tree.topLevelItem(i).text(0) for i in range(tree.topLevelItemCount())]
        shown = max((metrics.horizontalAdvance(name) for name in listed), default=0)
        padding = tree.sizeHintForColumn(0) - shown if listed else 16
        rows = max(metrics.horizontalAdvance(TABLES_ROWS_SAMPLE), metrics.horizontalAdvance(tr("tables.column_rows")))
        scrollbar = self.style().pixelMetric(QStyle.PixelMetric.PM_ScrollBarExtent)  # o trilho, sempre reservado
        needed = longest + rows + 2 * padding + scrollbar + 2 * tree.frameWidth()
        return tables_list_width(needed, self.width()) + theme.SIDE + 2

    def _fit_tables_panel(self, tables: list[str]) -> None:
        # so na abertura do arquivo; o separador continua arrastavel (TABLES_DRAG_MIN..TABLES_DRAG_MAX, fit_tables_drag)
        self.resizeDocks([self.tables_dock], [self.tables_panel_width(tables)], Qt.Orientation.Horizontal)

    def fit_tables_to_window(self) -> None:  # janela redimensionada: lista em LIST_MIN..LIST_MAX, arraste DRAG_MIN..MAX
        margins = theme.SIDE + 2
        self.tables_dock.setMinimumWidth(TABLES_DRAG_MIN + margins)
        self.tables_dock.setMaximumWidth(tables_drag_width(self.width(), self.width()) + margins)
        listed = tables_list_width(self.tables_dock.width() - margins, self.width()) + margins
        if listed != self.tables_dock.width():
            self.resizeDocks([self.tables_dock], [listed], Qt.Orientation.Horizontal)

    def _count_rows(self, manager: DBManager) -> None:
        # a lista e a 1a tabela nao esperam as contagens: a coluna Linhas se preenche depois, em segundo plano;
        # fechar o arquivo ou abrir outro para a contagem (_drop_manager)
        request = self._counts_request
        self._run(request, lambda _report: manager.table_counts(lambda: request != self._counts_request),
                  self._on_counts, self._on_counts_error)

    def _on_counts(self, request_id: int, counts: object) -> None:
        if request_id != self._counts_request:
            return  # contagem de um arquivo ja fechado
        self.table_counts = counts  # type: ignore[assignment]
        self._show_counts()  # a largura nao muda: a coluna Linhas ja guardava TABLES_ROWS_SAMPLE (como as outras 3)

    def _on_counts_error(self, request_id: int, message: str) -> None:
        if request_id == self._counts_request:  # a lista fica sem a coluna Linhas; o motivo fica no Log
            self.log(tr("status.error", message=message), "warning")

    def _show_filter_hint(self) -> None:
        # "Filtrar 287 tabelas", como nas outras 3: quantas o arquivo tem, no idioma atual
        hint = counted("tables.filter", self.table_list.topLevelItemCount())
        self.table_filter.setPlaceholderText(hint)
        self.table_filter.setAccessibleName(hint)

    def _show_counts(self) -> None:
        self._show_filter_hint()  # o idioma mudou
        for row in range(self.table_list.topLevelItemCount()):
            item = self.table_list.topLevelItem(row)
            count = self.table_counts.get(self._table_of(item))
            item.setText(1, num(count) if count is not None else "")
