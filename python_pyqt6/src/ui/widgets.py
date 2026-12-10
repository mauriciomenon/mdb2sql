# Pecas da janela principal: campo do caminho que mostra o fim do caminho longo, a mensagem da barra de baixo numa
# linha e a barra que quebra a linha
# !T: PathEdit elides on the left when it has no focus (the file name stays visible, like Zig's ElideLeft);
# !T: FlowLayout wraps its items to the next line when the width is short, and gives the spare width of each line to
# !T: its horizontally expanding items (the search field), like the Go/Wails flex bar

from PyQt6.QtCore import QPoint, QRect, QSize, Qt
from PyQt6.QtGui import QColor, QFontMetrics, QPainter, QPalette
from PyQt6.QtWidgets import (
    QLabel, QLayout, QLayoutItem, QLineEdit, QSizePolicy, QStackedWidget,
    QStyle, QStyledItemDelegate, QStyleOptionFrame, QTabBar, QTableView, QWidget,
)


class WholeRows(QWidget):
    """O lugar da grade (`view`): altura de linhas inteiras (dono 05/12); com `footer` (aba Dados), a sobra de menos
    de 1 linha vai para a margem de baixo dele e a distancia entre a grade e a linha fica fixa."""

    def __init__(self, view: QTableView) -> None:
        super().__init__()
        self.view = view
        self.footer: QLayout | None = None
        view.setParent(self)
        self.setFocusProxy(view)
        view.horizontalHeader().geometriesChanged.connect(self.fit)  # titulos da 1a tabela: o cabecalho muda de altura

    def resizeEvent(self, event) -> None:  # noqa: N802 (Qt)
        self.fit()

    def fit(self) -> None:
        view, header, bar = self.view, self.view.horizontalHeader(), self.view.horizontalScrollBar()  # bar: sempre
        fixed = 2 * view.frameWidth() + bar.sizeHint().height() + (0 if header.isHidden() else header.sizeHint().height())
        row = view.verticalHeader().defaultSectionSize()
        height = self.height()
        if self.footer is not None and (stack := self.parentWidget()) is not None and height == stack.height():
            if not isinstance(stack, QStackedWidget) or stack.currentWidget() is self:
                m = self.footer.contentsMargins()
                total = height + m.bottom()
                want = max(0, total - min(total, fixed + max((total - fixed) // row, 0) * row))
                if want != m.bottom():
                    self.footer.setContentsMargins(m.left(), m.top(), m.right(), want)
        rows = (height - fixed) // row
        view.setGeometry(0, 0, self.width(), min(height, fixed + max(rows, 0) * row))  # 0 linha: o cabecalho


class SelectionTextDelegate(QStyledItemDelegate):
    """Celula selecionada com o texto na cor de texto destacado da paleta, legivel sobre o destaque nos dois temas.

    !T: The windows11 style fills a selected cell with Highlight but writes it with Text: in the light theme that is
    !T: black on dark blue. Other styles already use HighlightedText, so for them nothing changes
    """

    def initStyleOption(self, option, index) -> None:  # noqa: N802 (Qt)
        super().initStyleOption(option, index)
        if option.state & QStyle.StateFlag.State_Selected:
            for group in (QPalette.ColorGroup.Active, QPalette.ColorGroup.Inactive):
                option.palette.setColor(group, QPalette.ColorRole.Text,
                                        option.palette.color(group, QPalette.ColorRole.HighlightedText))


ZWSP = "\u200b"  # espaco de largura zero: ponto onde uma palavra longa pode quebrar a linha


def breakable(text: str, metrics: QFontMetrics, width: int) -> str:
    """Palavra mais larga que a linha (nome de arquivo sem espaco) pode quebrar em qualquer letra, como o
    overflow-wrap: anywhere do Tauri; as outras quebram so nos espacos."""
    return " ".join(ZWSP.join(word) if metrics.horizontalAdvance(word) > width else word for word in text.split(" "))


class ElideLabel(QLabel):
    """Mensagem da barra de baixo em UMA linha (decisao 7, igual nas 4): o que nao cabe e cortado no fim com "…"; o
    texto inteiro continua em text() (Copiar, testes), na dica e no Log."""

    def shown_text(self) -> str:
        """O texto como aparece (para os testes)."""
        return self.fontMetrics().elidedText(self.text(), Qt.TextElideMode.ElideRight, self.contentsRect().width())

    def paintEvent(self, _event) -> None:  # noqa: N802 (Qt)
        # !T: Same call QLabel uses for plain text, so the style sheet color (error, warning) still applies
        self.style().drawItemText(QPainter(self), self.contentsRect(), int(self.alignment()), self.palette(),
                                  self.isEnabled(), self.shown_text(), self.foregroundRole())


class FitLabel(QLabel):
    """Quebra na janela estreita (palavra longa: em qualquer letra) e tem a largura do texto; setas logo ao lado."""

    def __init__(self) -> None:
        super().__init__()
        self.setWordWrap(True)

    def setText(self, text: str) -> None:  # noqa: N802 (Qt)
        super().setText(breakable(text, self.fontMetrics(), 150))  # 150 px: menos que a linha na janela minima
        margins = self.contentsMargins()
        widest = max(self.fontMetrics().horizontalAdvance(line) for line in text.split("\n"))
        self.setMaximumWidth(widest + margins.left() + margins.right() + 4)

    def clear(self) -> None:
        self.setText("")


class PathEdit(QLineEdit):
    """Caminho do arquivo: sem foco e maior que o campo, mostra o fim (nome do arquivo) com "..." no comeco."""

    def paintEvent(self, event) -> None:  # noqa: N802 (Qt)
        text = self.text()
        option = QStyleOptionFrame()
        self.initStyleOption(option)
        style = self.style()
        rect = style.subElementRect(QStyle.SubElement.SE_LineEditContents, option, self)
        margins = self.textMargins()
        # !T: QLineEdit keeps 2 px between the contents rect and the text on each side
        rect = rect.adjusted(margins.left() + 2, margins.top(), -margins.right() - 2, -margins.bottom())
        metrics = self.fontMetrics()
        if self.hasFocus() or not text or metrics.horizontalAdvance(text) <= rect.width():
            super().paintEvent(event)
            return
        painter = QPainter(self)
        style.drawPrimitive(QStyle.PrimitiveElement.PE_PanelLineEdit, option, painter, self)
        painter.setPen(self.palette().color(QPalette.ColorRole.Text))
        elided = metrics.elidedText(text, Qt.TextElideMode.ElideLeft, rect.width())
        painter.drawText(rect, int(Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter), elided)

    def shown_text(self) -> str:
        """O texto como aparece sem foco (para os testes)."""
        option = QStyleOptionFrame()
        self.initStyleOption(option)
        rect = self.style().subElementRect(QStyle.SubElement.SE_LineEditContents, option, self)
        width = rect.width() - self.textMargins().left() - self.textMargins().right() - 4
        return self.fontMetrics().elidedText(self.text(), Qt.TextElideMode.ElideLeft, width)


class FlowLayout(QLayout):
    """Itens lado a lado; o que nao cabe vai para a linha de baixo. A sobra de cada linha vai para os itens que
    esticam na horizontal (campo de busca), que nunca ficam menores que a largura minima deles."""

    def __init__(self, parent: QWidget | None = None, spacing: int = 6) -> None:
        super().__init__(parent)
        self._items: list[QLayoutItem] = []
        self.setSpacing(spacing)
        self.setContentsMargins(0, 0, 0, 0)

    def addItem(self, item: QLayoutItem) -> None:  # noqa: N802 (Qt)
        self._items.append(item)

    def count(self) -> int:
        return len(self._items)

    def itemAt(self, index: int) -> QLayoutItem | None:  # noqa: N802 (Qt)
        return self._items[index] if 0 <= index < len(self._items) else None

    def takeAt(self, index: int) -> QLayoutItem | None:  # noqa: N802 (Qt)
        return self._items.pop(index) if 0 <= index < len(self._items) else None

    def expandingDirections(self) -> Qt.Orientation:  # noqa: N802 (Qt)
        return Qt.Orientation(0)

    def hasHeightForWidth(self) -> bool:  # noqa: N802 (Qt)
        return True

    def heightForWidth(self, width: int) -> int:  # noqa: N802 (Qt)
        return self._arrange(QRect(0, 0, width, 0), apply=False)

    def setGeometry(self, rect: QRect) -> None:  # noqa: N802 (Qt)
        super().setGeometry(rect)
        self._arrange(rect, apply=True)

    def sizeHint(self) -> QSize:  # noqa: N802 (Qt)
        # tudo numa linha so
        width = sum(self._width(item) for item in self._shown()) + self.spacing() * max(0, len(self._shown()) - 1)
        height = max((item.sizeHint().height() for item in self._shown()), default=0)
        margins = self.contentsMargins()
        return QSize(width + margins.left() + margins.right(), height + margins.top() + margins.bottom())

    def minimumSize(self) -> QSize:  # noqa: N802 (Qt)
        # o item mais largo sozinho numa linha
        size = QSize()
        for item in self._shown():
            size = size.expandedTo(QSize(self._width(item), item.minimumSize().height()))
        margins = self.contentsMargins()
        return size + QSize(margins.left() + margins.right(), margins.top() + margins.bottom())

    def _shown(self) -> list[QLayoutItem]:
        return [item for item in self._items if not item.isEmpty()]

    @staticmethod
    def _expands(item: QLayoutItem) -> bool:
        widget = item.widget()
        flag = QSizePolicy.PolicyFlag.ExpandFlag.value
        return widget is not None and bool(widget.sizePolicy().horizontalPolicy().value & flag)

    def _width(self, item: QLayoutItem) -> int:
        # quem estica entra com a largura minima; os outros com a largura que pedem
        if self._expands(item):
            return max(item.minimumSize().width(), item.widget().minimumWidth())
        return item.sizeHint().width()

    def _arrange(self, rect: QRect, apply: bool) -> int:
        margins = self.contentsMargins()
        area = rect.adjusted(margins.left(), margins.top(), -margins.right(), -margins.bottom())
        spacing = self.spacing()
        lines: list[list[QLayoutItem]] = [[]]
        used = 0
        for item in self._shown():
            width = self._width(item)
            if lines[-1] and used + spacing + width > area.width():
                lines.append([])
                used = 0
            used += (spacing if lines[-1] else 0) + width
            lines[-1].append(item)
        y = area.y()
        for line in lines:
            if not line:
                continue
            height = max(item.sizeHint().height() for item in line)
            if apply:
                widths = [self._width(item) for item in line]
                spare = area.width() - sum(widths) - spacing * (len(line) - 1)
                growing = [i for i, item in enumerate(line) if self._expands(item)]
                for n, i in enumerate(growing):  # a sobra dividida entre os que esticam
                    widths[i] += max(0, spare) // len(growing) + (1 if n < max(0, spare) % len(growing) else 0)
                x = area.x()
                for item, width in zip(line, widths):
                    item_height = min(height, item.sizeHint().height())
                    item.setGeometry(QRect(QPoint(x, y + (height - item_height) // 2), QSize(width, item_height)))
                    x += width + spacing
            y += height + spacing
        return y - spacing - rect.y() + margins.bottom() if y > area.y() else margins.top() + margins.bottom()


class FaintLine(QWidget):
    """Linha tenue de 1 px entre as areas (BRIEF 22): 10% da cor do texto sobre o fundo, nos dois temas; `pad` px
    vazios em cima e embaixo (alem do espacamento do layout)."""

    def __init__(self, pad: int = 0, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.pad = pad
        self.setFixedHeight(1 + 2 * pad)
        self.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)

    def color(self) -> QColor:
        back = self.palette().color(QPalette.ColorRole.Window)
        text = self.palette().color(QPalette.ColorRole.WindowText)
        return QColor.fromRgbF(*(b + (t - b) * 0.10 for b, t in zip(back.getRgbF()[:3], text.getRgbF()[:3])))

    def paintEvent(self, _event) -> None:  # noqa: N802 (Qt)
        QPainter(self).fillRect(0, self.pad, self.width(), 1, self.color())


class TabBar(QTabBar):
    """Abas com a altura fixa `height` em qualquer estilo e fonte (mockup v8: 33 px); a largura e a do estilo."""

    def __init__(self, height: int, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.tab_height = height

    def tabSizeHint(self, index: int) -> QSize:  # noqa: N802 (Qt)
        size = super().tabSizeHint(index)
        size.setHeight(self.tab_height)
        return size
