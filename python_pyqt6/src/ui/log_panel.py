# Painel Log (embaixo) e barra de status da janela principal: mensagens da sessao, erro/aviso destacados na barra
# quando o painel esta recolhido, clique direito > Copiar
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

import re
from datetime import datetime

from PyQt6.QtCore import QPoint, Qt, QTimer
from PyQt6.QtGui import QAction, QGuiApplication, QKeySequence, QShortcut
from PyQt6.QtWidgets import (
    QDockWidget, QHBoxLayout, QLabel, QMenu, QPlainTextEdit, QProgressBar, QSizePolicy, QToolButton, QVBoxLayout,
    QWidget,
)

from shared.i18n import counted, tr
from ui import theme
from ui.widgets import COPY_MENU_WIDTH, ElideLabel, Menu, TextButton


LOG_LINES = 5000
LOG_BUTTON_HEIGHT = 25  # px: Copiar tudo e Limpar, a altura deles nas outras versoes


def status_line(text: str) -> str:
    """Uma linha para a barra de status: a primeira do texto, sem o tipo do erro do motor ('Parser Error: ').

    !T: 'SQL query error: Parser Error: syntax error at or near "selec"\\n\\nLINE 1: ...' becomes
    !T: 'SQL query error: syntax error at or near "selec"'; the full text stays in the log and the tooltip
    """
    first = text.splitlines()[0] if text else ""
    return re.sub(r": (?:[A-Za-z]+ )+Error: ", ": ", first, count=1)  # "IO Error", "Out of Range Error" tambem


