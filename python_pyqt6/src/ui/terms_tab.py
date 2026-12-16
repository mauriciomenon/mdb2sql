# Aba Pesquisa Avancada da janela principal (BRIEF 22, mockup v8): a caixa dos termos, Limpar e Pesquisar, o resumo,
# as tabelas com acerto e a grade da escolhida, Preferencias... da pesquisa, Copiar Dados e os nao encontrados
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

from typing import Callable

from PyQt6.QtCore import QPoint, QSize, Qt
from PyQt6.QtGui import QGuiApplication
from PyQt6.QtWidgets import (
    QFrame, QHBoxLayout, QLabel, QLayout, QListWidget, QListWidgetItem, QPlainTextEdit, QPushButton, QScrollArea,
    QSizePolicy, QSplitter, QVBoxLayout, QWidget,
)

from backend.terms import not_found, parse_terms, search_terms, table_hits, term_lines
from shared.i18n import counted, num, tr
from shared.tsv import rows_to_tsv
from ui.dialogs import TermsPreferences, emphasize
from ui.table_model import TableModel
from ui.widgets import FaintLine, FlowLayout

# dono 13/12: pesquisa (termos), achou (resultado) e nao achou dividem a altura da aba em partes iguais, crescem e
# encolhem juntas com a janela e cada uma para em 80 px (abaixo disso a aba rola), as 4
BOX_MIN = 80


class ShareEdit(QPlainTextEdit):
    """Caixa de texto que pede so os 80 px: o layout reparte a altura pelo peso (stretch), nao pela altura propria."""

    def sizeHint(self) -> QSize:  # noqa: N802 (Qt)
        return QSize(super().sizeHint().width(), BOX_MIN)


class ResultArea(QSplitter):
    """A lista e a grade do resultado (achou): uma das 3 caixas, com os mesmos 80 px de minimo e de pedido."""

    def minimumSizeHint(self) -> QSize:  # noqa: N802 (Qt)
        return QSize(super().minimumSizeHint().width(), BOX_MIN)

    def sizeHint(self) -> QSize:  # noqa: N802 (Qt)
        return QSize(super().sizeHint().width(), BOX_MIN)


class Divider(FaintLine):
    """Linha tenue entre duas das 3 caixas: arrastar passa altura de uma para a outra (cada uma com 80 px no minimo);
    o peso de cada caixa vira a altura dela, e a janela as faz crescer e encolher juntas."""

    def __init__(self, layout: QVBoxLayout, boxes: list[QWidget], above: int) -> None:
        super().__init__(4)
        self.setCursor(Qt.CursorShape.SplitVCursor)
        self.layout_, self.boxes, self.above, self.start = layout, boxes, above, None

    def mousePressEvent(self, event) -> None:  # noqa: N802 (Qt)
        self.start = event.globalPosition().y() if event.button() == Qt.MouseButton.LeftButton else None

    def mouseReleaseEvent(self, _event) -> None:  # noqa: N802 (Qt)
        self.start = None

    def mouseMoveEvent(self, event) -> None:  # noqa: N802 (Qt)
        if self.start is None:
            return
        heights, a = [box.height() for box in self.boxes], self.above
        dy = max(BOX_MIN - heights[a], min(round(event.globalPosition().y() - self.start), heights[a + 1] - BOX_MIN))
        heights[a], heights[a + 1], self.start = heights[a] + dy, heights[a + 1] - dy, self.start + dy
        for box, height in zip(self.boxes, heights):
            self.layout_.setStretchFactor(box, height)


