# Aba Pesquisa Avancada da janela principal (BRIEF 22, mockup v8): a linha do Exato | Contem com o modo e o ?, a caixa dos
# termos com a dica de quando esta vazia, Limpar e Pesquisar, o resumo,
# as tabelas com acerto e a grade da escolhida, Preferencias... da pesquisa, Copiar Dados e os nao encontrados
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

from typing import Any, Callable

from PyQt6.QtCore import QEvent, QPoint, QPointF, QRect, QRectF, QSize, Qt
from PyQt6.QtGui import QColor, QPainter, QPen
from PyQt6.QtWidgets import (
    QCheckBox, QFrame, QHBoxLayout, QLabel, QLayout, QListWidget, QListWidgetItem, QPlainTextEdit, QPushButton,
    QScrollArea, QSizePolicy, QSplitter, QToolTip, QVBoxLayout, QWidget,
)

from backend.terms import (
    active_terms, not_found, parse_terms, search_steps, search_terms, surviving_marks, table_hits, term_lines,
)
from shared.i18n import counted, num, tr
from shared.tsv import rows_to_tsv
from ui import theme
from ui.dialogs import SearchHelp, TermsPreferences, emphasize, examples, widest_text
from ui.preferences import MATCHES
from ui.table_model import TableModel
from ui.top_bar import CONTROL_HEIGHT
from ui.widgets import FaintLine, FlowLayout, HelpButton, ItemsLabel, segmented

# dono 13/12: pesquisa (termos), achou (resultado) e nao achou dividem a altura da aba em partes iguais, crescem e
# encolhem juntas com a janela e cada uma para em 80 px (abaixo disso a aba rola), as 4
BOX_MIN = 80
# px: da linha embaixo das abas ao rotulo (o --terms-top do Go), embaixo da aba (o vao minimo ate a barra de baixo, como Go e
# Rust: eram 8, e a aba rolava 4 px a 720 no Contem) e entre as partes dela (o gap do Go e Rust)
TERMS_TOP, TERMS_BOTTOM, TERMS_GAP = 14, theme.TIGHT, 6
# px: a lista dos encontrados com a linha a direita dela (1.5.3, as 4) e essa linha entre a lista e a grade (dono 17/12)
FOUND_LIST, RESULT_LINE = 220, 1
# larguras minimas ao arrastar a divisoria Lista | Grade para nenhuma das duas sumir
FOUND_MIN, GRID_MIN = 120, 160
# altura de cada faixa compacta de etapa anterior no topo interno da caixa de termos
STEP_ROW_H, STEP_CLOSE = 24, 18
# os exemplos de cada modo sempre na dica da caixa vazia (como ate 16/12); o terceiro so quando cabe inteiro (dono 17/12)
HINT_ROWS_MIN = 2


def at_right(*widgets: QWidget) -> QWidget:
    """Grupo que estica e encosta `widgets` a direita: numa FlowLayout, na janela estreita ele desce inteiro de linha."""
    group = QWidget()
    group.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
    row = QHBoxLayout(group)
    row.setContentsMargins(0, 0, 0, 0)
    row.addStretch(1)
    for widget in widgets:
        row.addWidget(widget)
    return group


