# Aba Dados da janela principal: a pesquisa (esta tabela ou todas), Linhas, Colunas, as paginas e a grade da
# tabela aberta (as linhas marcadas ficam em data_marks; os filtros por valor e as colunas ocultas, em data_filters)
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

from PyQt6.QtCore import QEvent, QObject, Qt, QTimer
from PyQt6.QtGui import QFont
from PyQt6.QtWidgets import (
    QCheckBox, QComboBox, QHBoxLayout, QLabel, QLineEdit, QListWidget,
    QListWidgetItem, QSizePolicy, QStackedWidget, QToolButton, QVBoxLayout, QWidget,
)

from backend.database_tasks import TablePayload, load_table_payload
from shared.i18n import counted, num, tr
from ui import theme
from ui.table_model import TableModel
from ui.top_bar import CONTROL_HEIGHT
from ui.widgets import EditButton, FitLabel, FlowLayout, RowsCombo, TextButton, back_arrow, segmented

# linhas carregadas da tabela e do resultado SQL: 50 / 100 / 500 / 1000 / Ajustar a janela nas 4 versoes (a pesquisa
# e os filtros vao no banco, alem delas; ordenar e medir as colunas rodam na thread da tela sobre as carregadas)
ROW_LIMITS = (50, 100, 500, 1000)
FIT_ROWS = 0  # "Ajustar a janela" (dono 15/12, 1.5.4): as linhas que cabem na grade; nunca vai ao banco (_page_rows)
ROW_CHOICES = (*ROW_LIMITS, FIT_ROWS)  # a lista Linhas, Exibir > Linhas e Preferencias > Geral, nesta ordem
DEFAULT_ROWS = 100  # o padrao sem nada gravado em Preferencias > Geral
SEARCH_HEIGHT = CONTROL_HEIGHT - 2  # a busca da aba Dados: 27 px, 3 em cima e embaixo do texto, como Rust e Go (dono 17/12)


def rows_field(rows: int) -> tuple[QWidget, QLabel, QComboBox]:
    """Linhas: o rotulo e a lista 50 / 100 / 500 / 1000 / Ajustar a janela juntos numa linha (nunca quebra entre os dois),
    a lista na altura da barra de cima e em `rows`; o da aba Dados e o de Preferencias > Geral (dono 16/12: o mesmo
    controle, para a aba Geral caber na janela de 1280x800, nas 4)."""
    combo = RowsCombo()
    for limit in ROW_CHOICES:
        combo.addItem(str(limit), limit)  # sem separador (igual nas 4 versoes)
    combo.setItemText(len(ROW_LIMITS), tr("rows.fit"))
    combo.setCurrentIndex(ROW_CHOICES.index(rows))
    combo.setFixedHeight(CONTROL_HEIGHT)
    label = QLabel()
    label.setBuddy(combo)
    field = QWidget()
    row = QHBoxLayout(field)
    row.setContentsMargins(0, 0, 0, 0)
    row.addWidget(label)
    row.addWidget(combo)
    row.addStretch(1)  # numa linha mais larga (Preferencias) a lista fica na largura dela, como na aba Dados
    return field, label, combo


class _ResizeWatch(QObject):
    """Chama `changed` quando a area de uma grade muda de altura (Ajustar a janela)."""

    def __init__(self, parent: QObject, changed) -> None:
        super().__init__(parent)
        self._changed = changed

    def eventFilter(self, _watched, event) -> bool:  # noqa: N802 (Qt)
        if event.type() == QEvent.Type.Resize and event.oldSize().height() != event.size().height():
            self._changed()
        return False


