# Grades da janela principal (Dados, Schema, resultado SQL, Pesquisa Avancada): a criacao da vista, a largura das
# colunas, copiar celulas e linhas, e o menu do cabecalho (ajustar, ocultar e mostrar colunas)
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

from PyQt6.QtCore import QSortFilterProxyModel, Qt
from PyQt6.QtGui import QGuiApplication
from PyQt6.QtWidgets import QMenu, QStyle, QTableView

from shared.i18n import tr
from shared.tsv import rows_to_tsv
from ui import theme
from ui.table_model import COPY_ROLE, SORT_ROLE, TableModel
from ui.widgets import GRID_MENU_WIDTH, Menu
from ui.widgets import GridView, SelectionTextDelegate, SortHeader


MAX_COLUMN_WIDTH = 1200  # trava de seguranca: abaixo disso nenhum valor nem nome de coluna e cortado


class Grids:
    """As grades das abas."""

    def _create_table_view(self, model: TableModel, name: str) -> tuple[QSortFilterProxyModel, QTableView]:
        # name: chave do catalogo do nome acessivel
        proxy = QSortFilterProxyModel(self)  # so ordena; a pesquisa vai no banco
        proxy.setSourceModel(model)
        proxy.setSortRole(SORT_ROLE)
        proxy.setSortCaseSensitivity(Qt.CaseSensitivity.CaseInsensitive)

        view = GridView()  # 1.5.3: listras e linhas ate a borda depois da ultima coluna
        self._t(view.setAccessibleName, name)
        view.setModel(proxy)
        view.setAlternatingRowColors(True)
        view.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOn)  # dono 09/12: a mesma altura em toda tabela
        view.setItemDelegate(SelectionTextDelegate(view))  # celula selecionada legivel no tema claro e no escuro
        view.setWordWrap(False)
        view.setHorizontalScrollMode(QTableView.ScrollMode.ScrollPerPixel)

        view.setHorizontalHeader(SortHeader(view))  # o Tab alcanca o titulo; o Tab da grade passa adiante (nao vai de celula em celula)
        view.setTabKeyNavigation(False)
        header = view.horizontalHeader()
        header.setFixedHeight(theme.HEADER_H)  # titulo de 28 px (a grade e a lista), como as outras 3
        header.setStretchLastSection(False)  # dono 05/12 (item 16): colunas justas como Rust e Go, a ultima tambem
        header.setHighlightSections(False)
        header.setDefaultAlignment(Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter)
        header.setResizeContentsPrecision(50)  # Qt mede poucas linhas; _fit_columns mede o texto mais longo de todas
        # !T: A third click on a header returns to the order the backend gave
        header.setSortIndicatorClearable(True)
        header.setSortIndicator(-1, Qt.SortOrder.AscendingOrder)
        view.setSortingEnabled(True)  # o lugar da seta ja esta em todo titulo (_fit_columns): ordenar nao muda largura

        view.ensurePolished()  # a letra da folha do tema (theme.FONTS), a mesma da lista de tabelas (SelectionTextDelegate)
        view.verticalHeader().setDefaultSectionSize(view.fontMetrics().height() + 8)
        return proxy, view

    def _fit_columns(self, view: QTableView, columns: list[int] | None = None) -> None:
        """Largura das colunas (todas sem `columns`) pelo texto mais longo: cabecalho ou valor de qualquer linha."""
        model: TableModel = view.model().sourceModel()
        # dono 10/12: texto a 5 px de cada lado (o estilo poe PM_FocusFrameHMargin + 1, a folha CELL_X; no Schema, 6 px
        # a mais: PaddedStyle) e o titulo com o lugar da seta a direita (ARROW_X), em toda coluna e toda grade: ordenar
        # nao muda largura (dono 07/12). O lugar do Qt (a altura do cabecalho, so na ordenada) nao entra mais
        inset = view.style().pixelMetric(QStyle.PixelMetric.PM_FocusFrameHMargin, None, view) + 1 + theme.CELL_X
        metrics, titles = view.fontMetrics(), view.horizontalHeader().fontMetrics()
        for column in range(len(model.columns)) if columns is None else columns:
            # !T: All loaded rows are measured (Qt measures only the first ones), so no value is cut with "..."; only
            # !T: above MAX_COLUMN_WIDTH (tooltip has the full text). The + 1 is the grid line, inside the column width
            longest = max((metrics.horizontalAdvance(text) for text in model.longest_texts(column)), default=0)
            title = titles.horizontalAdvance(str(view.model().headerData(column, Qt.Orientation.Horizontal)))
            view.setColumnWidth(column, min(max(longest + 2 * inset, title + inset + theme.ARROW_X) + 1, MAX_COLUMN_WIDTH))

    def _current_view(self) -> QTableView | None:
        page = self.tabs.currentWidget()
        if page is self.sql_page:
            return self.sql_table
        if page is self.data_page:
            return self.data_table
        if page is self.terms_page:
            return self.terms_table
        return page if isinstance(page, QTableView) else None  # a aba Schema e a propria grade

    def copy_selection(self) -> None:
        # Copia o valor da celula; com varias celulas selecionadas, texto separado por TAB
        view = self._current_view()
        if view is None:
            return
        columns = len(view.model().sourceModel().columns)  # sem a caixa de marcar
        indexes = sorted((i for i in view.selectedIndexes() if i.column() < columns), key=lambda i: (i.row(), i.column()))
        if len(indexes) == 1:
            QGuiApplication.clipboard().setText(str(indexes[0].data(COPY_ROLE) or ""))  # valor puro, sem aspas de TSV
            return
        lines: dict[int, list[object]] = {}
        for index in indexes:
            lines.setdefault(index.row(), []).append(index.data(COPY_ROLE))
        if lines:
            QGuiApplication.clipboard().setText(rows_to_tsv(list(lines.values())))

    def copy_rows(self, header: bool = False) -> None:
        # Copia as linhas inteiras das celulas selecionadas (todas as colunas), separadas por TAB
        view = self._current_view()
        if view is None:
            return
        model = view.model()
        columns = range(len(model.sourceModel().columns))  # sem a caixa de marcar (fora de columns)
        rows = sorted({index.row() for index in view.selectedIndexes()})
        if not rows:
            return
        titles = [model.headerData(c, Qt.Orientation.Horizontal) for c in columns] if header else None
        QGuiApplication.clipboard().setText(
            rows_to_tsv([[model.index(row, c).data(COPY_ROLE) for c in columns] for row in rows], titles)
        )

    def _popup_header_menu(self, view: QTableView, pos) -> None:
        header = view.horizontalHeader()
        self.header_menu(header.logicalIndexAt(pos), view).popup(header.mapToGlobal(pos))

    def _popup_cell_menu(self, pos) -> None:
        """Clique direito numa celula: as acoes da grade (copiar, filtros, marcas, relatorio) no menu do app, com os
        atalhos a direita (1.5.3; o menu que o Qt cria sozinho os poe numa coluna a esquerda)."""
        view = self.sender()
        menu = Menu(self, GRID_MENU_WIDTH)
        menu.addActions(view.actions())
        menu.exec(view.viewport().mapToGlobal(pos))  # como o do Qt: espera o clique ou o Esc (o foco volta a grade)
        menu.deleteLater()

    def header_menu(self, column: int, view: QTableView | None = None) -> QMenu:
        """Clique direito no cabecalho das grades Data e SQL (column = -1 fora de uma coluna): ajustar a largura e
        ocultar/mostrar colunas; a lista marca as visiveis (clique alterna) e a ultima visivel nao sai."""
        view = view or self.data_table
        names = view.model().sourceModel().columns
        hidden = {name for c, name in enumerate(names) if view.isColumnHidden(c)}
        last = len(names) - len(hidden) <= 1
        on_column = 0 <= column < len(names)
        menu = Menu(self, GRID_MENU_WIDTH)
        menu.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose)
        menu.addAction(tr("columns.fit"), lambda: self._fit_columns(view, [column])).setEnabled(on_column)
        menu.addAction(tr("columns.fit_all"), lambda: self._fit_columns(view))
        menu.addSeparator()
        hide = menu.addAction(tr("columns.hide_this"), lambda: self._set_hidden(view, hidden | {names[column]}))
        hide.setEnabled(on_column and not last)
        if view is self.data_table:
            menu.addAction(self.columns_action)
        # sem coluna oculta nao ha o que mostrar (igual nas 4 versoes)
        menu.addAction(tr("columns.show_all_columns"), lambda: self._set_hidden(view, set())).setEnabled(bool(hidden))
        menu.addSeparator()
        for name in names:
            # "&" no nome da coluna e texto, nao atalho
            toggle = menu.addAction(name.replace("&", "&&"), lambda _c=False, n=name: self._set_hidden(view, hidden ^ {n}))
            toggle.setCheckable(True)
            toggle.setChecked(name not in hidden)
            toggle.setEnabled(name in hidden or not last)
        return menu

    def _set_hidden(self, view: QTableView, names: set[str]) -> None:
        if view is self.data_table:
            self.set_hidden_columns(names)  # aba Data: vale ate trocar de tabela, contada na barra de status
            return
        for column, name in enumerate(view.model().sourceModel().columns):  # resultado SQL: ate a proxima consulta
            view.setColumnHidden(column, name in names)