class LogPanel:
    """Painel Log e barra de status."""

    def _create_log(self) -> None:
        # Painel Log embaixo: mensagens da sessao (hora + texto), selecionaveis, Ctrl+C e "Copiar tudo";
        # recolhido ao abrir; recolhido, a barra de status mostra erro > aviso > ultima acao; a fonte do app (BRIEF 18 e)
        self.log_view = QPlainTextEdit()
        self.log_view.document().setDocumentMargin(0)  # o respiro e so o da folha (theme.FIELD_PAD), como Go e Rust
        self.log_view.setReadOnly(True)
        self._t(self.log_view.setAccessibleName, "log.title")
        self.log_view.setMaximumBlockCount(LOG_LINES)
        self.log_view.setLineWrapMode(QPlainTextEdit.LineWrapMode.NoWrap)
        self.log_view.setMinimumHeight(3 * self.log_view.fontMetrics().lineSpacing() + 10)  # minimo: 3 linhas
        panel = QWidget()
        layout = QVBoxLayout(panel)
        layout.setContentsMargins(theme.SIDE, 0, theme.SIDE, 4)
        layout.addWidget(self.log_view)

        # cabecalho do painel: a seta que recolhe (a esquerda, como as outras 3), o titulo e "Copiar tudo" (sem flutuar)
        self.log_copy_button = copy_all = TextButton()  # dono 01/01: os dois com moldura e a mesma largura, como nas outras
        self._t(copy_all.setText, "log.copy_all")
        copy_all.clicked.connect(self.copy_log)
        self.log_clear_button = clear = TextButton()  # dono 31/12: as cinco versoes
        self._t(clear.setText, "terms.clear")
        clear.clicked.connect(self.clear_log)
        self._t(self._fit_log_buttons, "terms.clear")  # depois dos dois textos, a cada idioma
        self.log_collapse = QToolButton()
        self.log_collapse.setArrowType(Qt.ArrowType.DownArrow)
        self.log_collapse.setAutoRaise(True)
        self._t(self.log_collapse.setToolTip, "log.toggle_tip")
        self._t(self.log_collapse.setAccessibleName, "log.hide")
        self.log_collapse.clicked.connect(lambda: self.set_log_visible(False))
        header = QWidget()
        header_layout = QHBoxLayout(header)
        header_layout.setContentsMargins(8, 2, theme.SIDE, 2)  # a direita, a borda da caixa do texto
        header_layout.setSpacing(theme.BUTTON_GAP)
        title = QLabel()
        self._t(title.setText, "log.title")
        header_layout.addWidget(self.log_collapse)
        header_layout.addWidget(title)
        header_layout.addStretch(1)
        header_layout.addWidget(copy_all)
        header_layout.addWidget(clear)

        self.log_dock = QDockWidget(self)
        self._t(self.log_dock.setWindowTitle, "log.title")
        self.log_dock.setObjectName("logDock")
        self.log_dock.setFeatures(QDockWidget.DockWidgetFeature.NoDockWidgetFeatures)
        self.log_dock.setTitleBarWidget(header)
        self.log_dock.setWidget(panel)
        self.addDockWidget(Qt.DockWidgetArea.BottomDockWidgetArea, self.log_dock)
        self.log_dock.hide()
        self.log_action = QAction(self, checkable=True)
        self._t(self.log_action.setText, "menu.log")
        self.log_action.triggered.connect(self.set_log_visible)
        self._latest = {"error": "", "warning": ""}  # ultimo erro e ultimo aviso da sessao
        self._unread = {"error": 0, "warning": 0}  # chegaram com o painel recolhido
        self._sql_error, self._sql_error_unread = "", False  # erro da ultima consulta SQL (sai quando outra da certo)
        self._status_info = ""  # o arquivo aberto (database.py), que volta a barra depois de um erro de SQL
        self._found_summary: tuple[int, str] | None = None  # pesquisa em todas as tabelas: (tabelas, termo)

    def log(self, text: str, level: str = "info") -> None:
        """Linha do painel Log; level 'error' ou 'warning' entra na barra de status quando o painel esta recolhido."""
        self.log_view.appendPlainText(f"{datetime.now():%H:%M:%S}  {text}")
        self._set_log_filled(True)
        if level in self._latest:
            self._latest[level] = text
            if self.log_dock.isHidden():
                self._unread[level] += 1
        self._refresh_log_status()

    def _fit_log_buttons(self, _text: str) -> None:
        buttons = (self.log_copy_button, self.log_clear_button)
        width = max(button.sizeHint().width() for button in buttons)
        for button in buttons:
            button.setFixedSize(width, LOG_BUTTON_HEIGHT)

    def clear_log(self) -> None:
        self.log_view.clear()
        self._set_log_filled(False)

    def _set_log_filled(self, filled: bool) -> None:
        # Log vazio: nada a copiar nem a limpar, no menu e nos dois botoes
        for item in (self.copy_log_action, self.log_copy_button, self.log_clear_button):
            item.setEnabled(filled)

    def set_log_visible(self, visible: bool) -> None:
        self.log_action.setChecked(bool(visible))
        self.log_dock.setVisible(bool(visible))
        if visible:
            self._unread = {"error": 0, "warning": 0}
            self._sql_error_unread = False
            # ~10% da altura (minimo 3 linhas; maximo 25%, em resizeEvent); a borda continua arrastavel
            self.resizeDocks([self.log_dock], [max(self.log_view.minimumHeight() + 32, round(self.height() * 0.10))],
                             Qt.Orientation.Vertical)
            # abre no fim: a ultima linha (o erro que a barra de status mostrava) fica visivel; depois do layout
            bar = self.log_view.verticalScrollBar()
            QTimer.singleShot(0, lambda: bar.setValue(bar.maximum()))
        self._refresh_log_status()

    def _refresh_log_status(self) -> None:
        if not hasattr(self, "log_toggle"):
            return  # ainda montando a janela
        visible = not self.log_dock.isHidden()
        self.log_toggle.setArrowType(Qt.ArrowType.DownArrow if visible else Qt.ArrowType.UpArrow)
        unread = self._unread["error"] + self._unread["warning"]
        self.log_unread.setText(f"({unread})" if unread else "")
        self.log_unread.setVisible(bool(unread))
        # recolhido: a linha mais importante ainda nao lida (erro destacado > aviso > ultima acao, que ja esta la)
        for level in ("error", "warning"):
            if self._unread[level] and self._latest[level]:
                text = self._latest[level]
                self.status_label.setText(status_line(text))
                self.status_label.setToolTip(text)
                self.status_label.setStyleSheet(f"color: {self._alert_color(level)};")
                self.status_label.setProperty("alert", level)
                return

    def _alert_color(self, level: str) -> str:
        # !T: Colors that stay readable on the current (light or dark) system palette
        dark = self.palette().window().color().lightness() < 128
        if level == "error":
            return "#ff8a80" if dark else "#b3261e"
        return "#ffd180" if dark else "#8a5300"

    def _copy_menu_on(self, label: QLabel) -> None:
        # !T: A long message must not widen the window or squeeze the tables panel: the label takes the width it gets
        # !T: (the full text is in the tooltip, the log and the Copy menu)
        label.setSizePolicy(QSizePolicy.Policy.Ignored, QSizePolicy.Policy.Preferred)
        # clique direito > Copiar (o texto inteiro), e o painel Log com o historico
        label.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        label.customContextMenuRequested.connect(lambda pos, lbl=label: self._status_popup(lbl, pos))

    def _status_popup(self, label: QLabel, pos: QPoint) -> None:
        # 1.5.3: acima do clique e dentro da janela (4 px da borda direita), como Go, Rust e Zig (a linha de status e a
        # ultima da janela; abaixo, saia da janela; o Qt so segura o menu dentro da tela)
        menu, at = self.status_menu(label), label.mapToGlobal(pos)
        right = self.mapToGlobal(QPoint(self.width() - 4, 0)).x() - menu.sizeHint().width()
        menu.popup(QPoint(min(at.x(), right), at.y() - menu.sizeHint().height()))

    def _create_status_bar(self) -> None:
        # barra de baixo igual nas 4 versoes (Go): a esquerda a seta do Log e a mensagem; a direita o contador de nao
        # lidos do Log, as colunas ocultas e como o arquivo foi lido (fixo enquanto ele estiver aberto)
        # UMA linha (decisao 7, igual nas 4): a mensagem longa e cortada no fim com "…"; inteira na dica e no Log
        self.status_label = ElideLabel()  # o centro da janela ja diz "No database loaded"
        self._copy_menu_on(self.status_label)
        self.progress = QProgressBar()
        self.progress.setRange(0, 0)  # indeterminado: o backend nao informa percentual
        self.progress.setTextVisible(False)
        self.progress.setFixedWidth(theme.WAIT_WIDTH)
        self.progress.setFixedHeight(theme.WAIT_TRACK)  # dono 17/12: a linha fina das 4 (theme.SHEET, QProgressBar[wait])
        self.progress.setProperty("wait", True)
        self.progress.hide()
        # decisao 5 (espera ao abrir/converter): Cancelar discreto (aparencia de texto, como o Copiar tudo do Log) ao
        # lado da barra, so durante a abertura; o clique cancela direto e o Esc pergunta antes (Nao e o padrao)
        self.open_cancel = QToolButton()
        self.open_cancel.setAutoRaise(True)
        self.open_cancel.setProperty("cancel", True)  # o vao ate a linha (theme.CANCEL_GAP)
        self._t(self._cancel_text, "button.cancel")
        self.open_cancel.clicked.connect(self.cancel_open)
        self.open_cancel.hide()
        self.open_esc = QShortcut(QKeySequence(Qt.Key.Key_Escape), self, self.ask_cancel_open)
        self.open_esc.setEnabled(False)

        # seta que recolhe/reexibe o painel Log e o contador de erros/avisos nao lidos (so com o painel recolhido)
        self.log_toggle = QToolButton()
        self.log_toggle.setAutoRaise(True)
        self._t(self.log_toggle.setToolTip, "log.toggle_tip")
        self._t(self.log_toggle.setAccessibleName, "menu.log", plain=True)
        self.log_toggle.clicked.connect(lambda: self.set_log_visible(self.log_dock.isHidden()))
        self.log_unread = QLabel()
        self._t(self.log_unread.setToolTip, "log.unread_tip")
        self.status_label.installEventFilter(self)  # clique na mensagem reexibe o log
        self.hidden_label = QLabel()  # "2 colunas ocultas" da tabela aberta na aba Data
        self.hidden_label.hide()
        self.reader_label = QLabel()  # "Aberto via Access ODBC, convertido para SQLite"
        self._t(self.reader_label.setToolTip, "status.reader_tip")
        self.reader_label.hide()  # so com um banco aberto (_show_reader)

        status_bar = self.statusBar()
        # dono 10/12: a caixa do Rust, o padrao das 4 (moldura e texto apagado na folha, theme.SHEET): os itens dentro
        # dela, nenhum mais alto que a linha do texto, e sem o pegador do canto
        status_bar.setSizeGripEnabled(False)
        status_bar.setContentsMargins(*theme.STATUS_INSIDE)
        for widget in (self.log_toggle, self.open_cancel):  # (a espera ja tem a altura fixa da linha fina, WAIT_TRACK)
            widget.setMaximumHeight(theme.TEXT_LINE)
        self.status_label.setContentsMargins(5, 0, 0, 0)  # a mensagem a 22 px da seta, como nas outras 3
        status_bar.addWidget(self.log_toggle)
        status_bar.addWidget(self.status_label, 1)
        status_bar.addPermanentWidget(self.progress)
        status_bar.addPermanentWidget(self.open_cancel)
        status_bar.addPermanentWidget(self.log_unread)
        status_bar.addPermanentWidget(self.hidden_label)
        status_bar.addPermanentWidget(self.reader_label)
        self.set_log_visible(False)  # sempre recolhido ao abrir, nas 4 versoes (BRIEF 18 d)

    def status_menu(self, label: QLabel) -> QMenu:
        menu = Menu(self, COPY_MENU_WIDTH)
        menu.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose)
        text = label.text().replace("\u200b", "")  # sem os pontos de quebra do FitLabel
        copy = menu.addAction(tr("action.copy"), lambda: self.copy_text(text, tr("copied.status")))
        copy.setEnabled(bool(label.text()))
        menu.addAction(self.log_action)
        return menu

    def copy_text(self, text: str, done: str) -> None:
        """Area de transferencia, com o aviso na barra de baixo e no Log (como Go e Rust)."""
        QGuiApplication.clipboard().setText(text)
        self._set_message(self.status_label, done)

    def copy_log(self) -> None:
        self.copy_text(self.log_view.toPlainText(), tr("copied.log"))

    def _set_message(self, label: QLabel, text: str, error: bool = False, log: bool = True, warning: bool = False) -> None:
        level = "error" if error else "warning" if warning else "info"
        label.setText(status_line(text))
        label.setToolTip(text)  # texto inteiro (erro do motor com LINE 1 e ^^^) na dica e no Log
        label.setStyleSheet("" if level == "info" else f"color: {self._alert_color(level)};")
        label.setProperty("alert", level)  # a cor volta a ser calculada quando o tema muda
        if log and text:
            self.log(text, level)  # depois do texto: com o Log recolhido, um erro nao lido continua na barra

    def _log_stale(self, count: int) -> None:
        if count:
            self.log(counted("log.stale_removed", count))
