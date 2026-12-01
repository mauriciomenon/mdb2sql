# Aba Dados da janela principal: a pesquisa (esta tabela ou todas), Linhas, Colunas..., as paginas, a grade da
# tabela aberta, as linhas marcadas, os filtros por valor e as colunas ocultas
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

from typing import Any

from PyQt6.QtCore import Qt
from PyQt6.QtWidgets import (
    QCheckBox,
    QComboBox,
    QHBoxLayout,
    QHeaderView,
    QLabel,
    QLineEdit,
    QListWidget,
    QListWidgetItem,
    QSizePolicy,
    QStackedWidget,
    QStyle,
    QToolButton,
    QVBoxLayout,
    QWidget,
)

from backend.database_tasks import TablePayload, load_table_payload
from backend.db_manager import sql_string
from shared.i18n import counted, num, tr
from ui.dialogs import ColumnsDialog
from ui.table_model import TableModel
from ui.widgets import FlowLayout

# linhas carregadas da tabela e do resultado SQL: 100 / 500 / 1000 nas 4 versoes (a pesquisa e os filtros vao no
# banco, alem delas; ordenar e medir as colunas rodam na thread da tela sobre as carregadas)
ROW_LIMITS = (100, 500, 1000)


def filter_text(column: str, value: Any) -> str:
    """Texto do filtro ativo na tela: SIGLA = 'U9A', RTUNO = 9, OBS IS NULL (a consulta usa parametro)."""
    if value is None:
        return f"{column} IS NULL"
    return f"{column} = {sql_string(value) if isinstance(value, str) else value}"


