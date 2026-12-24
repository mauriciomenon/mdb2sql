# Linhas marcadas da aba Dados: a coluna da caixa de marcar, marcar/desmarcar, Desmarcar todas e So as marcadas
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

from PyQt6.QtWidgets import QHeaderView, QStyle, QTableView


class DataMarks:
    """Linhas marcadas da aba Dados (e posicionamento comum da coluna de marcar)."""

    def _place_mark_column(self, view: QTableView | None = None) -> None:
        # a caixa de marcar e a ultima coluna do modelo, mostrada primeiro, estreita, e as colunas da tabela na ordem
        # dela
        # !T: A model reset keeps the visual order and the resize mode of the sections that still exist: with another
        # !T: column count the previous move would shuffle the table columns and leave a table column Fixed, so every
        # !T: section is put back in place and made Interactive (user resizable) again
        view = view or self.data_table
        column = view.model().sourceModel().mark_column()
        if column < 0:
            return
        header = view.horizontalHeader()
        for visual, logical in enumerate([column, *range(column)]):
            header.moveSection(header.visualIndex(logical), visual)
            header.setSectionResizeMode(logical, QHeaderView.ResizeMode.Interactive)
        header.setSectionResizeMode(column, QHeaderView.ResizeMode.Fixed)
        view.setColumnHidden(column, False)  # nem a coluna oculta de outra tabela na mesma posicao
        indicator = view.style().pixelMetric(QStyle.PixelMetric.PM_IndicatorWidth, None, view)
        view.setColumnWidth(column, indicator + 16)

    def toggle_current_mark(self) -> None:
        """Marca ou desmarca a linha atual da grade de Dados (Espaco, Editar, menu da celula)."""
        if self.loaded_table is None or self.data_stack.currentWidget() is not self.data_table:
            return
        index = self.data_table.currentIndex()
        selected = self.data_table.selectedIndexes()
        if selected and index not in selected:
            index = selected[0]  # !T: UI Automation / screen readers select a cell without making it current
        index = self.data_proxy.mapToSource(index)
        if index.isValid():
            self.table_model.toggle_mark(index.row())

    def unmark_all(self) -> None:
        """Desmarca todas as linhas da tabela atual (as marcas sao por tabela)."""
        if self.table_model.marks:
            self.table_model.marks.clear()
            self.table_model.marks_reset()

    def _marks_changed(self) -> None:
        # a linha marcada ou desmarcada fica onde esta ate a proxima consulta (nada pula na grade); sem marcas, "So as
        # marcadas" desliga e a grade volta para a pesquisa
        if not self.table_model.marks and self.only_marked_action.isChecked():
            self.set_only_marked(False)
        self._apply_search()
        self._update_export_actions()

    def set_only_marked(self, checked: bool) -> None:
        """Exibir > So as linhas marcadas e a caixa ao lado da linha da tabela: a grade so com as marcadas."""
        self._check_only_marked(checked)
        self.reload_table()

    def _check_only_marked(self, checked: bool) -> None:
        for control in (self.only_marked_action, self.only_marked_box):
            control.blockSignals(True)
            control.setChecked(bool(checked))
            control.blockSignals(False)

    def _reset_marks(self) -> None:
        # fechar, abrir outro arquivo e reabrir limpam as marcas
        self.marks = {}
        self.table_model.marks = set()
        self._check_only_marked(False)
        if hasattr(self, "_reset_term_marks"):
            self._reset_term_marks()
