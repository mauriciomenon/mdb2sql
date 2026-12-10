# Grades da janela principal (Dados, Schema, resultado SQL, Pesquisa Avancada): a criacao da vista, a largura das
# colunas, copiar celulas e linhas, e o menu do cabecalho (ajustar, ocultar e mostrar colunas)
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

from PyQt6.QtCore import QSortFilterProxyModel, Qt
from PyQt6.QtGui import QGuiApplication
from PyQt6.QtWidgets import QMenu, QStyle, QTableView

from shared.i18n import tr
from shared.tsv import rows_to_tsv
from ui.table_model import COPY_ROLE, SORT_ROLE, TableModel
from ui.widgets import SelectionTextDelegate, WholeRows


MAX_COLUMN_WIDTH = 1200  # trava de seguranca: abaixo disso nenhum valor nem nome de coluna e cortado


class Grids:
    """As grades das abas."""

    def _create_table_view(self, model: TableModel, name: str) -> tuple[QSortFilterProxyModel, QTableView]:
        # name: chave do catalogo do nome acessivel
        proxy = QSortFilterProxyModel(self)  # so ordena; a pesquisa vai no banco
        proxy.setSourceModel(model)
        proxy.setSortRole(SORT_ROLE)
        proxy.setSortCaseSensitivity(Qt.CaseSensitivity.CaseInsensitive)

        view = QTableView()
        self._t(view.setAccessibleName, name)
        view.setModel(proxy)
        view.setAlternatingRowColors(True)
        view.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOn)  # dono 09/12: a mesma altura em toda tabela
        view.setItemDelegate(SelectionTextDelegate(view))  # celula selecionada legivel no tema claro e no escuro
        view.setWordWrap(False)
        view.setHorizontalScrollMode(QTableView.ScrollMode.ScrollPerPixel)

        header = view.horizontalHeader()
        header.setStretchLastSection(False)  # dono 05/12 (item 16): colunas justas como Rust e Go, a ultima tambem
        header.setHighlightSections(False)
        header.setDefaultAlignment(Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter)
        header.setResizeContentsPrecision(50)  # Qt mede poucas linhas; _fit_columns mede o texto mais longo de todas
        # !T: A third click on a header returns to the order the backend gave
        header.setSortIndicatorClearable(True)
        header.setSortIndicator(-1, Qt.SortOrder.AscendingOrder)
        view.setSortingEnabled(True)
        # colunas justas (_fit_columns): a coluna que passa a ser a ordenada ganha na hora o lugar da seta
        # !T: The slot must not hold the header itself (cycle only the GC sees: crash, as the right-click of 1.3.0)
        header.sortIndicatorChanged.connect(lambda column, _order, v=view: self._room_for_arrow(v, column))

        view.verticalHeader().setDefaultSectionSize(view.fontMetrics().height() + 8)
        view.box = WholeRows(view)  # o que entra na aba no lugar da grade: da a ela a altura de linhas inteiras
        return proxy, view

    def _room_for_arrow(self, view: QTableView, column: int) -> None:
        if column >= 0 and view is not self.data_table:  # dono 07/12: na aba Dados a seta ja tem lugar em todas
            view.setColumnWidth(column, max(view.columnWidth(column), view.horizontalHeader().sectionSizeHint(column)))

    def _fit_columns(self, view: QTableView, columns: list[int] | None = None) -> None:
        """Largura das colunas (todas sem `columns`) pelo texto mais longo: cabecalho ou valor de qualquer linha."""
        model: TableModel = view.model().sourceModel()
        # margem do texto pelo estilo da grade (no Schema, 6 px a mais de cada lado: PaddedStyle nas celulas)
        padding = 2 * (view.style().pixelMetric(QStyle.PixelMetric.PM_FocusFrameHMargin, None, view) + 1) + 8
        # dono 05/12 (item 16): coluna justa: o Qt reserva o lugar da seta de ordenar em todo cabecalho; so a coluna
        # ordenada precisa dele (a seta some so durante a medida). Na aba Dados (dono 07/12) o lugar fica em todas
        header = view.horizontalHeader()
        arrows, ordered = header.isSortIndicatorShown(), header.sortIndicatorSection()
        for column in range(len(model.columns)) if columns is None else columns:
            header.setSortIndicatorShown(arrows and (column == ordered or view is self.data_table))
            view.resizeColumnToContents(column)  # !T: Qt takes the larger of the header text and the content
            header.setSortIndicatorShown(arrows)
            # !T: Qt measures only the first rows (resize precision); the longest texts of all loaded rows are
            # !T: measured here so no value is cut with "..."; only above MAX_COLUMN_WIDTH (tooltip has the full text)
            metrics = view.fontMetrics()
            longest = max((metrics.horizontalAdvance(text) for text in model.longest_texts(column)), default=0)
            width = max(view.columnWidth(column), longest + padding)
            view.setColumnWidth(column, min(width, MAX_COLUMN_WIDTH))

    def _current_view(self) -> QTableView | None:
        page = self.tabs.currentWidget()
        if page is self.sql_page:
            return self.sql_table
        if page is self.data_page:
            return self.data_table
        if page is self.terms_page:
            return self.terms_table
        if page is self.schema_table.box:  # a aba Schema e a caixa de linhas inteiras (WholeRows), nao a grade
            return self.schema_table
        return page if isinstance(page, QTableView) else None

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

    def header_menu(self, column: int, view: QTableView | None = None) -> QMenu:
        """Clique direito no cabecalho das grades Data e SQL (column = -1 fora de uma coluna): ajustar a largura e
        ocultar/mostrar colunas; a lista marca as visiveis (clique alterna) e a ultima visivel nao sai."""
        view = view or self.data_table
        names = view.model().sourceModel().columns
        hidden = {name for c, name in enumerate(names) if view.isColumnHidden(c)}
        last = len(names) - len(hidden) <= 1
        on_column = 0 <= column < len(names)
        menu = QMenu(self)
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