class DataTab:
    """Aba Dados."""

    def _create_data_grid(self) -> None:
        self.table_model = TableModel(self, markable=True)
        self._t(lambda text: setattr(self.table_model, "mark_tip", text), "mark.tip")
        self.table_model.marksChanged.connect(self._marks_changed)
        self.data_proxy, self.data_table = self._create_table_view(self.table_model, "a11y.data")
        # aba Dados: o cabecalho ordena no banco (a tabela inteira, pagina 1), como o Zig; nao a pagina na memoria
        self.data_table.setSortingEnabled(False)
        data_header = self.data_table.horizontalHeader()
        data_header.setSectionsClickable(True)
        data_header.setSortIndicatorShown(True)
        data_header.sortIndicatorChanged.connect(self._on_data_sort)

    def _create_data_page(self) -> QWidget:
        # aba Dados igual nas 4 versoes, de cima para baixo: uma linha so com a pesquisa (Ctrl+F, estica), Esta
        # tabela | Todas as tabelas, Linhas e Colunas...; a linha dos filtros por valor (so com filtro); a grade; a
        # linha da tabela embaixo dela. Nada mais
        self.search_edit = QLineEdit()
        self._t(self.search_edit.setPlaceholderText, "search.placeholder")
        self._t(self.search_edit.setToolTip, "tip.search")
        self.search_edit.setClearButtonEnabled(True)
        self._t(self.search_edit.setAccessibleName, "search.name")
        self._fit_search_minimum()
        self.search_edit.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        self.search_edit.textChanged.connect(self._search_edited)
        self.search_edit.returnPressed.connect(self._search_now)  # Enter: na hora, sem os 300 ms
        scope = QWidget()  # dois botoes de alternar juntos, um marcado
        self._t(scope.setAccessibleName, "scope.name")
        scope_row = QHBoxLayout(scope)
        scope_row.setContentsMargins(0, 0, 0, 0)
        scope_row.setSpacing(0)
        self.scope_buttons = []
        for action in self.scope_actions.values():
            button = QToolButton()
            button.setDefaultAction(action)
            scope_row.addWidget(button)
            self.scope_buttons.append(button)
        # Linhas carregadas da tabela (e do resultado SQL): 100 / 500 / 1000
        self.limit_combo = QComboBox()
        self._t(self.limit_combo.setAccessibleName, "rows.name")
        self._t(self.limit_combo.setToolTip, "tip.rows")
        for limit in ROW_LIMITS:
            self.limit_combo.addItem(str(limit), limit)  # 100 / 500 / 1000, sem separador (igual nas 4 versoes)
        self.limit_combo.currentIndexChanged.connect(self.reload_table)
        self.limit_label = QLabel()
        self._t(self.limit_label.setText, "rows.label")
        self.limit_label.setBuddy(self.limit_combo)
        rows = QWidget()  # rotulo e lista juntos: a linha nunca quebra entre os dois
        rows_row = QHBoxLayout(rows)
        rows_row.setContentsMargins(0, 0, 0, 0)
        rows_row.addWidget(self.limit_label)
        rows_row.addWidget(self.limit_combo)
        self.columns_button = QToolButton()
        self.columns_button.setDefaultAction(self.columns_action)
        # janela estreita (720 px) igual ao Go: a barra quebra a linha, nada cortado nem escondido; o campo de busca
        # estica (sem maximo) e nunca fica menor que 160 px
        bar = FlowLayout()
        bar.setContentsMargins(6, 4, 6, 0)
        bar.addWidget(self.search_edit)
        bar.addWidget(scope)
        bar.addWidget(rows)
        bar.addWidget(self.columns_button)

        # filtros ativos (um botao por filtro, clique remove) e Limpar filtros, numa linha que so aparece com filtro
        # (tambem quebra a linha)
        self.clear_filters_button = QToolButton()
        self.clear_filters_button.setDefaultAction(self.clear_filters_action)
        self.filters_bar = QWidget()
        self.filter_chips = FlowLayout(self.filters_bar)
        self.filter_chips.setContentsMargins(6, 0, 6, 0)
        self.filter_chips.addWidget(self.clear_filters_button)
        self.filters_bar.hide()

        # pesquisa em todas as tabelas: lista "TABELA (linhas encontradas)" no lugar da grade; escolher uma abre
        # essa tabela com a mesma pesquisa
        self.found_list = QListWidget()
        self._t(self.found_list.setAccessibleName, "search.found_name")
        self.found_list.itemClicked.connect(self.open_found_table)
        self.found_list.itemActivated.connect(self.open_found_table)  # Enter
        self.data_stack = QStackedWidget()
        self.data_stack.addWidget(self.data_table)
        self.data_stack.addWidget(self.found_list)

        self.data_page = QWidget()
        layout = QVBoxLayout(self.data_page)
        layout.setContentsMargins(0, 0, 0, 0)
        # barra da tabela, embaixo da grade (como o Go): linhas mostradas / encontradas / na tabela, ou a pesquisa em
        # todas as tabelas
        self.info_label = QLabel()
        self.info_label.setContentsMargins(6, 0, 6, 2)
        self.info_label.setWordWrap(True)  # janela estreita: quebra a linha, nada cortado
        self._copy_menu_on(self.info_label)
        # a direita, so com linhas marcadas: "So as marcadas" (= Exibir > So as linhas marcadas)
        self.only_marked_box = QCheckBox()
        self._t(self.only_marked_box.setText, "mark.only")
        self.only_marked_box.setContentsMargins(0, 0, 6, 2)
        self.only_marked_box.toggled.connect(self.set_only_marked)
        self.only_marked_box.hide()
        # paginas: ◀ ▶ (Anterior / Proxima), desabilitados na ponta, botoes como os outros da aba
        self.page_buttons: list[QToolButton] = []
        for text, key, step in (("◀", "page.prev", -1), ("▶", "page.next", 1)):
            button = QToolButton()
            button.setText(text)
            self._t(button.setToolTip, key)
            self._t(button.setAccessibleName, key)
            button.clicked.connect(lambda _checked=False, s=step: self.go_page(s))
            button.setEnabled(False)
            self.page_buttons.append(button)
        self.info_row = QHBoxLayout()
        self.info_row.addWidget(self.info_label, 1)
        for button in self.page_buttons:
            self.info_row.addWidget(button)
        self.info_row.addWidget(self.only_marked_box)

        layout.setSpacing(4)
        layout.addLayout(bar)
        layout.addWidget(self.filters_bar)
        layout.addWidget(self.data_stack)
        layout.addLayout(self.info_row)
        return self.data_page

    def _fit_search_minimum(self) -> None:
        # nunca menor que a dica inteira (nada cortado) nem que 160 px; acima disso estica com a janela
        metrics = self.search_edit.fontMetrics()
        self.search_edit.setMinimumWidth(max(160, metrics.horizontalAdvance(self.search_edit.placeholderText()) + 40))

    def _focus_search(self) -> None:
        self.search_edit.setFocus()
        self.search_edit.selectAll()

    def reload_table(self) -> None:
        # limite, filtro e pesquisa: consulta na hora (a pesquisa ja esperou os 300 ms); os 150 ms de
        # table_load_timer sao so da navegacao pela lista com as setas. Volta para a pagina 1
        self.page_offset = 0
        item = self.table_list.currentItem()
        if item is not None:
            self.on_table_selected(self._table_of(item))
            self._start_table_worker()

    def _on_data_sort(self, section: int, order: Qt.SortOrder) -> None:
        # 1o clique crescente, 2o decrescente, 3o (indicador limpo) a ordem da tabela; sempre da pagina 1
        columns = self.table_model.columns
        ordered = 0 <= section < len(columns)
        self.data_sort = (columns[section], order == Qt.SortOrder.DescendingOrder) if ordered else None
        self.reload_table()

    def go_page(self, step: int) -> None:
        """◀ / ▶: a pagina anterior ou a proxima da tabela aberta (mesma pesquisa, filtros e marcadas no topo)."""
        item = self.table_list.currentItem()
        if item is None or self.loaded_table is None:
            return
        self.page_offset = max(0, self.loaded_offset + step * int(self.limit_combo.currentData()))
        self.on_table_selected(self._table_of(item))
        self._start_table_worker()

    def _search_edited(self) -> None:
        # o termo mudou: a busca em todas as tabelas ainda rodando para na proxima tabela e o resultado dela nao
        # aparece (chegaria antes dos 300 ms); a nova sai 300 ms depois da ultima tecla
        self._found_request += 1
        self.search_timer.start()

    def _search_now(self) -> None:
        """Pesquisa da aba Data (300 ms depois da ultima tecla, ou ao trocar o escopo): na tabela aberta, no banco
        (tabela inteira), ou em todas as tabelas (lista no lugar da grade)."""
        self.search_timer.stop()
        self._found_request += 1  # pesquisa em todas as tabelas ainda rodando: o resultado dela e descartado
        self.found_list.clear()
        self._found_summary = None
        everywhere =self.scope_actions["all"].isChecked() and bool(self.search_edit.text().split())
        self.data_stack.setCurrentWidget(self.found_list if everywhere else self.data_table)
        self._update_export_actions()  # Exportar > Resultado da busca em todas as tabelas: so com a lista
        if everywhere:  # a lista de tabelas nao tem paginas
            for button in self.page_buttons:
                button.setEnabled(False)
        if everywhere:
            self._search_all_tables()
        else:
            self.reload_table()

    def _scope_changed(self) -> None:
        # Esta tabela | Todas as tabelas (e o escopo padrao): com a busca vazia a grade e a mesma nos dois, a pagina
        # fica e nada recarrega (a digitacao agendada continua); com termo, outra pesquisa (pagina 1), igual nas 4
        if self.search_edit.text().split():
            self._search_now()

    def _search_all_tables(self) -> None:
        if self.manager is None:
            return
        manager, search, request = self.manager, self.search_edit.text(), self._found_request
        self._set_message(self.info_label, tr("status.found_running"), log=False)
        self._run(
            request,
            lambda _report: manager.search_tables(search, lambda: request != self._found_request),
            self._on_found,
            self._on_found_error,
        )

    def _on_found(self, request_id: int, result: object) -> None:
        if request_id != self._found_request:
            return  # pesquisa antiga (outra tecla, outro escopo, outro banco)
        found: list[tuple[str, int]] = result  # type: ignore[assignment]
        for table, count in found:
            item = QListWidgetItem(tr("search.found_item", table=table, count=num(count)))
            item.setData(Qt.ItemDataRole.UserRole, table)
            self.found_list.addItem(item)
        search = self.search_edit.text().strip()
        self._found_summary = (len(found), search)  # refeito no idioma novo se o idioma mudar
        self._set_message(self.info_label, counted("status.found", len(found), search=search), log=False)
        self._update_export_actions()

    def _on_found_error(self, request_id: int, message: str) -> None:
        if request_id == self._found_request:
            self._set_message(self.status_label, tr("status.error", message=message), error=True)
            self._apply_search()  # sai o "Pesquisando": a barra da tabela volta para a tabela aberta

    def open_found_table(self, item: QListWidgetItem) -> None:
        # a tabela escolhida abre na aba Data com a mesma pesquisa e sem filtros por valor (a grade mostra o numero
        # listado, igual nas 4 versoes); o escopo volta para esta tabela
        self.scope_actions["table"].setChecked(True)
        self.filters.clear()
        self._refresh_filter_bar()
        found = self._table_item(item.data(Qt.ItemDataRole.UserRole))
        if found is not None:
            self.table_list.setCurrentItem(found)
        self._search_now()

    def on_table_selected(self, table_name: str):
        # Chamado quando usuario seleciona tabela na lista
        # !T: Loads table data and displays in QTableView
        if not table_name or self.manager is None:
            return

        if table_name != self.view_table:
            self._reset_view(table_name)  # trocar de tabela limpa os filtros e mostra todas as colunas
        self.pending_table_name = table_name
        self._set_message(self.info_label, tr("status.loading_table", table=table_name), log=False)
        self.table_load_timer.start()

    def _start_table_worker(self) -> None:
        self.table_load_timer.stop()
        if self.manager is None or not self.pending_table_name:
            return

        manager = self.manager
        table_name = self.pending_table_name
        limit = self.limit_combo.currentData()
        filters = list(self.filters)
        search = self.search_edit.text()
        marked = list(self.marks.get(table_name, ()))
        only_marked = self.only_marked_action.isChecked() and bool(marked)
        offset = self.page_offset
        sort = self.data_sort
        self.pending_table_name = None
        self._table_request += 1
        self._run(
            self._table_request,
            lambda _report: (only_marked, load_table_payload(manager, table_name, limit, filters, search, marked,
                                                             only_marked, offset, sort)),
            self._on_table_loaded,
            self._on_table_error,
        )

    def _on_table_loaded(self, request_id: int, result: object) -> None:
        if request_id != self._table_request:
            return  # resposta de uma selecao antiga

        payload: TablePayload
        self.loaded_only_marked, payload = result  # type: ignore[misc]
        schema = payload["schema"]
        self.table_model.marks = self.marks.setdefault(payload["table_name"], set())
        self.table_model.set_rows(
            payload["rows"],
            [column["column_name"] for column in schema],
            [f"{column['column_name']}: {column['column_type']}" for column in schema],
        )
        self.loaded_schema = schema
        self._show_schema()
        self.loaded_table = (payload["table_name"], payload["total_rows"])
        self.loaded_shown = payload["shown"]
        self.loaded_offset = payload["offset"]
        self.matched_rows = payload["matched_rows"]
        self.loaded_filters = list(payload["filters"])  # os da consulta que deu esta contagem
        self.loaded_search = payload["search"]

        # o Schema volta para a ordem do backend; a aba Dados guarda a ordem pedida (feita no banco, data_sort)
        self.schema_table.sortByColumn(-1, Qt.SortOrder.AscendingOrder)
        for view in (self.data_table, self.schema_table):
            self._fit_columns(view)
        self._place_mark_column()
        self._apply_hidden_columns()  # o reset do modelo mostra todas: oculta de novo as escolhidas
        self._apply_search()
        self._update_export_actions()

    def _on_table_error(self, request_id: int, message: str) -> None:
        if request_id == self._table_request:
            self._set_message(self.status_label, tr("status.table_error", message=message), error=True)
            self._apply_search()  # sai o "Carregando": a barra da tabela volta para a tabela que esta na grade

    def _apply_search(self) -> None:
        # barra da tabela (aba Data) e colunas ocultas (barra de baixo); pesquisa e filtros ja vieram aplicados da
        # consulta ao banco
        hidden = sum(name in self.hidden_columns for name in self.table_model.columns)
        self.hidden_label.setText(counted("status.hidden", hidden) if hidden else "")
        self.hidden_label.setVisible(bool(hidden))
        if self.loaded_table is None:
            self.info_label.clear()
            self.only_marked_box.hide()
            for button in self.page_buttons:
                button.setEnabled(False)
            return

        # "{tabela}: linhas 1 a 100 de 36.804" (com busca ou filtro: "... de N encontradas"); so as marcadas: elas
        table, total_rows = self.loaded_table
        narrowed = (self.loaded_filters or self.loaded_search.split()) and not self.loaded_only_marked
        count = self.loaded_shown if self.loaded_only_marked else self.matched_rows if narrowed else total_rows
        first, last = self.loaded_offset + 1, self.loaded_offset + self.loaded_shown
        values = {"table": table, "first": num(first), "last": num(last), "count": num(count)}
        message = tr("page.none" if not self.loaded_shown else "page.row" if first == last else "page.rows", **values)
        if narrowed:
            message += counted("page.found", count)
        marked = len(self.marks.get(table, ()))
        if marked:
            message += counted("mark.count", marked)
        self._set_message(self.info_label, message, log=False)
        self.only_marked_box.setVisible(bool(marked))
        # ◀ desabilitado na primeira pagina; ▶ na ultima (e as duas com "So as marcadas", que nao tem paginas)
        self.page_buttons[0].setEnabled(self.loaded_offset > 0 and not self.loaded_only_marked)
        self.page_buttons[1].setEnabled(last < count and not self.loaded_only_marked)

    def _place_mark_column(self) -> None:
        # a caixa de marcar e a ultima coluna do modelo, mostrada primeiro, estreita, e as colunas da tabela na ordem
        # dela
        # !T: A model reset keeps the visual order and the resize mode of the sections that still exist: with another
        # !T: column count the previous move would shuffle the table columns and leave a table column Fixed, so every
        # !T: section is put back in place and made Interactive (user resizable) again
        column = self.table_model.mark_column()
        if column < 0:
            return
        header = self.data_table.horizontalHeader()
        for visual, logical in enumerate([column, *range(column)]):
            header.moveSection(header.visualIndex(logical), visual)
            header.setSectionResizeMode(logical, QHeaderView.ResizeMode.Interactive)
        header.setSectionResizeMode(column, QHeaderView.ResizeMode.Fixed)
        self.data_table.setColumnHidden(column, False)  # nem a coluna oculta de outra tabela na mesma posicao
        indicator = self.data_table.style().pixelMetric(QStyle.PixelMetric.PM_IndicatorWidth, None, self.data_table)
        self.data_table.setColumnWidth(column, indicator + 16)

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

    def _reset_view(self, table_name: str | None) -> None:
        self.view_table = table_name
        self.filters.clear()
        self.hidden_columns.clear()
        self.data_sort = None  # outra tabela: a ordem dela
        header = self.data_table.horizontalHeader()
        header.blockSignals(True)
        header.setSortIndicator(-1, Qt.SortOrder.AscendingOrder)
        header.blockSignals(False)
        self._check_only_marked(False)  # "So as marcadas" vale para a tabela em que foi ligado (marcas por tabela)
        self.page_offset = 0  # outra tabela (ou outro arquivo): pagina 1
        self._refresh_filter_bar()

    def filter_by_current_cell(self) -> None:
        # celula atual da aba Data (o clique direito e o Shift+F10 agem sobre ela): valor Python lido do banco
        index = self.data_table.currentIndex()
        selected = self.data_table.selectedIndexes()
        if selected and index not in selected:
            index = selected[0]  # !T: UI Automation / screen readers select a cell without making it current
        index = self.data_proxy.mapToSource(index)
        if index.isValid() and index.column() < len(self.table_model.columns):  # nao a caixa de marcar
            column = self.table_model.columns[index.column()]
            self.add_filter(column, self.table_model.rows[index.row()].get(column))

    def add_filter(self, column: str, value: Any) -> None:
        if (column, value) not in self.filters:
            self.filters.append((column, value))
            self._filters_changed()

    def remove_filter(self, position: int) -> None:
        del self.filters[position]
        self._filters_changed()

    def clear_filters(self) -> None:
        if self.filters:
            self.filters.clear()
            self._filters_changed()

    def _filters_changed(self) -> None:
        self._refresh_filter_bar()
        self.reload_table()  # o filtro vai na consulta: acha linhas alem das carregadas

    def _refresh_filter_bar(self) -> None:
        while self.filter_chips.count():  # rotulo e botoes dos filtros; o Limpar filtros volta no fim
            widget = self.filter_chips.takeAt(0).widget()
            if widget is not self.clear_filters_button:
                widget.deleteLater()
        if self.filters:
            self.filter_chips.addWidget(QLabel(tr("filters.many" if len(self.filters) > 1 else "filters.one")))
        for position, (column, value) in enumerate(self.filters):
            text = filter_text(column, value)
            chip = QToolButton()
            chip.setText(f"{text}  ×")
            chip.setAccessibleName(tr("filters.remove_name", filter=text))
            chip.setToolTip(tr("filters.remove"))
            chip.clicked.connect(lambda _checked=False, p=position: self.remove_filter(p))
            self.filter_chips.addWidget(chip)
        self.filter_chips.addWidget(self.clear_filters_button)
        self.filters_bar.setVisible(bool(self.filters))
        self.clear_filters_action.setEnabled(bool(self.filters))

    def _apply_hidden_columns(self) -> None:
        for column, name in enumerate(self.table_model.columns):
            self.data_table.setColumnHidden(column, name in self.hidden_columns)

    def set_hidden_columns(self, names: set[str]) -> None:
        self.hidden_columns = set(names)
        self._apply_hidden_columns()
        self._apply_search()  # atualiza "N colunas ocultas" na barra de status

    def choose_columns(self) -> None:
        for open_dialog in self.findChildren(ColumnsDialog):
            if open_dialog.isVisible():  # um dialogo so, mesmo com pedido repetido
                open_dialog.raise_()
                return
        table = self.loaded_table[0] if self.loaded_table else ""
        dialog = ColumnsDialog(table, self.table_model.columns, self.hidden_columns, self)
        dialog.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose)
        dialog.hiddenChanged.connect(self.set_hidden_columns)  # vale na hora; Fechar so fecha
        dialog.open()
