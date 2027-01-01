# Aba SQL da janela principal: a caixa do SQL so de leitura, Executar (Ctrl+Enter), a linha do resultado ou do erro
# e a grade do resultado (Linhas 100/500/1000)
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

import time

from PyQt6.QtCore import QPoint, QSize, Qt
from PyQt6.QtGui import QTextCursor
from PyQt6.QtWidgets import QHBoxLayout, QLabel, QPlainTextEdit, QSplitter, QToolButton, QVBoxLayout, QWidget

from backend.sql_templates import sql_templates
from shared.i18n import counted, num, tr
from ui import theme
from ui.table_model import TableModel
from ui.top_bar import CONTROL_HEIGHT, bar_width
from ui.widgets import Menu


class BarButton(QToolButton):
    """Botao da linha da aba SQL (Modelos..., Executar): a largura comum dos botoes do app, a qualquer fonte."""

    def sizeHint(self) -> QSize:  # noqa: N802 (Qt)
        return QSize(bar_width(self.fontMetrics()), CONTROL_HEIGHT)


class SqlTab:
    """Aba SQL."""

    def _create_sql_page(self) -> None:
        self.sql_model = TableModel(self)
        self.sql_proxy, self.sql_table = self._create_table_view(self.sql_model, "a11y.sql_result")
        self.sql_edit = QPlainTextEdit()
        self.sql_edit.document().setDocumentMargin(0)  # o respiro e so o da folha (theme.FIELD_PAD), como Go e Rust
        self.sql_edit.setAccessibleName("SQL")
        self.sql_edit.setPlaceholderText("SELECT * FROM ...")  # a fonte do app, como todo o resto (BRIEF 18 e)
        self.sql_edit.addAction(self.run_sql_action)
        # botao do mesmo tipo dos outros das abas (QToolButton): mesma altura e preenchimento numa linha (13 f)
        self.sql_run_button = run_button = BarButton()
        self._t(run_button.setText, "button.run")
        self._t(run_button.setAccessibleName, "action.run_sql", plain=True)
        self._t(run_button.setToolTip, "tip.run_sql")
        run_button.clicked.connect(self.run_sql)
        self.sql_edit.textChanged.connect(self._update_run_actions)  # caixa vazia: Executar desligado
        # Modelos... (1.5.0): botao-menu a esquerda do Executar, o menu logo abaixo dele, como o Exportar...; os 7
        # modelos saem do estado em memoria (tabela aberta e 1a coluna), montados quando o menu abre
        self.templates_menu = Menu(self)
        self.templates_menu.aboutToShow.connect(self._fill_templates)
        self.templates_button = BarButton()
        self._t(self.templates_button.setText, "button.templates")
        self.templates_button.clicked.connect(lambda: self.templates_menu.popup(
            self.templates_button.mapToGlobal(QPoint(0, self.templates_button.height()))))
        # linha do botao: resultado (linhas) ou erro da ultima consulta
        self.sql_info = QLabel()
        self.sql_info.setContentsMargins(6, 0, 0, 0)
        self.sql_info.setWordWrap(True)
        self._copy_menu_on(self.sql_info)
        sql_bar = QHBoxLayout()
        sql_bar.addWidget(self.templates_button)
        sql_bar.addWidget(run_button)
        sql_bar.addWidget(self.sql_info, 1)
        editor = QWidget()
        editor_layout = QVBoxLayout(editor)
        top, bottom = theme.AREA_GAP - 1, 3  # px: a caixa e a grade nos mesmos lugares de Go e Rust
        editor_layout.setContentsMargins(0, top, 0, bottom)
        editor_layout.setSpacing(theme.AREA_GAP)  # o botao Executar nao encosta na caixa do SQL
        editor_layout.addWidget(self.sql_edit)
        editor_layout.addLayout(sql_bar)
        self.sql_page = QSplitter(Qt.Orientation.Vertical)
        self.sql_page.addWidget(editor)
        self.sql_page.addWidget(self.sql_table)
        # a caixa do SQL abre com 100 px nas 4 (19 x 1): em cima ela, as margens, o vao e os botoes; a sobra da
        # janela vai para o resultado (o divisor continua mexendo)
        self.sql_edit.setMinimumHeight(100)  # o divisor estica a caixa; menos de 100 px, nao (como Go, Rust e Zig)
        # o divisor nao some com a caixa nem com o resultado, como nas outras 3: o resultado recolhido media 0 px e o
        # Ajustar a janela trazia 1 linha (PR 35)
        self.sql_page.setChildrenCollapsible(False)
        self.sql_page.setStretchFactor(0, 0)
        self.sql_page.setStretchFactor(1, 1)
        self.sql_page.setSizes([100 + top + bottom + theme.AREA_GAP + CONTROL_HEIGHT, 480])

    def _focus_sql(self) -> None:
        self.tabs.setCurrentWidget(self.sql_page)
        self.sql_edit.setFocus()

    def _fill_templates(self) -> None:
        table = self.loaded_table[0] if self.loaded_table else None
        column = self.loaded_schema[0]["column_name"] if table and self.loaded_schema else None
        self.templates_menu.clear()
        for label, sql in sql_templates(table, column, tr):
            self.templates_menu.addAction(label, lambda sql=sql: self.insert_sql(sql))

    def insert_sql(self, sql: str) -> None:
        """Poe um modelo na caixa do SQL: vazia, ele entra; com texto, vai para o fim depois de uma linha em branco,
        sem apagar nada (Ctrl+Z desfaz). Nunca executa."""
        cursor = self.sql_edit.textCursor()
        text = self.sql_edit.toPlainText()
        if kept := text.rstrip():
            # o SQL que ja estava termina com ; (os dois comandos rodam): troca so os espacos do fim
            cursor.movePosition(QTextCursor.MoveOperation.End)
            cursor.movePosition(QTextCursor.MoveOperation.Left, QTextCursor.MoveMode.KeepAnchor, len(text) - len(kept))
            # depois de um comentario "--" o ; vai na linha de baixo: na mesma linha o comentario o engoliria
            end = "\n;" if "--" in kept.rsplit("\n", 1)[-1] else "" if kept.endswith(";") else ";"
            cursor.insertText(end + "\n\n" + sql)
        else:
            cursor.select(QTextCursor.SelectionType.Document)
            cursor.insertText(sql)
        self.sql_edit.setTextCursor(cursor)
        self.sql_edit.setFocus()

    def run_sql(self) -> None:
        query = self.sql_edit.toPlainText().strip()
        if self.manager is None or not query:
            return
        manager = self.manager
        limit = self._page_rows(self.sql_table)  # Ajustar a janela: as linhas que cabem na grade do SQL agora
        self._sql_request += 1
        self.tabs.setCurrentWidget(self.sql_page)
        self._set_message(self.sql_info, tr("status.sql_running"), log=False)

        def task(_report) -> tuple:
            start = time.perf_counter()
            result = manager.execute_query(query, limit)
            return query, *result, round(1000 * (time.perf_counter() - start))

        self._run(self._sql_request, task, self._on_sql_done, self._on_sql_error)

    def _on_sql_done(self, request_id: int, result: object) -> None:
        if request_id != self._sql_request:
            return
        query, columns, rows, more, elapsed = result  # type: ignore[misc]
        self.sql_model.set_rows(rows, columns)  # as ocultas voltam (Grids._grid_reset)
        self.sql_table.sortByColumn(-1, Qt.SortOrder.AscendingOrder)  # volta para a ordem do backend
        self._fit_columns(self.sql_table)
        self.sql_query = query if columns else None
        # 1.5.3, igual nas 4: "3 linhas, 3 colunas"; no limite "100+ linhas, 3 colunas"; sem colunas "0 linhas, 0 colunas"
        found = tr("sql.rows_more", count=num(len(rows))) if more else counted("sql.rows", len(rows))
        message = f"{found}, {counted('sql.columns', len(columns))}"
        # deu certo: o erro da consulta anterior sai da linha do botao e da barra de baixo (igual nas 4 versoes)
        if self._sql_error:
            if self._latest["error"] == self._sql_error:
                self._latest["error"] = ""
            if self._sql_error_unread:
                self._unread["error"] = max(0, self._unread["error"] - 1)
            self._sql_error = ""
        # um erro na barra (do SQL ou ja visto no Log) da lugar a linha normal, como Go e Rust; outro erro ainda nao lido
        # fica na barra ate abrir o Log (PR 34)
        if self.status_label.property("alert") == "error":
            other = self._latest["error"] if self._unread["error"] else ""
            self._set_message(self.status_label, other or self._status_info, error=bool(other), log=False)
        # dono 14/12: a barra de status fica no arquivo aberto, como Go e Zig; o resultado ao lado do Executar e no Log
        self._set_message(self.sql_info, message, log=False)
        self.log(tr("log.sql_done", result=message, ms=num(elapsed)))
        self._update_export_actions()

    def _on_sql_error(self, request_id: int, message: str) -> None:
        if request_id != self._sql_request:
            return
        # o erro limpa a grade da consulta anterior (e o que exportar); o texto do banco vai como vem, depois do
        # prefixo traduzido
        self.sql_model.set_rows([])
        self.sql_query = None
        self._update_export_actions()
        # comando que nao e de leitura: a recusa vai como esta, sem o prefixo de erro do banco
        text = message if message == tr("error.sql_read_only") else tr("status.sql_error", message=message)
        self._sql_error, self._sql_error_unread = text, self.log_dock.isHidden()
        self._set_message(self.sql_info, text, error=True, log=False)  # na linha do botao Executar
        self._set_message(self.status_label, text, error=True)