class TermsHint(QWidget):
    """Pedido 102 (dono 16/12): a dica da caixa vazia, no lugar do placeholder (o do Qt e so texto corrido): um bloco por
    modo, com a regra e os exemplos (3 desde 17/12) em 3 colunas alinhadas (termo | encontra | nao encontra), na cor da dica
    (letra normal), sem moldura em cada modo (dono 17/12; o lugar da linha fica); dono 14h10: os 2 lado a lado, cada
    um numa metade da caixa, o do modo `first()` a esquerda (como o Rust); ~14h58: no respiro do tema e, quando os 2 nao
    cabem inteiros, so o do modo escolhido. Nao recebe o mouse: o clique vai para a caixa."""

    def __init__(self, edit: QPlainTextEdit, first: Callable[[], str]) -> None:
        super().__init__(edit.viewport())
        self.first = first
        self.setAttribute(Qt.WidgetAttribute.WA_TransparentForMouseEvents)
        edit.viewport().installEventFilter(self)

    def eventFilter(self, _watched, event) -> bool:  # noqa: N802 (Qt): do tamanho da area do texto
        if event.type() == QEvent.Type.Resize:
            self.resize(event.size())
        return False

    def blocks(self) -> list[tuple[str, list[tuple[str, str, str]]]]:
        """(regra, [(termo, encontra, nao encontra)]) de cada modo, o escolhido primeiro."""
        modes = sorted(MATCHES, key=lambda mode: mode != self.first())
        return [(tr(f"terms.hint_{mode}"), [(term, tr("terms.finds", cells=finds), tr("terms.misses", cells=misses))
                                             for _mode, term, finds, misses in examples(mode)]) for mode in modes]

    def columns(self, rows: list[tuple[str, str, str]]) -> list[int]:
        """A largura das 3 colunas dos exemplos de um bloco."""
        return [max(self.fontMetrics().horizontalAdvance(row[n]) for row in rows) for n in range(3)]

    def width_of(self, rule: str, rows: list[tuple[str, str, str]]) -> int:
        """A largura de um bloco inteiro: a regra ou as 3 colunas com os vaos, o respiro dos campos e a borda dos dois lados."""
        return 2 * (theme.FIELD_PAD[1] + 1) + max(self.fontMetrics().horizontalAdvance(rule), sum(self.columns(rows)) + 2 * theme.HINT_COLUMN)

    def frames(self) -> list[QRect]:
        """A moldura de cada bloco: lado a lado, cada um numa metade da area do texto e HINT_GAP entre eles, quando os
        dois cabem inteiros; senao so a do modo escolhido, da largura da area (o texto que nao cabe e cortado dentro do
        respiro). Nunca uma moldura cortada. Padronizar 16/12, como Go e Rust: o respiro dentro da borda de 1 px."""
        blocks = self.blocks()
        half = max(0, (self.width() - theme.HINT_GAP) // 2)
        height = 2 * (theme.FIELD_PAD[0] + 1) + self.fontMetrics().height() * (1 + max(len(rows) for _rule, rows in blocks))
        if all(self.width_of(*block) <= half for block in blocks):
            return [QRect(n * (half + theme.HINT_GAP), 0, half, height) for n in range(len(blocks))]
        return [QRect(0, 0, self.width(), height)]

    def shown_rows(self) -> int:
        """Quantos exemplos de cada modo a caixa mostra: HINT_ROWS_MIN sempre; o seguinte so quando cabe inteiro, com a
        regra, o respiro e a borda (dono 17/12: "mais exemplos, se couber"; a 720 px o terceiro saia cortado)."""
        fit = (self.height() - 2 * (theme.FIELD_PAD[0] + 1)) // self.fontMetrics().height() - 1
        return min(max(len(rows) for _rule, rows in self.blocks()), max(HINT_ROWS_MIN, fit))

    def paintEvent(self, _event) -> None:  # noqa: N802 (Qt)
        painter, metrics, line = QPainter(self), self.fontMetrics(), self.fontMetrics().height()
        pad_y, pad_x = (pad + 1 for pad in theme.FIELD_PAD)  # o respiro e a borda
        fit = self.shown_rows()
        for (rule, rows), frame in zip(self.blocks(), self.frames()):  # uma moldura so: o bloco do modo escolhido
            rows = rows[:fit]
            # dono 17/12: sem moldura em cada modo (o lugar da linha fica) e o texto no cinza da dica, bem mais apagado
            painter.setClipRect(frame.adjusted(pad_x, 0, -pad_x, 0))  # o texto que nao cabe e cortado dentro do respiro
            painter.setPen(QColor(theme.colors()["hint"]))
            columns = self.columns(rows)
            for n, texts in enumerate([(rule,), *rows]):  # a regra; os exemplos embaixo, nas colunas
                left, base = frame.left() + pad_x, frame.top() + pad_y + n * line + metrics.ascent()
                for text, column in zip(texts, columns):
                    painter.drawText(left, base, text)
                    left += column + theme.HINT_COLUMN


class TermsStepsBar(QWidget):
    """Faixas compactas de 1 linha das etapas anteriores no topo interno da caixa de termos: dica completa no mouse,
    clique na faixa edita a etapa e clique no × remove a etapa reaplicando as restantes na ordem."""

    def __init__(self, parent: QWidget, on_edit: Callable[[int], None], on_remove: Callable[[int], None]) -> None:
        super().__init__(parent)
        self.on_edit, self.on_remove = on_edit, on_remove
        self.steps: list[dict[str, Any]] = []
        self.scroll_y = 0
        self.hover_row, self.hover_close = -1, False
        self.setMouseTracking(True)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.hide()

    def set_steps(self, steps: list[dict[str, Any]]) -> None:
        self.steps = list(steps)
        self.scroll_y = min(self.scroll_y, max(0, len(self.steps) * STEP_ROW_H - max(0, self.height() - 1)))
        if not self.steps:
            self.hover_row, self.hover_close = -1, False
        self.update()

    def _close_rect(self, row: int) -> QRect:
        top = row * STEP_ROW_H - self.scroll_y + (STEP_ROW_H - STEP_CLOSE) // 2
        return QRect(self.width() - theme.FIELD_PAD[1] - STEP_CLOSE, top, STEP_CLOSE, STEP_CLOSE)

    def _hit(self, pos: QPoint) -> tuple[int, bool]:
        if not (0 <= pos.x() < self.width() and 0 <= pos.y() < self.height() - 1):
            return -1, False
        row = (pos.y() + self.scroll_y) // STEP_ROW_H
        if not (0 <= row < len(self.steps)):
            return -1, False
        return row, self._close_rect(row).contains(pos)

    @staticmethod
    def step_label(index: int, step: dict[str, Any]) -> str:
        terms = step["terms"]
        head = ", ".join(terms[:2])
        more = f" {counted('terms.more', len(terms) - 2)}" if len(terms) > 2 else ""
        mode = tr("terms.contains" if step["contains"] else "terms.whole")
        return f"{index + 1}. {head}{more} · {mode}"

    @staticmethod
    def step_tooltip(index: int, step: dict[str, Any]) -> str:
        mode = tr("terms.contains" if step["contains"] else "terms.whole")
        terms = step["terms"]
        body = "\n".join(terms[:30])
        if len(terms) > 30:
            body += f"\n{counted('terms.more', len(terms) - 30)}"
        return f"{tr('terms.step_tip', step=num(index + 1), mode=mode)}\n{body}"

    def event(self, event: QEvent) -> bool:  # noqa: N802 (Qt)
        if event.type() == QEvent.Type.ToolTip:
            row, on_close = self._hit(event.pos())  # type: ignore[attr-defined]
            if row >= 0:
                tip = (tr("terms.step_remove", step=num(row + 1))
                       if on_close else self.step_tooltip(row, self.steps[row]))
                QToolTip.showText(event.globalPos(), tip, self)  # type: ignore[attr-defined]
            else:
                QToolTip.hideText()
            return True
        return super().event(event)

    def mouseMoveEvent(self, event) -> None:  # noqa: N802 (Qt)
        hit = self._hit(event.position().toPoint())
        if hit != (self.hover_row, self.hover_close):
            self.hover_row, self.hover_close = hit
            self.update()

    def leaveEvent(self, _event) -> None:  # noqa: N802 (Qt)
        self.hover_row, self.hover_close = -1, False
        self.update()

    def wheelEvent(self, event) -> None:  # noqa: N802 (Qt)
        limit = max(0, len(self.steps) * STEP_ROW_H - max(0, self.height() - 1))
        if limit:
            step = -event.angleDelta().y() // 4
            self.scroll_y = max(0, min(limit, self.scroll_y + step))
            self.hover_row, self.hover_close = self._hit(event.position().toPoint())
            self.update()
            event.accept()
            return
        super().wheelEvent(event)

    def mouseReleaseEvent(self, event) -> None:  # noqa: N802 (Qt)
        if event.button() == Qt.MouseButton.LeftButton:
            row, on_close = self._hit(event.position().toPoint())
            if row >= 0:
                (self.on_remove if on_close else self.on_edit)(row)

    def paintEvent(self, _event) -> None:  # noqa: N802 (Qt)
        colors, painter = theme.colors(), QPainter(self)
        metrics, pad_x = self.fontMetrics(), theme.FIELD_PAD[1]
        painter.fillRect(self.rect(), QColor(colors["row_alt"]))
        painter.save()
        painter.setClipRect(0, 0, self.width(), max(0, self.height() - 1))
        for i, step in enumerate(self.steps):
            top = i * STEP_ROW_H - self.scroll_y
            row_rect = QRect(0, top, self.width(), STEP_ROW_H)
            if row_rect.bottom() < 0 or row_rect.top() >= self.height():
                continue
            hovered = i == self.hover_row
            if hovered:
                painter.fillRect(row_rect, QColor(colors["row_hover"]))
            if i > 0:
                painter.fillRect(0, top, self.width(), 1, QColor(colors["line"]))
            close = self._close_rect(i)
            avail = max(20, close.left() - pad_x - 6)
            text = metrics.elidedText(self.step_label(i, step), Qt.TextElideMode.ElideRight, avail)
            painter.setPen(QColor(colors["text" if hovered and not self.hover_close else "muted"]))
            base = top + (STEP_ROW_H - metrics.height()) // 2 + metrics.ascent()
            painter.drawText(pad_x, base, text)
            painter.save()
            painter.setRenderHint(QPainter.RenderHint.Antialiasing)
            if hovered:
                painter.setPen(QColor(colors["control_border" if self.hover_close else "border"]))
                painter.setBrush(QColor(colors["surface"]))
                painter.drawRoundedRect(QRectF(close).adjusted(0.5, 0.5, -0.5, -0.5), 3, 3)
            pen = QPen(QColor(colors["text" if hovered else "muted"]), 1.4)
            pen.setCapStyle(Qt.PenCapStyle.RoundCap)
            painter.setPen(pen)
            cx, cy = close.center().x() + 0.5, close.center().y() + 0.5
            painter.drawLine(QPointF(cx - 3.5, cy - 3.5), QPointF(cx + 3.5, cy + 3.5))
            painter.drawLine(QPointF(cx + 3.5, cy - 3.5), QPointF(cx - 3.5, cy + 3.5))
            painter.restore()
        painter.restore()
        painter.fillRect(0, self.height() - 1, self.width(), 1, QColor(colors["line"]))


class ShareEdit(QPlainTextEdit):
    """Caixa de texto que pede so os 80 px: o layout reparte a altura pelo peso (stretch), nao pela altura propria.
    Na caixa de termos, tambem abriga no topo interno a barra compacta das etapas empilhadas."""

    def __init__(self) -> None:
        super().__init__()
        self.document().setDocumentMargin(0)  # o respiro e so o da folha (theme.FIELD_PAD), como o padding de Go e Rust
        self.steps_bar: TermsStepsBar | None = None

    def attach_steps_bar(self, bar: TermsStepsBar) -> None:
        self.steps_bar = bar
        self._layout_steps_bar()

    def set_steps(self, steps: list[dict[str, Any]]) -> None:
        if self.steps_bar is not None:
            self.steps_bar.set_steps(steps)
            self._layout_steps_bar()

    def _layout_steps_bar(self) -> None:
        bar = self.steps_bar
        if bar is None or not bar.steps:
            if bar is not None:
                bar.hide()
            self.setViewportMargins(0, 0, 0, 0)
            return
        wanted = len(bar.steps) * STEP_ROW_H + 1
        cap = max(STEP_ROW_H + 1, (self.height() - 2) // 2)
        bar_h = min(wanted, cap)
        self.setViewportMargins(0, bar_h, 0, 0)
        bar.setGeometry(1, 1, max(0, self.width() - 2), bar_h)
        bar.show()
        bar.raise_()

    def resizeEvent(self, event) -> None:  # noqa: N802 (Qt)
        super().resizeEvent(event)
        if self.steps_bar is not None:
            self._layout_steps_bar()

    def sizeHint(self) -> QSize:  # noqa: N802 (Qt)
        return QSize(super().sizeHint().width(), BOX_MIN)


class EmptyZeroLabel(QLabel):
    """Rotulo que ocupa 0 px quando vazio (como <div></div> em Go e Rust), mantendo a posicao no layout."""

    def minimumSizeHint(self) -> QSize:  # noqa: N802 (Qt)
        return QSize(0, 0) if not self.text() else super().minimumSizeHint()

    def sizeHint(self) -> QSize:  # noqa: N802 (Qt)
        return QSize(0, 0) if not self.text() else super().sizeHint()

    def heightForWidth(self, width: int) -> int:  # noqa: N802 (Qt)
        return 0 if not self.text() else super().heightForWidth(width)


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
        super().__init__()
        self.setCursor(Qt.CursorShape.SplitVCursor)
        self.layout_, self.boxes, self.above, self.start, self.hovered = layout, boxes, above, None, False

    def enterEvent(self, _event) -> None:  # noqa: N802 (Qt)
        self.hovered = True
        self.update()

    def leaveEvent(self, _event) -> None:  # noqa: N802 (Qt)
        self.hovered = False
        self.update()

    def mousePressEvent(self, event) -> None:  # noqa: N802 (Qt)
        self.start = event.globalPosition().y() if event.button() == Qt.MouseButton.LeftButton else None
        self.update()

    def mouseReleaseEvent(self, _event) -> None:  # noqa: N802 (Qt)
        self.start = None
        self.update()

    def mouseMoveEvent(self, event) -> None:  # noqa: N802 (Qt)
        if self.start is None:
            return
        heights, a = [box.height() for box in self.boxes], self.above
        dy = max(BOX_MIN - heights[a], min(round(event.globalPosition().y() - self.start), heights[a + 1] - BOX_MIN))
        heights[a], heights[a + 1], self.start = heights[a] + dy, heights[a + 1] - dy, self.start + dy
        for box, height in zip(self.boxes, heights):
            self.layout_.setStretchFactor(box, height)

    def paintEvent(self, event) -> None:  # noqa: N802 (Qt)
        if self.hovered or self.start is not None:
            QPainter(self).fillRect(0, self.height() // 2, self.width(), 1, QColor(theme.colors()["mark"]))
            return
        super().paintEvent(event)


class TermsTab:
    """Aba Pesquisa Avancada."""

    def _create_terms_page(self) -> QWidget:
        # Pesquisa Avancada (BRIEF 22, mockup v8), de cima para baixo: a linha do Exato | Contem e a caixa dos termos; "N linhas
        # de entrada" | Nova pesquisa/No resultado Limpar Voltar Pesquisar; linha tenue; o resumo, as tabelas com acerto
        # e a grade da escolhida, "mostrando"; Preferencias... | Exportar... Copiar Dados Salvar; linha tenue; os nao
        # encontrados e Copiar embaixo a direita. A aba rola quando nao cabe; nada rola sozinho
        self.terms_steps: list[dict[str, Any]] = []
        self._synced_step_text = ""
        self.terms_marks: dict[str, set[Any]] = {}
        match, self.match_buttons = segmented(self.match_actions.values())
        self._t(match.setAccessibleName, "menu.terms_match", plain=True)
        for widget in self.match_buttons:
            widget.setFixedHeight(CONTROL_HEIGHT)  # a altura dos outros controles da aba e do par da aba Dados
        self.terms_help = QLabel()
        self._t(self.terms_help.setText, "terms.line_help")
        self.terms_help.setProperty("hint", True)  # a cor da dica (theme.SHEET, dono 17/12: bem mais apagada)
        self.terms_help_button = HelpButton()
        for apply in (self.terms_help_button.setToolTip, self.terms_help_button.setAccessibleName):
            self._t(apply, "terms.help_title")
        self.terms_help_button.clicked.connect(self.show_terms_help)
        label_row = FlowLayout(spacing=theme.BAR_GAPS[0], line_spacing=theme.BAR_GAPS[1])  # o .table-bar de Go e Rust
        for widget in (match, at_right(self.terms_help, self.terms_help_button)):
            label_row.addWidget(widget)
        self.terms_edit = ShareEdit()
        self.terms_steps_bar = TermsStepsBar(self.terms_edit, self._edit_term_step, self._remove_term_step)
        self.terms_edit.attach_steps_bar(self.terms_steps_bar)
        self.terms_hint = TermsHint(self.terms_edit, lambda: self.terms_options()["match"])
        self._t(self.terms_edit.setAccessibleName, "tab.terms")
        self.terms_edit.textChanged.connect(self._count_terms)
        # BRIEF 21: na caixa, Enter pesquisa e Ctrl+Enter quebra a linha (eventFilter)
        self.terms_edit.installEventFilter(self)

        # Nova pesquisa | No resultado + Limpar + Voltar + Pesquisar
        target_pair, self.terms_target_buttons = segmented(self.terms_target_actions.values())
        self._t(target_pair.setAccessibleName, "terms.target_name")
        for btn in self.terms_target_buttons:
            btn.setFixedHeight(CONTROL_HEIGHT)
        self.terms_clear_button = self._button("terms.clear", lambda: (self.terms_edit.clear(), self._clear_terms()))
        self.terms_back_button = self._button("button.back", self.back_terms)
        self.terms_run_button = self._button("terms.search_button", self.run_terms, main=True)
        # com o modo ativo ao lado, na janela estreita quebra em vez de empurrar, so entre os itens (ItemsLabel)
        self.terms_count = ItemsLabel()
        self.terms_count.setWordWrap(True)
        self.terms_count.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Preferred)
        self.terms_count.setMinimumSize(160, CONTROL_HEIGHT)
        for action in (*self.match_actions.values(), *self.terms_scope_actions.values()):
            action.toggled.connect(lambda _on: self._count_terms())  # o modo ativo ao lado da contagem
        bar = FlowLayout(spacing=theme.BUTTON_GAP, line_spacing=theme.TIGHT, right=True)
        for widget in (self.terms_count, target_pair, self.terms_clear_button, self.terms_back_button, self.terms_run_button):
            bar.addWidget(widget)
        # o resumo e a primeira linha da area do resultado
        self.terms_summary = QLabel()
        self._copy_menu_on(self.terms_summary)
        # tabelas com acerto "tabela (n)" (como a busca em todas as tabelas) e a grade da escolhida
        self.terms_found = QListWidget()
        self.terms_found.setProperty("found", True)
        self.terms_found.setAlternatingRowColors(True)  # listras como as outras listas
        self.terms_found.setMinimumWidth(FOUND_MIN)
        self._t(self.terms_found.setAccessibleName, "search.found_name")
        self.terms_found.currentItemChanged.connect(
            lambda item, _previous: self._show_term_table(item.data(Qt.ItemDataRole.UserRole) if item else "")
        )
        self.terms_found.itemSelectionChanged.connect(self._sync_term_table)
        self.terms_model = TableModel(self, markable=True)
        self.terms_model.marksChanged.connect(self._term_marks_changed)
        self.terms_model.set_null_text(tr("grid.null") if self.show_null_action.isChecked() else "")
        self.terms_proxy, self.terms_table = self._create_table_view(self.terms_model, "a11y.terms")
        self.terms_table.setMinimumWidth(GRID_MIN)
        self.terms_info = EmptyZeroLabel()
        self._copy_menu_on(self.terms_info)
        self.terms_only_marked_box = QCheckBox()
        self._t(self.terms_only_marked_box.setText, "mark.only")
        self.terms_only_marked_box.setContentsMargins(0, 0, 6, 0)
        self.terms_only_marked_box.toggled.connect(self._set_terms_only_marked)
        self.terms_unmark_button = self._button("terms.unmark", self.unmark_all_terms)  # dono 31/12: as cinco versoes
        self._show_term_mark_tools(False)
        info_row = QHBoxLayout()
        info_row.setContentsMargins(0, 0, 0, 0)
        info_row.setSpacing(theme.BAR_GAPS[0])
        info_row.addWidget(self.terms_info, 1)
        info_row.addWidget(self.terms_only_marked_box)
        info_row.addWidget(self.terms_unmark_button)
        results = self.terms_results = ResultArea(Qt.Orientation.Horizontal)
        results.setChildrenCollapsible(False)
        results.addWidget(self.terms_found)
        results.addWidget(self.terms_table)
        results.setStretchFactor(1, 1)
        # dono 17/12: a lista e a grade numa moldura so (theme.SHEET, ResultArea), a linha tenue entre elas e o divisor de
        # 1 px (o Qt pega 5 px em volta); a lista com 220 px com a linha, como Go, Rust e Zig
        results.setSizes([FOUND_LIST - RESULT_LINE, 900])
        results.setHandleWidth(RESULT_LINE)
        for label in (self.terms_summary, self.terms_info):
            label.setWordWrap(True)  # janela estreita: quebra a linha, nada cortado (como a aba Dados)
        self.limit_combo.currentIndexChanged.connect(lambda _index: self._show_term_table(self._term_table()))

        # linha das acoes do resultado: Preferencias... a esquerda; Exportar... (os 4 formatos do relatorio = Exportar >
        # Relatorio da Pesquisa Avancada), Copiar Dados e Salvar (Excel direto) a direita: na janela estreita (720 px) o
        # botao que nao cabe desce, a direita, sem cortar nem rolar para o lado (padronizar 16/12: um a um, como Go e Rust;
        # o espaco que estica fica entre Preferencias... e Exportar...)
        self.terms_prefs_button = self._button("terms.preferences", self.show_terms_preferences)
        self.terms_export_button = self._button("button.export", lambda: self.terms_button_menu.popup(
            self.terms_export_button.mapToGlobal(QPoint(0, self.terms_export_button.height()))))
        self.terms_copy_rows_button = self._button("terms.copy_rows", self.copy_term_hits)
        self.terms_save_button = self._button("button.save", lambda: self.export_terms_as(".xlsx"), main=True)
        actions, spring = FlowLayout(spacing=theme.BUTTON_GAP, right=True), QWidget()
        spring.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        for widget in (self.terms_prefs_button, spring, self.terms_export_button, self.terms_copy_rows_button, self.terms_save_button):
            actions.addWidget(widget)

        # nao encontrados: texto so leitura, copiavel, um termo por linha, na ordem colada; Copiar embaixo a direita
        self.not_found_title = QLabel()
        self.not_found_edit = ShareEdit()
        self.not_found_edit.setReadOnly(True)
        self._not_found_selectable(False)
        self.not_found_copy = self._button("action.copy", lambda: self.copy_text(
            text := self.not_found_edit.toPlainText(), counted("copied.terms", len(text.split("\n")))), main=True)
        copy_row = QHBoxLayout()
        copy_row.addStretch(1)
        copy_row.addWidget(self.not_found_copy)

        content = QWidget()
        layout = QVBoxLayout(content)
        # mockup v8: 15 px entre as abas e o rotulo (a linha de 1 px embaixo das abas + TERMS_TOP; a linha fica na barra das abas)
        layout.setContentsMargins(0, TERMS_TOP, 0, TERMS_BOTTOM)
        layout.setSpacing(TERMS_GAP)
        # a linha tenue (a divisoria) com 4 px vazios de cada lado: 10 px ate o vizinho, com o espacamento de 6
        boxes = [self.terms_edit, results, self.not_found_edit]
        self.terms_dividers = [Divider(layout, boxes, 0), Divider(layout, boxes, 1)]
        for item in (label_row, self.terms_edit, bar, self.terms_dividers[0], self.terms_summary, results,
                     info_row, actions, self.terms_dividers[1], self.not_found_title, self.not_found_edit, copy_row):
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

    def show_terms_help(self) -> None:
        """O ? da linha do Exato | Contem (pedido 102): "Como a pesquisa compara"."""
        box = SearchHelp(self)
        box.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose)
        box.open()

    def _focus_terms(self) -> None:
        self.tabs.setCurrentWidget(self.terms_page)
        self.terms_edit.setFocus()

    def _set_terms_target(self, target: str) -> None:
        # sem bloquear os sinais: o QActionGroup desmarca a outra opcao pelo changed() desta (as duas ficavam marcadas e a
        # pesquisa nova procurava so no resultado da anterior); o triggered, que chama _on_terms_target, nao sai daqui
        self.terms_target_actions[target].setChecked(True)

    def _sync_steps_bar(self) -> None:
        in_results = self.terms_target_actions["results"].isChecked()
        shown = self.terms_steps if (in_results or len(self.terms_steps) > 1) else []
        self.terms_edit.set_steps(shown)
        self._count_terms()

    def _on_terms_target(self, target: str) -> None:
        if target == "results":
            if not self.terms_steps:
                self._set_terms_target("new")
                return
            if len(self.terms_steps) == 1 and self.terms_edit.toPlainText() == self._synced_step_text:
                self.terms_edit.clear()
        elif len(self.terms_steps) == 1 and not self.terms_edit.toPlainText():
            self.terms_edit.setPlainText(self._synced_step_text)
        self._sync_steps_bar()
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
        options = self.terms_options()
        self.terms_count.setText(tr("terms.mode", lines=counted("terms.lines", len(term_lines(self.terms_edit.toPlainText()))),
                                    match=tr(f"terms.{options['match']}"), scope=tr(f"scope.{options['scope']}")))
        has_steps = bool(self.terms_edit.steps_bar is not None and self.terms_edit.steps_bar.isVisible())
        self.terms_hint.setVisible(not self.terms_edit.toPlainText() and (not has_steps or self.terms_edit.viewport().height() >= 54))
        self.terms_hint.update()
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
        has_any = bool(self.terms_edit.toPlainText()) or self.terms_result is not None or bool(self.terms_steps)
        self.terms_clear_button.setEnabled(has_any)
        in_results = self.terms_target_actions["results"].isChecked()
        self.terms_target_actions["results"].setEnabled(bool(self.terms_steps))
        can_back = self._job is None and (len(self.terms_steps) >= 2 or (len(self.terms_steps) == 1 and in_results))
        self.terms_back_button.setEnabled(can_back)
        # Exibir > Colunas... so na aba Dados com uma tabela (dono 15/12, como o Go); as outras grades: clique direito
        self.columns_action.setEnabled(self.tabs.currentWidget() is self.data_page and self.loaded_table is not None)

    def _scope_tables(self) -> tuple[str | None, list[str]]:
        only = None if self.terms_scope_actions["all"].isChecked() else self.loaded_table[0] if self.loaded_table else ""
        if only is None:
            return None, [table for table in self.table_names() if self.table_counts.get(table) != 0]
        return only, ([only] if only else [])

    def _start_terms_pipeline(self, steps: list[dict[str, Any]], clear_input_on_done: bool,
                              keep_marks: bool, reuse_scope: bool = False) -> None:
        if self.manager is None or not steps or self._job is not None or self._opening is not None:
            return
        only, tables = self._terms_scope if reuse_scope and getattr(self, "_terms_scope", None) else self._scope_tables()
        if not keep_marks:
            self._reset_term_marks()
        self._clear_terms(keep_steps=True)
        self._update_export_actions()
        if not tables:
            return
        manager = self.manager
        marks_snapshot = {t: set(k) for t, k in self.terms_marks.items() if k} if keep_marks else {}

        def line(done: int, total: int, table: str) -> str:
            return tr("terms.progress", done=num(done), total=num(total), table=table)

        def progress(report):
            return lambda done, total, table: report(done, total, line(done + 1, total, table) if table else "")

        def work(report, cancel):
            if len(steps) == 1:
                res = search_terms(manager, steps[0]["terms"], steps[0]["contains"], tables, progress(report), cancel)
            else:
                res = search_steps(manager, steps, tables, progress(report), cancel)
            kept = surviving_marks(manager, res, marks_snapshot, cancel) if marks_snapshot else {}
            return {**res, "only": only, "_scope": (only, tables), "_ui_steps": steps, "_clear_input": clear_input_on_done, "_kept_marks": kept}

        names = self.table_names()
        self._start_job(tr("terms.run"), line(1, len(tables), tables[0]), work,
                        self._on_terms_done, tr("terms.cancelled"), widest=line(len(names), len(names), widest_text(names)))

    def run_terms(self) -> None:
        """Pesquisar termos: Nova pesquisa substitui a pilha; No resultado empilha nova etapa sobre as anteriores."""
        terms, _repeated = self._terms()
        if self.manager is None or not terms or self._job is not None or self._opening is not None:
            return
        raw_text = self.terms_edit.toPlainText()
        step = {"text": raw_text, "terms": terms, "contains": self.match_actions["contains"].isChecked()}
        in_results = self.terms_target_actions["results"].isChecked() and bool(self.terms_steps)
        steps = [*self.terms_steps, step] if in_results else [step]
        self._start_terms_pipeline(steps, clear_input_on_done=in_results, keep_marks=in_results, reuse_scope=in_results)

    def _rerun_steps(self, steps: list[dict[str, Any]]) -> None:
        """Voltar, tirar e editar: a pilha muda ja; so no fim, Cancelar deixava a etapa antiga junto da editada."""
        self.terms_steps = steps
        self._sync_steps_bar()
        self._start_terms_pipeline(steps, clear_input_on_done=False, keep_marks=True, reuse_scope=True)

    def back_terms(self) -> None:
        """Voltar: desfaz a ultima etapa e devolve o resultado e os termos da etapa anterior."""
        if self._job is not None or not self.terms_steps:
            return
        if len(self.terms_steps) == 1:
            self._set_terms_target("new")
            self.match_actions["contains" if self.terms_steps[0]["contains"] else "whole"].setChecked(True)
            self.terms_edit.setPlainText(self.terms_steps[0]["text"])
            self._sync_steps_bar()
            return
        popped = self.terms_steps[-1]
        remaining = self.terms_steps[:-1]
        if len(remaining) == 1:
            prev = remaining[0]
            self._set_terms_target("new")
            self.match_actions["contains" if prev["contains"] else "whole"].setChecked(True)
            self._synced_step_text = prev["text"]
            self.terms_edit.setPlainText(prev["text"])
        else:
            self._set_terms_target("results")
            self.match_actions["contains" if popped["contains"] else "whole"].setChecked(True)
            self.terms_edit.setPlainText(popped["text"])
        self._rerun_steps(remaining)

    def _remove_term_step(self, index: int) -> None:
        if self._job is not None or not (0 <= index < len(self.terms_steps)):
            return
        remaining = [step for i, step in enumerate(self.terms_steps) if i != index]
        if not remaining:
            self._clear_terms()
            return
        self._set_terms_target("results")
        self._rerun_steps(remaining)

    def _edit_term_step(self, index: int) -> None:
        if self._job is not None or not (0 <= index < len(self.terms_steps)):
            return
        chosen = self.terms_steps[index]
        remaining = [step for i, step in enumerate(self.terms_steps) if i != index]
        self.match_actions["contains" if chosen["contains"] else "whole"].setChecked(True)
        self.terms_edit.setPlainText(chosen["text"])
        self.terms_edit.setFocus()
        if not remaining:
            self._clear_terms()
            return
        self._set_terms_target("results")
        self._rerun_steps(remaining)

    def _on_terms_done(self, result: object) -> None:
        data = dict(result)  # type: ignore[arg-type]
        steps = data.pop("_ui_steps", [{"text": self.terms_edit.toPlainText(), "terms": data["terms"], "contains": data["contains"]}])
        clear_input = data.pop("_clear_input", False)
        self.terms_marks = data.pop("_kept_marks", {})
        if not any(self.terms_marks.values()) and self.terms_only_marked_box.isChecked():
            self._check_terms_only_marked(False)
        self.terms_steps, self._terms_scope = steps, data.pop("_scope", None)  # cancelada, o escopo das etapas de antes fica
        self.terms_result = data
        if clear_input:
            self._synced_step_text = ""
            self.terms_edit.clear()
        elif len(steps) == 1 and self.terms_target_actions["new"].isChecked():
            self._synced_step_text = steps[0]["text"]
        self._sync_steps_bar()
        for table, _counts in self.terms_result["hits"]:
            item = QListWidgetItem(tr("search.found_item", table=table, count=num(self.terms_result["rows"][table])))
            item.setData(Qt.ItemDataRole.UserRole, table)
            self.terms_found.addItem(item)
        self._show_terms_summary()
        self._update_export_actions()
        if self.terms_found.count():
            self.terms_found.setCurrentRow(0)  # a primeira ja escolhida

    def _show_terms_summary(self) -> None:
        result = self.terms_result
        if result is None:  # dono 17/12: o titulo "Encontrados (0)" antes, como "Nao encontrados (0)"
            self.terms_summary.setText(tr("terms.found_title", count=num(0)))
            missing_title = tr("terms.not_found", count=num(0))
            self.not_found_title.setText(missing_title)
            self.not_found_edit.setAccessibleName(missing_title)
            self.not_found_copy.setEnabled(False)
            return
        missing = not_found(result)
        all_terms = active_terms(result)
        rows = sum(result["rows"].values())
        found = counted("terms.found", len(all_terms), found=num(max(0, len(all_terms) - len(missing))))
        summary = tr("terms.summary", found=found, rows=counted("terms.rows", rows),
                     tables=counted("terms.tables", len(result["hits"])))
        if result.get("only"):  # Tabela atual: diz onde pesquisou, para o termo nunca parecer ausente do banco
            summary = tr("terms.summary_only", summary=summary, table=result["only"])
        steps = result.get("steps") or [{"contains": result["contains"]}]
        mode = " → ".join(tr("terms.contains" if step["contains"] else "terms.whole") for step in steps)
        self.terms_summary.setText(tr("terms.summary_mode", summary=summary, mode=mode))
        missing_title = tr("terms.not_found", count=num(len(missing)))
        self.not_found_title.setText(missing_title)
        self.not_found_edit.setAccessibleName(missing_title)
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

    def _reset_term_marks(self) -> None:
        self.terms_marks = {}
        if hasattr(self, "terms_model"):
            self.terms_model.marks = set()
            self._check_terms_only_marked(False)
            self._show_term_mark_tools(False)

    def _show_term_mark_tools(self, visible: bool) -> None:
        # so com linha marcada na tabela mostrada
        self.terms_only_marked_box.setVisible(visible)
        self.terms_unmark_button.setVisible(visible)

    def _check_terms_only_marked(self, checked: bool) -> None:
        self.terms_only_marked_box.blockSignals(True)
        self.terms_only_marked_box.setChecked(bool(checked))
        self.terms_only_marked_box.blockSignals(False)

    def _set_terms_only_marked(self, checked: bool) -> None:
        self._check_terms_only_marked(checked)
        self._show_term_table(self._term_table())

    def terms_marked_count(self) -> int:
        if self.terms_result is None:
            return 0
        return sum(len(keys) for table, keys in self.terms_marks.items() if table in self.terms_result["rows"])

    def toggle_current_term_mark(self) -> None:
        if self.tabs.currentWidget() is not self.terms_page or self.terms_model.rowCount() == 0:
            return
        index = self.terms_table.currentIndex()
        selected = self.terms_table.selectedIndexes()
        if selected and index not in selected:
            index = selected[0]
        index = self.terms_proxy.mapToSource(index)
        if index.isValid():
            self.terms_model.toggle_mark(index.row())

    def unmark_all_terms(self) -> None:
        if self.terms_model.marks:
            self.terms_model.marks.clear()
            self.terms_model.marks_reset()

    def _term_marks_changed(self) -> None:
        table = self._term_table()
        marks = self.terms_marks.get(table, set())
        if not marks and self.terms_only_marked_box.isChecked():
            self._set_terms_only_marked(False)
            return
        self._update_terms_info(table, self.terms_model.rowCount())
        self._update_export_actions()

    def _update_terms_info(self, table: str, loaded_count: int) -> None:
        if self.terms_result is None or not table or table not in self.terms_result["rows"]:
            self.terms_info.clear()
            self._show_term_mark_tools(False)
            return
        marks = self.terms_marks.get(table, set())
        # a linha desmarcada fica na grade ate a proxima consulta: o total nunca e menor que as linhas na tela
        only_marked = self.terms_only_marked_box.isChecked() and bool(marks)
        total = max(len(marks), loaded_count) if only_marked else self.terms_result["rows"][table]
        text = counted("status.showing", total, table=table, loaded=num(loaded_count))
        if marks:
            text += counted("mark.count", len(marks))
        self._show_term_mark_tools(bool(marks))
        self._set_message(self.terms_info, text, log=False)

    def _keep_pasted_terms(self) -> None:
        """F5, outro banco e Fechar em "No resultado": a lista colada so esta na etapa 1 e volta para a caixa."""
        if self.terms_steps and not self.terms_edit.toPlainText():
            self.terms_edit.setPlainText(self.terms_steps[0]["text"])

    def _clear_terms(self, keep_steps: bool = False) -> None:
        # sem resultado: lista, grade, resumo e nao encontrados vazios (a caixa dos termos fica)
        self.terms_result, self.terms_loading, self.terms_shown, self.terms_left = None, "", "", False
        if not keep_steps:
            self.terms_steps, self._terms_scope, self._synced_step_text = [], None, ""
            self._set_terms_target("new")
            self._reset_term_marks()
            self.terms_edit.set_steps([])
        self._terms_request += 1
        self.terms_found.blockSignals(True)
        self.terms_found.clear()
        self.terms_found.blockSignals(False)
        self.terms_model.set_rows([])
        self.terms_info.clear()
        self._show_term_mark_tools(False)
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
        marks = self.terms_marks.get(table, set())
        if not marks and self.terms_only_marked_box.isChecked():
            self._check_terms_only_marked(False)
        only_keys = list(marks) if self.terms_only_marked_box.isChecked() and marks else None
        query, params = table_hits(self.terms_result, table, self.manager, keyed=True, marked=only_keys)
        manager, limit = self.manager, self._page_rows(self.terms_table)
        self.terms_rows = limit
        self._terms_request += 1
        self.terms_loading = table
        self._update_export_actions()  # "Carregando" so depois de 1 s (_show_busy)
        self._run(self._terms_request, lambda _report: (table, manager.fetch_rows(query, params, limit)),
                  self._on_term_rows, self._on_term_rows_error)

    def _on_term_rows(self, request_id: int, result: object) -> None:
        if request_id != self._terms_request or self.terms_result is None:
            return
        self.terms_loading = ""
        table, rows = result  # type: ignore[misc]
        # a mesma tabela de novo (outro Linhas): ficam as ocultas e as larguras, como nas outras grades (auditoria 15/12)
        layout = self._layout_of(self.terms_table) if table == self.terms_shown and not self.terms_left else None
        self.terms_model.marks = self.terms_marks.setdefault(table, set())
        # so as colunas da tabela, com os nomes dela (sem coluna Termo: BRIEF 19 d)
        self.terms_model.set_rows(rows, self.terms_result["columns"][table])
        self._place_mark_column(self.terms_table)
        self.terms_table.sortByColumn(-1, Qt.SortOrder.AscendingOrder)
        if layout is None:
            self._fit_columns(self.terms_table)
        else:
            self._set_layout(self.terms_table, layout)
        self.terms_shown, self.terms_left = table, False
        self._update_terms_info(table, len(rows))
        self._update_export_actions()

    def _on_term_rows_error(self, request_id: int, message: str) -> None:
        if request_id == self._terms_request:
            self.terms_loading = ""
            self._update_export_actions()
            self.terms_rows = 0  # as linhas pedidas nao vieram: o proximo Ajustar a janela tenta de novo (PR 35)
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
        """Todas as linhas achadas da tabela escolhida (ou so as marcadas dela, se houver marcas e o usuario escolher),
        com cabecalho, separadas por TAB: colar no Excel da exatamente as linhas achadas, com as colunas da tabela."""
        table = self._term_table()
        if self.manager is None or self.terms_result is None or not table:
            return
        marks = self.terms_marks.get(table, set())
        only_marked = False
        if marks:
            choice = self.ask_terms_marked("action.copy", "terms.ask_copy", len(marks))
            if choice is None:
                return
            only_marked = choice
        manager, columns = self.manager, self.terms_result["columns"][table]
        query, params = table_hits(self.terms_result, table, manager, marked=list(marks) if only_marked else None)
        self._copy_request += 1

        def rows_text(_report) -> tuple[str, int]:
            rows = [list(row.values()) for row in manager.fetch_rows(query, params)]
            return rows_to_tsv(rows, columns), len(rows)

        self._run(self._copy_request, rows_text, self._on_hits_copied, self._on_copy_error)

    def _on_hits_copied(self, request_id: int, result: object) -> None:
        if request_id == self._copy_request:
            text, rows = result  # type: ignore[misc]
            self.copy_text(text, counted("copied.hits", rows))

    def _on_copy_error(self, request_id: int, message: str) -> None:
        if request_id == self._copy_request:
            self._set_message(self.status_label, tr("status.error", message=message), error=True)