class TermsTab:
    """Aba Pesquisa Avancada."""

    def _create_terms_page(self) -> QWidget:
        # Pesquisa Avancada (BRIEF 22, mockup v8), de cima para baixo: o rotulo e a caixa dos termos; "N linhas de
        # entrada" | Limpar Pesquisar; linha tenue; o resumo, as tabelas com acerto e a grade da escolhida, "mostrando";
        # Preferencias... | Exportar... Copiar Dados Salvar; linha tenue; os nao encontrados e Copiar embaixo a direita.
        # A aba rola quando nao cabe; nada rola sozinho
        self.terms_label = QLabel()
        self._t(self.terms_label.setText, "terms.label")
        self.terms_label.setMinimumHeight(20)  # mockup v8: rotulo de 20 px, a caixa 6 px abaixo
        self.terms_label.setWordWrap(True)  # 1.5.0: uma linha a 1280; na janela estreita quebra, nada cortado
        self.terms_edit = ShareEdit()
        self._t(self.terms_edit.setPlaceholderText, "terms.hint")
        self._t(self.terms_edit.setAccessibleName, "tab.terms")
        self.terms_edit.textChanged.connect(self._count_terms)
        # BRIEF 21: na caixa, Enter pesquisa e Ctrl+Enter quebra a linha (eventFilter)
        self.terms_edit.installEventFilter(self)

        # botoes do mesmo tamanho (_size_buttons); em destaque so Pesquisar, Salvar e o Copiar dos nao encontrados
        self.terms_clear_button = self._button("terms.clear", lambda: (self.terms_edit.clear(), self._clear_terms()))
        self.terms_run_button = self._button("terms.search_button", self.run_terms, main=True)
        self.terms_count = QLabel()
        self.terms_count.setWordWrap(True)  # com o modo ativo ao lado, na janela estreita quebra em vez de empurrar
        for action in (*self.match_actions.values(), *self.terms_scope_actions.values()):
            action.toggled.connect(lambda _on: self._count_terms())  # o modo ativo ao lado da contagem
        bar = QHBoxLayout()
        bar.addWidget(self.terms_count, 1)
        bar.addWidget(self.terms_clear_button)
        bar.addWidget(self.terms_run_button)
        # o resumo e a primeira linha da area do resultado
        self.terms_summary = QLabel()
        self._copy_menu_on(self.terms_summary)
        # tabelas com acerto "tabela (n)" (como a busca em todas as tabelas) e a grade da escolhida
        self.terms_found = QListWidget()
        self.terms_found.setAlternatingRowColors(True)  # listras como as outras listas
        self._t(self.terms_found.setAccessibleName, "search.found_name")
        self.terms_found.currentItemChanged.connect(
            lambda item, _previous: self._show_term_table(item.data(Qt.ItemDataRole.UserRole) if item else "")
        )
        self.terms_found.itemSelectionChanged.connect(self._sync_term_table)
        self.terms_model = TableModel(self)
        self.terms_model.set_null_text(tr("grid.null") if self.show_null_action.isChecked() else "")
        self.terms_proxy, self.terms_table = self._create_table_view(self.terms_model, "a11y.terms")
        self.terms_info = QLabel()
        self._copy_menu_on(self.terms_info)
        results = self.terms_results = ResultArea(Qt.Orientation.Horizontal)
        results.addWidget(self.terms_found)
        results.addWidget(self.terms_table)
        results.setStretchFactor(1, 1)
        results.setSizes([220, 900])  # 1.5.3: a lista dos encontrados com 220 px e 8 px ate a grade, como Go, Rust e Zig
        results.setHandleWidth(8)
        for label in (self.terms_summary, self.terms_info):
            label.setWordWrap(True)  # janela estreita: quebra a linha, nada cortado (como a aba Dados)
        self.limit_combo.currentIndexChanged.connect(lambda _index: self._show_term_table(self._term_table()))

        # linha das acoes do resultado: Preferencias... a esquerda; Exportar... (os 4 formatos do relatorio = Exportar >
        # Relatorio da Pesquisa Avancada), Copiar Dados e Salvar (Excel direto) a direita, num grupo que estica: na
        # janela estreita (720 px) o grupo desce para a linha de baixo em vez de cortar botoes ou rolar para o lado
        self.terms_prefs_button = self._button("terms.preferences", self.show_terms_preferences)
        self.terms_export_button = self._button("button.export", lambda: self.terms_button_menu.popup(
            self.terms_export_button.mapToGlobal(QPoint(0, self.terms_export_button.height()))))
        self.terms_copy_rows_button = self._button("terms.copy_rows", self.copy_term_hits)
        self.terms_save_button = self._button("button.save", lambda: self.export_terms_as(".xlsx"), main=True)
        right = QWidget()
        right.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        row = QHBoxLayout(right)
        row.setContentsMargins(0, 0, 0, 0)
        row.addStretch(1)
        for button in (self.terms_export_button, self.terms_copy_rows_button, self.terms_save_button):
            row.addWidget(button)
        actions = FlowLayout()
        actions.addWidget(self.terms_prefs_button)
        actions.addWidget(right)

        # nao encontrados: texto so leitura, copiavel, um termo por linha, na ordem colada; Copiar embaixo a direita
        self.not_found_title = QLabel()
        self.not_found_edit = ShareEdit()
        self.not_found_edit.setReadOnly(True)
        self._not_found_selectable(False)
        self.not_found_copy = self._button("action.copy", lambda: QGuiApplication.clipboard().setText(
            self.not_found_edit.toPlainText()), main=True)
        copy_row = QHBoxLayout()
        copy_row.addStretch(1)
        copy_row.addWidget(self.not_found_copy)

        content = QWidget()
        layout = QVBoxLayout(content)
        # mockup v8: 15 px entre as abas e o rotulo (a linha de 1 px embaixo das abas + 14)
        layout.setContentsMargins(0, 15, 0, 8)
        layout.setSpacing(6)
        # a linha tenue (a divisoria) com 4 px vazios de cada lado: 10 px ate o vizinho, com o espacamento de 6
        boxes = [self.terms_edit, results, self.not_found_edit]
        self.terms_dividers = [Divider(layout, boxes, 0), Divider(layout, boxes, 1)]
        for item in (self.terms_label, self.terms_edit, bar, self.terms_dividers[0], self.terms_summary, results,
                     self.terms_info, actions, self.terms_dividers[1], self.not_found_title, self.not_found_edit, copy_row):
            if isinstance(item, QLayout):
                layout.addLayout(item)
            elif item in boxes:
                item.setMinimumHeight(BOX_MIN)
                layout.addWidget(item, 1)
            else:
                layout.addWidget(item)
        self.terms_page = QScrollArea()
        self.terms_page.setWidgetResizable(True)
        self.terms_page.setFrameShape(QFrame.Shape.NoFrame)
        self.terms_page.setWidget(content)
        self._show_terms_summary()  # comeca vazia; as acoes ainda nao existem (_clear_terms as atualiza)
        return self.terms_page

    def _button(self, key: str, slot: Callable[[], object], main: bool = False) -> QPushButton:
        # botao da Pesquisa Avancada; main = a acao em destaque (emphasize)
        button = QPushButton()
        self._t(button.setText, key, plain=True)
        button.clicked.connect(lambda _checked=False: slot())
        button.setAutoDefault(False)
        if main:
            emphasize(button)
        return button

    def terms_options(self) -> dict:
        """As preferencias desta pesquisa (comecam nos padroes; o botao Preferencias... muda so ate fechar o app)."""
        return {"match": "contains" if self.match_actions["contains"].isChecked() else "whole",
                "scope": "all" if self.terms_scope_actions["all"].isChecked() else "table", **self.terms_ignore}

    def set_terms_options(self, values: dict) -> None:
        self.match_actions[values["match"]].setChecked(True)
        self.terms_scope_actions[values["scope"]].setChecked(True)
        self.terms_ignore = {key: bool(values[key]) for key in ("ignore_blank", "ignore_dash")}
        self._count_terms()  # as linhas ignoradas mudam a contagem e o Pesquisar

    def show_terms_preferences(self) -> None:
        box = TermsPreferences(self.terms_options(), self)
        box.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose)
        box.accepted.connect(lambda: self.set_terms_options(box.options.values()))
        box.open()

    def _focus_terms(self) -> None:
        self.tabs.setCurrentWidget(self.terms_page)
        self.terms_edit.setFocus()

    def _terms(self) -> tuple[list[str], int]:
        # os termos da caixa com as preferencias desta pesquisa (linha em branco / so "-": BRIEF 22); lidos de novo so
        # quando o texto ou as Preferencias mudam (as acoes perguntam a cada troca de aba, tabela ou marca)
        text = self.terms_edit.toPlainText()
        key = (text, tuple(sorted(self.terms_ignore.items())))
        if self._terms_cache[0] != key:
            self._terms_cache = (key, parse_terms(text, **self.terms_ignore))
        return self._terms_cache[1]

    def _count_terms(self) -> None:
        # "10 linhas de entrada": as linhas da caixa, enquanto o texto muda; nao muda com as Preferencias (BRIEF 22).
        # Depois, o modo ativo (1.5.0): "· Valor inteiro · Todas as tabelas", na hora com as Preferencias e o idioma
        options = self.terms_options()
        self.terms_count.setText(tr("terms.mode", lines=counted("terms.lines", len(term_lines(self.terms_edit.toPlainText()))),
                                    match=tr(f"terms.{options['match']}"), scope=tr(f"scope.{options['scope']}")))
        self._update_run_actions()

    def _update_run_actions(self) -> None:
        # Executar SQL desligado na aba Termos (como nas outras 3); Pesquisar termos so nela
        terms_tab = self.tabs.currentWidget() is self.terms_page
        scope_ok = self.terms_scope_actions["all"].isChecked() or self.loaded_table is not None
        ready = self.manager is not None and self._opening is None and bool(self._terms()[0]) and scope_ok
        # sem banco, abrindo outro (rodava no de antes) ou sem SQL na caixa: nada a rodar (como no Tauri)
        sql_ok = self.manager is not None and self._opening is None and bool(self.sql_edit.toPlainText().strip())
        self.run_sql_action.setEnabled(not terms_tab and sql_ok)
        self.sql_run_button.setEnabled(sql_ok)
        self.run_terms_action.setEnabled(terms_tab and ready)
        self.terms_run_button.setEnabled(ready)
        self.terms_clear_button.setEnabled(bool(self.terms_edit.toPlainText()) or self.terms_result is not None)
        # Exibir > Colunas... so na aba Dados com uma tabela (dono 15/12, como o Go); as outras grades: clique direito
        self.columns_action.setEnabled(self.tabs.currentWidget() is self.data_page and self.loaded_table is not None)

    def run_terms(self) -> None:
        """Pesquisar termos: cada termo da caixa em todas as colunas das tabelas do escopo, no motor, com progresso e
        Cancelar; o resultado anterior sai na hora (nunca aparece um resultado velho)."""
        terms, _repeated = self._terms()
        if self.manager is None or not terms or self._job is not None or self._opening is not None:
            return
        only = None if self.terms_scope_actions["all"].isChecked() else self.loaded_table[0] if self.loaded_table else ""
        if only is None:
            tables = [table for table in self.table_names() if self.table_counts.get(table) != 0]  # vazias: nada
        else:
            tables = [only] if only else []
        self._clear_terms()
        self._update_export_actions()  # sem resultado (cancelada ou com erro): relatorio e copiar desabilitados
        if not tables:
            return
        manager, contains = self.manager, self.match_actions["contains"].isChecked()

        def progress(report):
            return lambda done, total, table: report(done, total, tr(
                "terms.progress", done=num(done + 1), total=num(total), table=table) if table else "")

        # cancelada: o aviso "Pesquisa cancelada" na barra (decisao 9, igual nas 4)
        self._start_job(tr("terms.run"), tr("terms.progress", done=num(1), total=num(len(tables)), table=tables[0]),
                        lambda report, cancel: {**search_terms(manager, terms, contains, tables, progress(report), cancel),
                                                "only": only},
                        self._on_terms_done, tr("terms.cancelled"))

    def _on_terms_done(self, result: object) -> None:
        self.terms_result = result  # type: ignore[assignment]
        for table, _counts in self.terms_result["hits"]:  # type: ignore[index]
            # linhas achadas, cada uma uma vez: as que a grade, a copia e o relatorio trazem
            item = QListWidgetItem(tr("search.found_item", table=table, count=num(self.terms_result["rows"][table])))
            item.setData(Qt.ItemDataRole.UserRole, table)
            self.terms_found.addItem(item)
        self._show_terms_summary()
        self._update_export_actions()
        if self.terms_found.count():
            self.terms_found.setCurrentRow(0)  # a primeira ja escolhida

    def _show_terms_summary(self) -> None:
        result = self.terms_result
        if result is None:
            self.terms_summary.clear()
            self.not_found_title.setText(tr("terms.not_found", count=num(0)))
            self.not_found_copy.setEnabled(False)
            return
        missing = not_found(result)
        rows = sum(result["rows"].values())
        found = counted("terms.found", len(result["terms"]), found=num(len(result["terms"]) - len(missing)))
        summary = tr("terms.summary", found=found, rows=counted("terms.rows", rows),
                     tables=counted("terms.tables", len(result["hits"])))
        if result.get("only"):  # Tabela atual: diz onde pesquisou, para o termo nunca parecer ausente do banco
            summary = tr("terms.summary_only", summary=summary, table=result["only"])
        self.terms_summary.setText(summary)
        self.not_found_title.setText(tr("terms.not_found", count=num(len(missing))))
        self.not_found_edit.setPlainText("\n".join(missing))
        self.not_found_copy.setEnabled(bool(missing))
        self._not_found_selectable(bool(missing))

    def _not_found_selectable(self, on: bool) -> None:
        # dono 13/12: so a caixa dos termos e de entrada; os nao encontrados, vazios, sem cursor de texto nem clique
        # (como os encontrados); com dados, selecionaveis e copiaveis (as 4)
        edit, flag = self.not_found_edit, Qt.TextInteractionFlag
        edit.setTextInteractionFlags(flag.TextSelectableByMouse | flag.TextSelectableByKeyboard if on else flag.NoTextInteraction)
        edit.setFocusPolicy(Qt.FocusPolicy.StrongFocus if on else Qt.FocusPolicy.NoFocus)
        edit.viewport().setCursor(Qt.CursorShape.IBeamCursor if on else Qt.CursorShape.ArrowCursor)

    def _clear_terms(self) -> None:
        # sem resultado: lista, grade, resumo e nao encontrados vazios (a caixa dos termos fica)
        self.terms_result, self.terms_loading, self.terms_shown, self.terms_left = None, "", "", False
        self._terms_request += 1
        self.terms_found.blockSignals(True)
        self.terms_found.clear()
        self.terms_found.blockSignals(False)
        self.terms_model.set_rows([])
        self.terms_info.clear()
        self.not_found_edit.clear()
        self._not_found_selectable(False)
        self._show_terms_summary()
        self._update_export_actions()  # sem resultado, nada a exportar, copiar nem salvar (Limpar, busca nova, banco)

    def _sync_term_table(self) -> None:
        # !T: UI Automation / screen readers select an item without making it current; follow the selection
        items = self.terms_found.selectedItems()
        if items and items[0] is not self.terms_found.currentItem():
            self.terms_found.setCurrentItem(items[0])

    def _term_table(self) -> str:
        item = self.terms_found.currentItem()
        return item.data(Qt.ItemDataRole.UserRole) if item is not None else ""

    def _show_term_table(self, table: str) -> None:
        # a grade da tabela escolhida, limitada como a aba Dados (Linhas 100/500/1000); copiar e o relatorio usam todas
        if self.manager is None or self.terms_result is None or not table:
            return
        if table != self.terms_shown:
            self.terms_left = True  # outra tabela pedida: A, B e A antes de B chegar comeca A de novo, como o Zig (revisao 15/12)
        query, params = table_hits(self.terms_result, table)
        manager, limit = self.manager, self._page_rows(self.terms_table)
        self.terms_rows = limit
        self._terms_request += 1
        self.terms_loading = table  # a grade fica; "Carregando" so depois de 1 s, como na aba Dados (_show_busy)
        self._run(self._terms_request, lambda _report: (table, manager.fetch_rows(query, params, limit)),
                  self._on_term_rows, self._on_term_rows_error)

    def _on_term_rows(self, request_id: int, result: object) -> None:
        if request_id != self._terms_request or self.terms_result is None:
            return
        self.terms_loading = ""
        table, rows = result  # type: ignore[misc]
        # a mesma tabela de novo (outro Linhas): ficam as ocultas e as larguras, como nas outras grades (auditoria 15/12)
        layout = self._layout_of(self.terms_table) if table == self.terms_shown and not self.terms_left else None
        # so as colunas da tabela, com os nomes dela (sem coluna Termo: BRIEF 19 d)
        self.terms_model.set_rows(rows, self.terms_result["columns"][table])
        self.terms_table.sortByColumn(-1, Qt.SortOrder.AscendingOrder)
        if layout is None:
            self._fit_columns(self.terms_table)
        else:
            self._set_layout(self.terms_table, layout)
        self.terms_shown, self.terms_left = table, False
        self._set_message(self.terms_info, counted("status.showing", self.terms_result["rows"][table], table=table,
                                                   loaded=num(len(rows))), log=False)

    def _on_term_rows_error(self, request_id: int, message: str) -> None:
        if request_id == self._terms_request:
            self.terms_loading = ""
            self.terms_info.clear()  # sai o "Carregando" da grade que nao veio
            self._set_message(self.status_label, tr("status.error", message=message), error=True)
            # a lista volta para a tabela da grade (sem carregar; outro Linhas fica com a grade dela) e o clique na que
            # falhou tenta de novo, como a aba Dados e o Zig (revisao 16/12)
            self.terms_left = False
            found = [self.terms_found.item(i) for i in range(self.terms_found.count())]
            shown = next((item for item in found if item.data(Qt.ItemDataRole.UserRole) == self.terms_shown), None)
            self.terms_found.blockSignals(True)
            self.terms_found.setCurrentItem(shown)
            self.terms_found.blockSignals(False)

    def copy_term_hits(self) -> None:
        """Todas as linhas achadas da tabela escolhida, com cabecalho, separadas por TAB: colar no Excel da exatamente
        as linhas achadas, com as colunas da tabela."""
        table = self._term_table()
        if self.manager is None or self.terms_result is None or not table:
            return
        # na thread de trabalho: uma tabela com muitas linhas achadas nao trava a tela (revisao 30/11)
        manager, columns = self.manager, self.terms_result["columns"][table]
        query, params = table_hits(self.terms_result, table)
        self._copy_request += 1
        self._run(self._copy_request,
                  lambda _report: rows_to_tsv([list(row.values()) for row in manager.fetch_rows(query, params)], columns),
                  self._on_hits_copied, self._on_copy_error)

    def _on_hits_copied(self, request_id: int, text: object) -> None:
        if request_id == self._copy_request:
            QGuiApplication.clipboard().setText(str(text))

    def _on_copy_error(self, request_id: int, message: str) -> None:
        if request_id == self._copy_request:
            self._set_message(self.status_label, tr("status.error", message=message), error=True)