class DataTab:
    """Aba Dados."""

    _sort_asked: tuple[str, bool] | None = None  # a ordem do ultimo pedido de tabela (_start_table_worker)
    _rows_asked = loaded_rows = DEFAULT_ROWS  # a escolha de Linhas do ultimo pedido de tabela e a das linhas da grade
    _page_asked = loaded_page = DEFAULT_ROWS  # as linhas pedidas no ultimo pedido e as da pagina da tela (o passo de ◀ ▶)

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
        # tabela | Todas as tabelas, Linhas e Colunas; a linha dos filtros por valor (so com filtro); a grade; a
        # linha da tabela embaixo dela. Nada mais
        self.search_edit = QLineEdit()
        self._show_search_hint()
        self._t(self.search_edit.setToolTip, "tip.search")
        self.search_edit.setClearButtonEnabled(True)
        self.search_edit.setProperty("search", True)  # os lados da busca de Go e Rust (theme.SEARCH_PAD)
        self._t(self.search_edit.setAccessibleName, "search.name")
        self._fit_search_minimum()
        self.search_edit.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        self.search_edit.textChanged.connect(self._search_edited)
        self.search_edit.returnPressed.connect(self._search_now)  # Enter: na hora, sem os 300 ms
        # pedido 100 (dono 16/12): a seta curva de voltar a lista de Todas as tabelas, dentro da busca a esquerda do X
        self.found_back: str | None = None  # o termo da lista de onde a tabela aberta veio (_set_back)
        self.found_pick = False
        self.back_button = EditButton(back_arrow, self.search_edit)
        for apply in (self.back_button.setToolTip, self.back_button.setAccessibleName):
            self._t(apply, "search.back")
        self.back_button.clicked.connect(self.back_to_found)
        scope, self.scope_buttons = segmented(self.scope_actions.values())  # Tabela atual | Todas as tabelas
        self._t(scope.setAccessibleName, "scope.name")
        # Linhas carregadas da tabela (e do resultado SQL): 50 / 100 / 500 / 1000 / Ajustar a janela; comeca no padrao
        # de Preferencias > Geral
        rows, self.limit_label, self.limit_combo = rows_field(self.default_rows())
        self._t(self.limit_combo.setAccessibleName, "rows.name")
        self._t(self.limit_combo.setToolTip, "tip.rows")
        self._t(lambda text: self.limit_combo.setItemText(len(ROW_LIMITS), text), "rows.fit")
        self.limit_combo.currentIndexChanged.connect(self.reload_table)
        # Ajustar a janela: outra altura da grade (janela, Log, divisoria) refaz a pagina com as linhas que cabem
        self.fit_timer = QTimer(self, singleShot=True, interval=150, timeout=self._fit_to_window)
        self.data_rows = self.terms_rows = 0  # as linhas pedidas na ultima carga da tabela e da Pesquisa Avancada
        self.fit_watch = _ResizeWatch(self, lambda: self.limit_combo.currentData() == FIT_ROWS and self.fit_timer.start())
        self._t(self.limit_label.setText, "rows.label")
        self.columns_button = TextButton()
        self.columns_button.setDefaultAction(self.columns_action)
        # dono 05/12 (item 9): a caixa Linhas tinha 26 px entre vizinhos de 28; a linha toda na altura da barra de cima
        # (a lista Linhas ja vem nela de rows_field)
        for widget in (self.search_edit, *self.scope_buttons, self.columns_button):
            widget.setFixedHeight(CONTROL_HEIGHT)
        self.search_edit.setFixedHeight(SEARCH_HEIGHT)  # dono 17/12, tudo pelo Rust: a busca 2 px mais baixa, no meio da linha
        # janela estreita (720 px) igual ao Go: a barra quebra a linha, nada cortado nem escondido; o campo de busca
        # estica (sem maximo) e nunca fica menor que 160 px. Padronizar 16/12 (decisao 13, Rust): os vaos do .table-bar e
        # AREA_GAP das abas ate ela e dela ate a grade (o layout soma TIGHT embaixo)
        bar = FlowLayout(spacing=theme.BAR_GAPS[0], line_spacing=theme.BAR_GAPS[1])
        bar.setContentsMargins(0, theme.AREA_GAP, 0, theme.AREA_GAP - theme.TIGHT)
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
        self.filter_chips.setContentsMargins(0, 0, 0, theme.AREA_GAP - theme.TIGHT)  # AREA_GAP ate a grade, como a barra
        self.filter_chips.addWidget(self.clear_filters_button)
        self.filters_bar.hide()

        # pesquisa em todas as tabelas: lista "TABELA (linhas encontradas)" no lugar da grade; escolher uma abre
        # essa tabela com a mesma pesquisa
        self.found_list = QListWidget()
        self.found_list.setProperty("found", True)  # a folha: a escolhida com o destaque do tema
        self.found_list.setAlternatingRowColors(True)  # listras como no Go e no Rust (revisao 07/12)
        self._t(self.found_list.setAccessibleName, "search.found_name")
        self.found_list.itemClicked.connect(self.open_found_table)
        self.found_list.itemActivated.connect(self.open_found_table)  # Enter
        self.data_stack = QStackedWidget()
        self.data_stack.addWidget(self.data_table)
        self.data_stack.addWidget(self.found_list)

        self.data_page = QWidget()
        layout = QVBoxLayout(self.data_page)
        layout.setContentsMargins(0, 0, 0, 0)
        # barra da tabela embaixo da grade: linhas mostradas / encontradas / na tabela ou busca global
        self.info_label = FitLabel()  # janela estreita: quebra a linha, nada cortado
        self.info_label.setContentsMargins(0, 0, 6, 0)
        self.info_label.setText("")
        self._copy_menu_on(self.info_label)
        # a direita, so com linhas marcadas: "So as marcadas" (= Exibir > So as linhas marcadas)
        self.only_marked_box = QCheckBox()
        self._t(self.only_marked_box.setText, "mark.only")
        self.only_marked_box.setContentsMargins(0, 0, 6, 0)
        self.only_marked_box.toggled.connect(self.set_only_marked)
        self.only_marked_box.hide()
        # paginas: ◀ ▶ (Anterior / Proxima), desabilitados na ponta; dono 10/12: da altura da linha de baixo (o texto +
        # TIGHT) e do tamanho das setas das outras 3, nao mais como os outros botoes da aba
        self.page_buttons: list[QToolButton] = []
        for text, key, step in (("◀", "page.prev", -1), ("▶", "page.next", 1)):
            button = QToolButton()
            button.setText(text)
            button.setFont(QFont(theme.ARROW_FONT))
            self._t(button.setToolTip, key)
            self._t(button.setAccessibleName, key)
            button.clicked.connect(lambda _checked=False, s=step: self.go_page(s))
            button.setFixedSize(*theme.PAGE_BUTTON)
            button.setEnabled(False)
            self.page_buttons.append(button)
        self.info_row = QHBoxLayout()
        self.info_row.setContentsMargins(0, 0, 0, 0)  # o spacing (TIGHT) e o vao fixo ate a grade; nada embaixo da linha
        self.info_row.addWidget(self.info_label, 1000)  # ate a largura do texto (nunca cortado; estreita: quebra)
        self.info_row.addStretch(1)
        self.info_row.addWidget(self.only_marked_box)
        for button in self.page_buttons:
            self.info_row.addWidget(button)

        layout.setSpacing(theme.TIGHT)
        layout.addLayout(bar)
        layout.addWidget(self.filters_bar)
        layout.addWidget(self.data_stack)
        layout.addLayout(self.info_row)
        return self.data_page

    def _show_search_hint(self) -> None:
        # dono 16/12 (pedido 101): a dica diz onde a busca vale: "Pesquisar na tabela atual NOME" ou "Pesquisar em
        # todas as tabelas" (era "Pesquisar na tabela inteira" nos dois)
        everywhere = self.scope_actions["all"].isChecked()
        table = self.view_table or ""
        self.search_edit.setPlaceholderText(tr("search.placeholder_all") if everywhere else tr("search.placeholder_table", table=table).strip())

    def _fit_search_minimum(self) -> None:
        # nunca menor que as dicas sem o nome da tabela (nada cortado) nem que 160 px; acima disso estica com a janela.
        # shortcut: a table name longer than the free width is cut at the right in a narrow window; measure it too if
        # the owner wants the box to grow
        metrics = self.search_edit.fontMetrics()
        hints = (tr("search.placeholder_all"), tr("search.placeholder_table", table=""))
        self.search_edit.setMinimumWidth(max(160, *(metrics.horizontalAdvance(h) + 40 for h in hints)))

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
        # logo depois de outra altura em Ajustar a janela (antes da recarga de 150 ms) o passo pulava linhas (PR 35, A,
        # como Rust e Zig): o ▶ comeca logo depois da ultima linha da tela (a pagina da tela) e o ◀ termina logo antes da
        # primeira, com as linhas que cabem agora
        self.page_offset = max(0, self.loaded_offset + (self.loaded_page if step > 0 else -self._page_rows(self.data_table)))
        self.on_table_selected(self._table_of(item))
        self._start_table_worker()

    def default_rows(self) -> int:
        """Linhas de Preferencias > Geral (50, 100, 500, 1000 ou FIT_ROWS); 100 sem nada gravado ou com outro valor."""
        try:
            rows = int(self.settings.value("rows", DEFAULT_ROWS))
        except (TypeError, ValueError):
            return DEFAULT_ROWS
        return rows if rows in ROW_CHOICES else DEFAULT_ROWS

    def set_default_rows(self, rows: int) -> None:
        # Preferencias > Geral: grava e ja vale (a lista Linhas e Exibir > Linhas vao junto)
        self.settings.setValue("rows", rows)
        self.limit_combo.setCurrentIndex(ROW_CHOICES.index(rows))

    def _page_rows(self, view) -> int:
        """As linhas de uma pagina: as de Linhas ou, em Ajustar a janela, as que cabem inteiras na grade (ao menos 1;
        a ultima pode sair cortada quando a barra de rolagem de baixo aparece)."""
        limit = self.limit_combo.currentData()
        return limit if limit != FIT_ROWS else max(1, view.viewport().height() // view.verticalHeader().defaultSectionSize())

    def _fit_to_window(self) -> None:
        # Ajustar a janela com a grade de outra altura: a pagina com as linhas que cabem agora, a partir da que tem a 1a
        # linha da tela (a tabela e a grade da Pesquisa Avancada; o SQL mede no Executar)
        item, rows = self.table_list.currentItem(), self._page_rows(self.data_table)
        if item is not None and self.loaded_table is not None and rows != self.data_rows:
            # a pagina da tela so vale para a tabela da tela: outra ainda carregando abre na pagina 1 (PR 35; R e Z)
            same = self._table_of(item) == self.loaded_table[0]
            self.page_offset = self.loaded_offset // rows * rows if same else 0
            self.on_table_selected(self._table_of(item))
            self._start_table_worker()
        if self.terms_shown and self._page_rows(self.terms_table) != self.terms_rows:
            self._show_term_table(self._term_table())

    def _search_edited(self) -> None:
        # o termo mudou: a busca em todas as tabelas ainda rodando para na proxima tabela e o resultado dela nao
        # aparece (chegaria antes dos 300 ms); a nova sai 300 ms depois da ultima tecla. Outro termo tira a seta de voltar
        self._found_request += 1
        self.search_timer.start()
        if self.search_edit.text() != self.found_back:
            self._set_back(None)

    def _set_back(self, term: str | None) -> None:
        # pedido 100: a seta de voltar a lista de Todas as tabelas so aparece enquanto a tabela aberta veio dela, em Tabela
        # atual e com o mesmo termo na caixa; outro termo, outro escopo, outra tabela, outro arquivo, F5 ou Fechar a tiram.
        # found_pick: a tabela da lista ainda nao chegou; se falhar, a lista volta (_on_table_error, R4-3)
        self.found_back = term
        self.found_pick = term is not None
        self.back_button.setVisible(term is not None)

    def back_to_found(self) -> None:
        """A seta de voltar (pedido 100): Todas as tabelas, a caixa com o termo da lista e a lista de novo (pesquisada
        outra vez no banco: o mesmo resultado)."""
        term = self.found_back or ""
        if self.back_button.hasFocus():
            self.search_edit.setFocus()  # a seta some: o foco fica na busca, nao pula para longe
        self.scope_actions["all"].setChecked(True)
        self.search_edit.setText(term)
        self._scope_changed()

    def _search_now(self) -> None:
        """Pesquisa da aba Data (300 ms depois da ultima tecla, ou ao trocar o escopo): na tabela aberta, no banco
        (tabela inteira), ou em todas as tabelas (lista no lugar da grade)."""
        self.search_timer.stop()
        self._found_request += 1  # pesquisa em todas as tabelas ainda rodando: o resultado dela e descartado
        self.found_list.clear()
        self._found_summary = None
        everywhere = self.scope_actions["all"].isChecked() and bool(self.search_edit.text().split())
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
        # Tabela atual | Todas as tabelas (e o escopo padrao): com a busca vazia a grade e a mesma nos dois, a pagina
        # fica e nada recarrega (a digitacao agendada continua); com termo, outra pesquisa (pagina 1), igual nas 4
        self._set_back(None)
        self._show_search_hint()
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
        # listado, igual nas 4 versoes); o escopo volta para esta tabela, com a seta de voltar a lista (pedido 100)
        self.scope_actions["table"].setChecked(True)
        self.filters.clear()
        self._refresh_filter_bar()
        found = self._table_item(item.data(Qt.ItemDataRole.UserRole))
        if found is not None:
            self.table_list.setCurrentItem(found)
        self._search_now()
        self._set_back(self.search_edit.text())

    def on_table_selected(self, table_name: str):
        # Chamado quando usuario seleciona tabela na lista
        # !T: Loads table data and displays in QTableView
        if not table_name or self.manager is None:
            return

        if table_name != self.view_table:
            self._set_back(None)  # outra tabela: a aberta nao veio mais da lista de Todas as tabelas (pedido 100)
            shown = self.loaded_table[0] if self.loaded_table else None
            if self.view_table is not None and self.view_table == shown:  # saindo da tabela da grade: guardada
                self.left_view = (shown, list(self.filters), set(self.hidden_columns), self.data_sort,
                                  self.only_marked_action.isChecked(), self.page_offset)
            self._reset_view(table_name)  # trocar de tabela limpa os filtros e mostra todas as colunas
        self.pending_table_name = table_name
        self.loading_name = table_name  # "Carregando" so depois de 1 s (_show_busy)
        self.table_load_timer.start()

    def _show_busy(self) -> None:  # busy_timer: a tabela, a pagina ou a tabela da Pesquisa Avancada passou de 1 s
        if self._busy:
            self.progress.show()
            for label, name in ((self.info_label, self.loading_name), (self.terms_info, self.terms_loading)):
                if name:
                    self._set_message(label, tr("status.loading_table", table=name), log=False)

    def _start_table_worker(self) -> None:
        self.table_load_timer.stop()
        if self.manager is None or not self.pending_table_name:
            return

        manager = self.manager
        table_name = self.pending_table_name
        limit = self.data_rows = self._page_asked = self._page_rows(self.data_table)
        self._rows_asked = self.limit_combo.currentData()  # Ajustar a janela fica FIT_ROWS, nao as linhas medidas
        filters = list(self.filters)
        search = self.search_edit.text()
        marked = list(self.marks.get(table_name, ()))
        only_marked = self.only_marked_action.isChecked() and bool(marked)
        offset = self.page_offset
        sort = self._sort_asked = self.data_sort  # a ordem deste pedido (o ultimo; a resposta de outro e descartada)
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

        self.found_pick = False  # a tabela da lista abriu: a falha de uma recarga dela fica com a seta (R4-3)
        payload: TablePayload
        self.loaded_only_marked, payload = result  # type: ignore[misc]
        schema = payload["schema"]
        self.table_model.marks = self.marks.setdefault(payload["table_name"], set())
        self.table_model.first_row = payload["offset"] + 1
        self.table_model.set_rows(
            payload["rows"],
            [column["column_name"] for column in schema],
            [f"{column['column_name']}: {column['column_type']}" for column in schema],
        )
        # o Schema so se refaz com outra tabela: outra pagina, ordem ou filtro mantem as ocultas e larguras dele (dono 14/12);
        # a mesma tabela com outras colunas no arquivo (F5) refaz as linhas e fica com as ocultas e larguras, como nas outras 3
        # fit_widths: a lista saiu desta tabela depois da ultima carga (A, B e A antes de B chegar): comeca de novo, como
        # G, R e Z (revisao 15/12)
        same_table = not self.fit_widths and payload["table_name"] == (self.loaded_table or ("",))[0]
        new_schema = not same_table or schema != self.loaded_schema
        layout = self._layout_of(self.schema_table) if same_table and new_schema else None
        self.loaded_schema = schema
        self._show_sort()
        if new_schema:
            self._show_schema()  # o reset do modelo volta as larguras ao padrao: as da mesma tabela voltam abaixo
            if layout is not None:
                self._set_layout(self.schema_table, layout)
        self.loaded_table = (payload["table_name"], payload["total_rows"])
        self.loaded_manager = self.manager
        self.loaded_shown = payload["shown"]
        self.loaded_offset = payload["offset"]
        self.matched_rows = payload["matched_rows"]
        self.loaded_filters = list(payload["filters"])  # os da consulta que deu esta contagem
        self.loaded_search = payload["search"]
        self.loaded_sort = self._sort_asked  # a do pedido que chegou: o _reset_view de outra tabela zera data_sort antes (revisao 16/12)
        self.loaded_rows, self.loaded_page = self._rows_asked, self._page_asked

        # o Schema volta para a ordem do backend; a aba Dados guarda a ordem pedida (feita no banco, data_sort)
        self.schema_table.sortByColumn(-1, Qt.SortOrder.AscendingOrder)
        self.loading_name = ""
        # dono 07/12: outra pagina nao muda a largura: a aba Dados mede so quando a tabela abre (fit_widths)
        for view in [self.data_table] * self.fit_widths + [self.schema_table] * (not same_table):
            self._fit_columns(view)
        self.fit_widths = False
        self._place_mark_column()
        self._apply_hidden_columns()  # o reset do modelo mostra todas: oculta de novo as escolhidas
        self._apply_search()
        self._update_export_actions()

    def _on_table_error(self, request_id: int, message: str) -> None:
        if request_id == self._table_request:
            picked = self.found_pick  # a tabela clicada na lista de Todas as tabelas nao abriu (R4-3, abaixo)
            self.loading_name = ""
            self.data_rows = 0  # as linhas pedidas nao vieram: o proximo Ajustar a janela tenta de novo, mesmo na mesma altura (PR 35)
            self._set_message(self.status_label, tr("status.table_error", message=message), error=True)
            # a lista volta para a tabela da grade (sem carregar): o clique na que falhou tenta de novo, como o Zig
            # (revisao 15/12). As linhas do banco anterior (F5 em que a tabela aberta agora falha) saem e nenhuma fica
            # escolhida, como G, R e Z; a tabela da grade fica com o que o clique na outra tirou (revisao 16/12)
            failed = self.view_table
            if self.loaded_table and self.loaded_manager is not self.manager:
                self.loaded_table, self.loaded_schema = None, []
                self.table_model.set_rows([])
                self.schema_model.set_rows([])
            shown = self.loaded_table[0] if self.loaded_table else None
            self.view_table = shown
            if shown is None or failed != shown:
                self._set_back(None)  # a tabela da lista nao abriu: a da grade nao veio dela (pedido 100)
                back = self.left_view if self.left_view and self.left_view[0] == shown else (None, [], set(), None, False, 0)
                _, filters, hidden, self.data_sort, only_marked, self.page_offset = back
                self.filters[:] = filters
                self.hidden_columns.clear()
                self.hidden_columns |= hidden
                self.fit_widths = shown is None  # a grade nao saiu desta tabela: o proximo Linhas fica com ela
                self._show_sort()
                self._check_only_marked(only_marked)
                self._refresh_filter_bar()
                self._apply_hidden_columns()
            else:  # a mesma tabela da tela falhou (ordem, pagina, filtro, pesquisa): volta o que as linhas dela tem (PR 35)
                self.filters[:] = self.loaded_filters
                self.data_sort, self.page_offset = self.loaded_sort, self.loaded_offset
                self._show_sort()
                self._check_only_marked(self.loaded_only_marked)
                self._refresh_filter_bar()
            if shown is not None and self.limit_combo.currentData() != self.loaded_rows:
                # Linhas volta a escolha das linhas da tela sem recarregar nem gravar (Exibir > Linhas e a Pesquisa
                # Avancada seguem): a proxima pagina anda o tamanho delas e nao pula linhas (OC-2, revisao 16/12)
                self.limit_combo.currentIndexChanged.disconnect(self.reload_table)
                self.limit_combo.setCurrentIndex(ROW_CHOICES.index(self.loaded_rows))
                self.limit_combo.currentIndexChanged.connect(self.reload_table)
            # a caixa volta para a pesquisa da tela so em Tabela atual: em Todas as tabelas com termo ela e da lista
            # (revisao 16/12, como o Zig), e com a tabela da lista que nao abriu tambem
            listed = picked or (self.scope_actions["all"].isChecked() and bool(self.search_edit.text().split()))
            if shown is not None and not listed and self.search_edit.text() != self.loaded_search:
                self.search_timer.stop()
                self.search_edit.blockSignals(True)
                self.search_edit.setText(self.loaded_search)
                self.search_edit.blockSignals(False)
            self.table_list.blockSignals(True)
            self.table_list.setCurrentItem(self._table_item(shown) if shown else None)
            self.table_list.blockSignals(False)
            self._apply_search()  # sai o "Carregando": a barra da tabela volta para a tabela que esta na grade
            self._update_export_actions()  # sem tabela na grade (F5): Colunas, marcar e exportar desligam (PR 35)
            if picked:  # spec A46 R4-3, como Rust e Zig: Todas as tabelas e a lista de novo (pesquisada outra vez), sem a seta
                self.scope_actions["all"].setChecked(True)
                self._scope_changed()

    def _apply_search(self) -> None:
        # barra da tabela (aba Data) e colunas ocultas (barra de baixo); pesquisa e filtros ja vieram aplicados da
        # consulta ao banco
        self.show_hidden_count()
        self._show_search_hint()
        if self.loaded_table is None:
            self.data_table.empty_text = ""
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
        message = (tr("page.row" if first == last else "page.rows", **values) if self.loaded_shown
                   else counted("status.showing", 0, table=table, loaded=num(0)))  # "T: mostrando 0 de 0 linhas"
        if narrowed:
            message += counted("page.found", count)
        marked = len(self.marks.get(table, ()))
        if marked:
            message += counted("mark.count", marked)
        self._set_message(self.info_label, message, log=False)
        self.data_table.empty_text = tr("empty.no_match" if narrowed or self.loaded_only_marked else "empty.no_rows")
        self.data_table.viewport().update()
        self.only_marked_box.setVisible(bool(marked))
        # ◀ desabilitado na primeira pagina; ▶ na ultima (e as duas com "So as marcadas", que nao tem paginas)
        self.page_buttons[0].setEnabled(self.loaded_offset > 0 and not self.loaded_only_marked)
        self.page_buttons[1].setEnabled(last < count and not self.loaded_only_marked)

    def _show_sort(self) -> None:
        """A seta de ordenar no titulo da coluna ordenada, achada pelo NOME (F5 com o arquivo mudado: a coluna mudou de lugar)."""
        name, descending = self.data_sort or ("", False)
        header, columns = self.data_table.horizontalHeader(), self.table_model.columns
        header.blockSignals(True)
        header.setSortIndicator(columns.index(name) if name in columns else -1, Qt.SortOrder.DescendingOrder if descending else Qt.SortOrder.AscendingOrder)
        header.blockSignals(False)

    def _reset_view(self, table_name: str | None) -> None:
        self.view_table, self.fit_widths = table_name, True  # outra tabela se ajusta (pagina pedida antes)
        self.filters.clear()
        self.hidden_columns.clear()
        self.data_sort = None  # outra tabela: a ordem dela
        self._show_sort()
        self._check_only_marked(False)  # "So as marcadas" vale para a tabela em que foi ligado (marcas por tabela)
        self.page_offset = 0  # outra tabela (ou outro arquivo): pagina 1
        self._refresh_filter_bar()
        self._show_search_hint()  # a dica segue a tabela no clique, antes de ela chegar, como G, R e Z (PR 35)
