# Aba SQL da janela principal: a caixa do SQL so de leitura, Executar (Ctrl+Enter), a linha do resultado ou do erro
# e a grade do resultado (Linhas 100/500/1000)
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

from PyQt6.QtCore import Qt
from PyQt6.QtWidgets import QHBoxLayout, QLabel, QPlainTextEdit, QSplitter, QToolButton, QVBoxLayout, QWidget

from shared.i18n import counted, tr
from ui.table_model import TableModel


class SqlTab:
    """Aba SQL."""

    def _create_sql_page(self) -> None:
        self.sql_model = TableModel(self)
        self.sql_proxy, self.sql_table = self._create_table_view(self.sql_model, "a11y.sql_result")
        self.sql_edit = QPlainTextEdit()
        self.sql_edit.setAccessibleName("SQL")
        self.sql_edit.setPlaceholderText("SELECT * FROM ...")  # a fonte do app, como todo o resto (BRIEF 18 e)
        self.sql_edit.addAction(self.run_sql_action)
        # botao do mesmo tipo dos outros das abas (QToolButton): mesma altura e preenchimento numa linha (13 f)
        run_button = QToolButton()
        self._t(run_button.setText, "button.run")
        self._t(run_button.setAccessibleName, "action.run_sql", plain=True)
        self._t(run_button.setToolTip, "tip.run_sql")
        run_button.clicked.connect(self.run_sql)
        # linha do botao: resultado (linhas) ou erro da ultima consulta
        self.sql_info = QLabel()
        self.sql_info.setContentsMargins(6, 0, 0, 0)
        self.sql_info.setWordWrap(True)
        self._copy_menu_on(self.sql_info)
        sql_bar = QHBoxLayout()
        sql_bar.addWidget(self.sql_info, 1)
        sql_bar.addWidget(run_button)
        editor = QWidget()
        editor_layout = QVBoxLayout(editor)
        editor_layout.setContentsMargins(0, 0, 0, 4)
        editor_layout.setSpacing(6)  # o botao Executar nao encosta na caixa do SQL
        editor_layout.addWidget(self.sql_edit)
        editor_layout.addLayout(sql_bar)
        self.sql_page = QSplitter(Qt.Orientation.Vertical)
        self.sql_page.addWidget(editor)
        self.sql_page.addWidget(self.sql_table)
        self.sql_page.setSizes([160, 480])

    def _focus_sql(self) -> None:
        self.tabs.setCurrentWidget(self.sql_page)
        self.sql_edit.setFocus()

    def run_sql(self) -> None:
        query = self.sql_edit.toPlainText().strip()
        if self.manager is None or not query:
            return
        manager = self.manager
        limit = self.limit_combo.currentData()
        self._sql_request += 1
        self.tabs.setCurrentWidget(self.sql_page)
        self._set_message(self.sql_info, tr("status.sql_running"), log=False)
        self._run(
            self._sql_request,
            lambda _report: (query, *manager.execute_query(query, limit)),
            self._on_sql_done,
            self._on_sql_error,
        )

    def _on_sql_done(self, request_id: int, result: object) -> None:
        if request_id != self._sql_request:
            return
        query, columns, rows, more = result  # type: ignore[misc]
        self.sql_model.set_rows(rows, columns)
        for column in range(len(columns)):
            self.sql_table.setColumnHidden(column, False)  # o cabecalho guarda as ocultas por posicao: outro resultado
        self.sql_table.sortByColumn(-1, Qt.SortOrder.AscendingOrder)  # volta para a ordem do backend
        self._fit_columns(self.sql_table)
        self.sql_query = query if columns else None
        if not columns:
            message = tr("status.sql_done")
        else:
            message = counted("status.sql_first" if more else "status.sql_rows", len(rows))
        # deu certo: o erro da consulta anterior sai da linha do botao e da barra de baixo (igual nas 4 versoes)
        if self._sql_error:
            if self._latest["error"] == self._sql_error:
                self._latest["error"] = ""
            if self._sql_error_unread:
                self._unread["error"] = max(0, self._unread["error"] - 1)
            self._sql_error = ""
        self._set_message(self.sql_info, message, log=False)
        self._set_message(self.status_label, message)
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
