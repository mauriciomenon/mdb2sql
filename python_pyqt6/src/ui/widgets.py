# Pecas da janela principal: campo do caminho que mostra o fim do caminho longo, a mensagem da barra de baixo numa
# linha, a barra que quebra a linha, o par de botoes colados e os botoes de icone desenhado
# !T: PathEdit elides on the left when it has no focus (the file name stays visible, like Zig's ElideLeft);
# !T: FlowLayout wraps its items to the next line when the width is short, and gives the spare width of each line to
# !T: its horizontally expanding items (the search field), like the Go/Wails flex bar

from typing import Callable

from PyQt6.QtCore import QEvent, QPoint, QPointF, QRect, QRectF, QSize, Qt
from PyQt6.QtGui import QColor, QContextMenuEvent, QFontMetrics, QKeySequence, QMouseEvent, QPainter, QPainterPath, QPalette, QPen
from PyQt6.QtWidgets import QApplication, QComboBox, QHBoxLayout, QHeaderView, QLabel, QLayout, QLayoutItem, QLineEdit, QMenu, QSizePolicy, QStyle, QStyledItemDelegate, QStyleOptionFrame, QStyleOptionMenuItem, QStyleOptionViewItem, QTabBar, QTableView, QToolButton, QWidget

from ui import theme


CHECK_BOX = 13  # px: a caixa de marcar de Go e Rust (dono 10/12)


def paint_check(painter: QPainter, x: int, y: int, checked: bool) -> None:
    """A caixa de marcar do Rust e do Go (dono 10/12): CHECK_BOX px a partir de x, y, borda de controle, canto de 2 px,
    marca no traco fino. A da grade de Dados e a da caixa Colunas (dono 17/12: o estilo do Windows nao a desenhava)."""
    colors, box = theme.colors(), QRectF(x + 0.5, y + 0.5, CHECK_BOX - 1, CHECK_BOX - 1)
    painter.save()
    painter.setRenderHint(QPainter.RenderHint.Antialiasing)
    painter.setPen(QColor(colors["control_border"]))
    painter.setBrush(QColor(colors["surface"]))
    painter.drawRoundedRect(box, 2, 2)
    if checked:
        painter.setPen(QPen(QColor(colors["mark"]), 1.5))
        painter.drawPolyline([QPointF(box.x() + px, box.y() + py) for px, py in ((2.5, 6), (5, 8.5), (9.5, 3.5))])
    painter.restore()


class CheckListDelegate(QStyledItemDelegate):
    """Item de lista com caixa de marcar (a caixa Colunas): a caixa de paint_check no lugar da do estilo, que o windows11
    com a folha do tema nao desenhava (dono 17/12: as caixas sumiam), como a da grade de Dados."""

    def paint(self, painter, option, index) -> None:
        super().paint(painter, option, index)
        if (state := index.data(Qt.ItemDataRole.CheckStateRole)) is None:
            return
        view = QStyleOptionViewItem(option)
        self.initStyleOption(view, index)
        style = view.widget.style() if view.widget else QApplication.style()
        rect = style.subElementRect(QStyle.SubElement.SE_ItemViewItemCheckIndicator, view, view.widget)
        # !T: QListWidgetItem gives the check state back as an int (2), the table model as the enum: Qt.CheckState takes both
        checked = Qt.CheckState(state) == Qt.CheckState.Checked
        paint_check(painter, rect.x() + (rect.width() - CHECK_BOX) // 2, rect.y() + (rect.height() - CHECK_BOX) // 2, checked)


class SelectionTextDelegate(QStyledItemDelegate):
    """Celula selecionada com o texto na cor de texto destacado da paleta, legivel sobre o destaque nos dois temas.

    !T: The windows11 style fills a selected cell with Highlight but writes it with Text: in the light theme that is
    !T: black on dark blue. Other styles already use HighlightedText, so for them nothing changes
    """

    def initStyleOption(self, option, index) -> None:  # noqa: N802 (Qt)
        super().initStyleOption(option, index)
        option.features &= ~QStyleOptionViewItem.ViewItemFeature.HasCheckIndicator  # a caixa de marcar e a do paint
        if option.state & QStyle.StateFlag.State_Selected:
            for group in (QPalette.ColorGroup.Active, QPalette.ColorGroup.Inactive):
                option.palette.setColor(group, QPalette.ColorRole.Text, option.palette.color(group, QPalette.ColorRole.HighlightedText))

    def paint(self, painter, option, index) -> None:
        super().paint(painter, option, index)
        if (state := index.data(Qt.ItemDataRole.CheckStateRole)) is None:
            return
        rect = option.rect  # no meio da celula
        paint_check(painter, rect.x() + (rect.width() - CHECK_BOX) // 2, rect.y() + (rect.height() - CHECK_BOX) // 2, Qt.CheckState(state) == Qt.CheckState.Checked)

    def editorEvent(self, event, model, option, index) -> bool:  # noqa: N802 (Qt); a caixa marca no clique na celula toda
        state = index.data(Qt.ItemDataRole.CheckStateRole)
        if state is None or not isinstance(event, QMouseEvent) or event.button() != Qt.MouseButton.LeftButton:
            return super().editorEvent(event, model, option, index)
        if event.type() != QEvent.Type.MouseButtonRelease:
            return event.type() in (QEvent.Type.MouseButtonPress, QEvent.Type.MouseButtonDblClick)
        return model.setData(index, (Qt.CheckState.Unchecked if state == Qt.CheckState.Checked else Qt.CheckState.Checked).value, Qt.ItemDataRole.CheckStateRole)

    def sizeHint(self, option, index) -> QSize:  # noqa: N802 (Qt); a lista de tabelas na altura da linha da grade
        return QSize(super().sizeHint(option, index).width(), option.fontMetrics.height() + 8)  # = grids.py (27 px)


ZWSP = "\u200b"  # espaco de largura zero: ponto onde uma palavra longa pode quebrar a linha


def breakable(text: str, metrics: QFontMetrics, width: int) -> str:
    """Palavra mais larga que a linha (nome de arquivo sem espaco) pode quebrar em qualquer letra, como o
    overflow-wrap: anywhere do Tauri; as outras quebram so nos espacos."""
    return " ".join(ZWSP.join(word) if metrics.horizontalAdvance(word) > width else word for word in text.split(" "))


def selectable(*labels: QLabel) -> None:  # o mouse seleciona e o Ctrl+C copia, como no Go e no Rust (dono 10/12)
    for label in labels:
        label.setTextInteractionFlags(label.textInteractionFlags() | Qt.TextInteractionFlag.TextSelectableByMouse)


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


class BreakableLabel(QLabel):
    """Rotulo com os pontos de quebra de breakable() (ZWSP): o Ctrl+C da selecao sai sem eles. Sem o menu de clique
    direito do Qt (o Copiar dele levava os ZWSP; PR 34), como os rotulos do Zig."""

    def __init__(self, *args) -> None:
        super().__init__(*args)
        self.setContextMenuPolicy(Qt.ContextMenuPolicy.NoContextMenu)

    def keyPressEvent(self, event) -> None:  # noqa: N802 (Qt)
        if not (event.matches(QKeySequence.StandardKey.Copy) and self.hasSelectedText()):
            return super().keyPressEvent(event)
        QApplication.clipboard().setText(self.selectedText().replace(ZWSP, ""))


NBSP = "\u00a0"  # espaco que nao quebra a linha


class ItemsLabel(BreakableLabel):
    """Itens separados por " · " ("0 linhas de entrada · Exato · Todas as tabelas") que quebram a linha so entre eles,
    depois do "·", nunca com o "·" no comeco da linha (padronizar 16/12, ALVOS 15): os outros espacos nao quebram;
    text() e o Ctrl+C devolvem o texto com os espacos normais."""

    def setText(self, text: str) -> None:  # noqa: N802 (Qt)
        super().setText(text.replace(" ", NBSP).replace(f"{NBSP}·{NBSP}", f"{NBSP}· "))

    def text(self) -> str:
        return super().text().replace(NBSP, " ")

    def selectedText(self) -> str:  # noqa: N802 (Qt)
        return super().selectedText().replace(NBSP, " ")


class FitLabel(BreakableLabel):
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

    def __init__(self, parent: QWidget | None = None, spacing: int = 6, line_spacing: int | None = None, right: bool = False) -> None:
        super().__init__(parent)
        self._items: list[QLayoutItem] = []
        self.setSpacing(spacing)
        # line_spacing: entre as linhas que quebram (sem ele, o spacing); right: a linha sem item que estica encosta a
        # direita, como o justify-content: flex-end de Go e Rust
        self.line_spacing, self.right = spacing if line_spacing is None else line_spacing, right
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
            widths = [self._width(item) for item in line]
            spare = area.width() - sum(widths) - spacing * (len(line) - 1)
            growing = [i for i, item in enumerate(line) if self._expands(item)]
            for n, i in enumerate(growing):  # a sobra dividida entre os que esticam
                widths[i] += max(0, spare) // len(growing) + (1 if n < max(0, spare) % len(growing) else 0)
            heights = [max(item.heightForWidth(w) if item.hasHeightForWidth() else item.sizeHint().height(),
                           item.minimumSize().height()) for item, w in zip(line, widths)]
            height = max(heights)
            if apply:
                x = area.x() + (max(0, spare) if self.right and not growing else 0)
                for item, width, item_height in zip(line, widths, heights):
                    item.setGeometry(QRect(QPoint(x, y + (height - item_height) // 2), QSize(width, item_height)))
                    x += width + spacing
            y += height + self.line_spacing
        return y - self.line_spacing - rect.y() + margins.bottom() if y > area.y() else margins.top() + margins.bottom()


def faint(palette: QPalette) -> QColor:
    """A cor da linha tenue (BRIEF 22): 10% da cor do texto sobre o fundo, nos dois temas."""
    back, text = palette.color(QPalette.ColorRole.Window), palette.color(QPalette.ColorRole.WindowText)
    return QColor.fromRgbF(*(b + (t - b) * 0.10 for b, t in zip(back.getRgbF()[:3], text.getRgbF()[:3])))


LINE_PAD = 4  # px vazios em cima e embaixo da linha tenue: o margin 4px 0 do hr.faint de Go e Rust (padronizar 16/12)


class FaintLine(QWidget):
    """Linha tenue de 1 px entre as areas (BRIEF 22); `pad` px vazios em cima e embaixo (alem do espacamento do layout)."""

    def __init__(self, pad: int = LINE_PAD, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.pad = pad
        self.setFixedHeight(1 + 2 * pad)
        self.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)

    def paintEvent(self, _event) -> None:  # noqa: N802 (Qt)
        QPainter(self).fillRect(0, self.pad, self.width(), 1, faint(self.palette()))


class TextButton(QToolButton):
    """Botao de texto da linha (Colunas, os pares colados) com a largura de um botao de Go e Rust: o texto, o padding da
    folha (BUTTON_PAD) e a borda de cada lado (o QToolButton do Qt soma dois espacos e 3 px ao texto)."""

    def sizeHint(self) -> QSize:  # noqa: N802 (Qt)
        text = self.fontMetrics().horizontalAdvance(self.text().replace("&", ""))
        borders = 1 if self.property("segment") == "last" else 2  # o 2o do par nao tem a borda da esquerda (theme.SHEET)
        return QSize(text + 2 * theme.BUTTON_PAD + borders, super().sizeHint().height())


EMPTY_PAD = 16  # px: da borda da grade sem linhas ate a frase, como no Go


class GridView(QTableView):
    """A grade; sem linhas, a frase de empty_text no lugar delas, na cor apagada (como Go e Rust)."""

    empty_text = ""

    def paintEvent(self, event) -> None:  # noqa: N802 (Qt)
        super().paintEvent(event)
        if self.empty_text and not self.model().rowCount():
            painter = QPainter(self.viewport())
            painter.setPen(QColor(theme.colors()["muted"]))
            area = self.viewport().rect().adjusted(EMPTY_PAD, EMPTY_PAD, -EMPTY_PAD, -EMPTY_PAD)
            painter.drawText(area, Qt.TextFlag.TextWordWrap, self.empty_text)


CHEVRON = (4, 2.5, 2)  # px: meia largura, meia altura e traco do V da lista Linhas (o do select de Go e Rust)


class RowsCombo(QComboBox):
    """A lista Linhas com o jeito de Go e Rust (decisao 9 de 05/12): a moldura, o fundo e o texto da folha e o V na cor do
    texto no meio do lugar da seta (LIST_ARROW); a folha tira a seta do estilo."""

    def paintEvent(self, event) -> None:  # noqa: N802 (Qt)
        super().paintEvent(event)
        (half_w, half_h, pen), painter = CHEVRON, QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing)
        painter.setPen(QPen(self.palette().color(QPalette.ColorRole.Text), pen))
        x, y = self.width() - theme.LIST_ARROW / 2, self.height() / 2
        painter.drawPolyline([QPointF(x - half_w, y - half_h), QPointF(x, y + half_h), QPointF(x + half_w, y - half_h)])


def segmented(actions) -> tuple[QWidget, list[QToolButton]]:
    """Dois botoes de alternar colados, um marcado, como as outras 3: Tabela atual | Todas as tabelas (aba Dados) e
    Exato | Contem (Pesquisa Avancada). A altura fica com quem chama (a da linha dele)."""
    pair, buttons = QWidget(), []
    row = QHBoxLayout(pair)
    row.setContentsMargins(0, 0, 0, 0)
    row.setSpacing(0)
    for action in actions:
        button = TextButton()
        button.setDefaultAction(action)
        button.setProperty("segment", "last" if buttons else "first")  # theme.SHEET cola os cantos de dentro
        row.addWidget(button)
        buttons.append(button)
    return pair, buttons


ICON_BOX, ICON_PEN = 16, 1.5  # px: a caixa das figuras dos icones desenhados (a do X de limpar do Qt) e o traco delas


def back_arrow(painter: QPainter) -> None:
    """A seta curva de voltar (o "desfazer"): a ponta para a esquerda e o arco para a direita e para baixo."""
    path = QPainterPath(QPointF(6.5, 3))
    path.lineTo(3.5, 6)
    path.lineTo(6.5, 9)
    path.moveTo(3.5, 6)
    path.lineTo(10, 6)
    path.arcTo(QRectF(6, 6, 8, 8), 90, -180)
    path.lineTo(5, 14)
    painter.drawPath(path)


HELP_PEN = 1.2  # o traco do ? de ajuda na caixa de ICON_BOX, como o SVG do Go e do Rust (escala com o tamanho dele)


def help_mark(painter: QPainter) -> None:
    """O ? de ajuda classico na caixa de ICON_BOX: o circulo e o ? dentro, o SVG do Go e do Rust (circle r=7 e
    path "M6 6.2a2 2 0 1 1 2.8 1.8c-.5.3-.8.7-.8 1.3v.6M8 11.8v.01"; o arco dele: centro (8, 6.17), raio 2)."""
    painter.drawEllipse(QPointF(8, 8), 7, 7)
    path = QPainterPath(QPointF(6, 6.2))
    path.arcTo(QRectF(6, 4.17, 4, 4), 181, -247.4)
    path.cubicTo(8.3, 8.3, 8, 8.7, 8, 9.3)
    path.lineTo(8, 9.9)
    path.moveTo(8, 11.8)  # o ponto do ?: um traco quase nulo com a ponta redonda
    path.lineTo(8, 11.81)
    painter.drawPath(path)


class IconButton(QToolButton):
    """Botao so com uma figura desenhada, sem moldura (autoRaise): `draw` a faz numa caixa de ICON_BOX px (o tamanho do
    icone do botao), na cor apagada da dica lida ao pintar (o tema trocado ja vale) e, com o foco, no traco fino
    (Accent), como o foco do resto da janela. O Tab chega nele; Enter e Espaco clicam."""

    def __init__(self, draw: Callable[[QPainter], None], parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.draw = draw
        self.setAutoRaise(True)

    def keyPressEvent(self, event) -> None:  # noqa: N802 (Qt)
        if event.key() in (Qt.Key.Key_Return, Qt.Key.Key_Enter):
            self.click()
        else:
            super().keyPressEvent(event)

    def paintEvent(self, event) -> None:  # noqa: N802 (Qt): o fundo da folha (passar o mouse) e a figura no meio
        super().paintEvent(event)
        self.paint_figure()

    def ink(self) -> QColor:
        """A cor da figura: a apagada da dica; com o foco, a do traco fino (Accent). Da paleta do tema: a da folha (o
        QToolButton[autoRaise]) poe a da dica com metade da opacidade, e o ? saia mais claro que o de Go e Rust (ALVOS 4)."""
        return QApplication.palette().color(QPalette.ColorRole.Accent if self.hasFocus() else QPalette.ColorRole.PlaceholderText)

    def paint_figure(self, side: float = ICON_BOX, width: float = ICON_PEN) -> None:
        # a figura de ICON_BOX levada a `side` px no meio do botao; `width`: o traco na caixa de ICON_BOX
        pen = QPen(self.ink(), width)
        pen.setCapStyle(Qt.PenCapStyle.RoundCap)
        pen.setJoinStyle(Qt.PenJoinStyle.RoundJoin)
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing)
        painter.translate((self.width() - side) / 2, (self.height() - side) / 2)
        painter.scale(side / ICON_BOX, side / ICON_BOX)
        painter.setPen(pen)
        self.draw(painter)


class HelpButton(IconButton):
    """O ? de ajuda (dono 16/12 14h): o icone classico, help_mark, do tamanho da altura da linha do texto (19 px na letra
    de 14 px, o 1lh do Go e do Rust), sem fundo nem moldura; a cor apagada da dica e, com o mouse em cima ou o foco, a
    do traco fino (Accent)."""

    def __init__(self, parent: QWidget | None = None) -> None:
        super().__init__(help_mark, parent)
        self.hover = False

    def sizeHint(self) -> QSize:  # noqa: N802 (Qt)
        line = self.fontMetrics().height()
        side = line - 1 + line % 2  # impar: a haste do ? cai no meio de uma coluna de pixels (nitida)
        return QSize(side, side)

    def ink(self) -> QColor:
        # dono 17/12: no cinza da dica, como a ajuda ao lado (o --hint de Go e Rust)
        return QApplication.palette().color(QPalette.ColorRole.Accent) if self.hover or self.hasFocus() else QColor(theme.colors()["hint"])

    def enterEvent(self, event) -> None:  # noqa: N802 (Qt)
        self.hover = True
        self.update()
        super().enterEvent(event)

    def leaveEvent(self, event) -> None:  # noqa: N802 (Qt)
        self.hover = False
        self.update()
        super().leaveEvent(event)

    def paintEvent(self, _event) -> None:  # noqa: N802 (Qt): o traco com 1 px de tela no minimo (letra pequena)
        self.paint_figure(self.height(), max(HELP_PEN, ICON_BOX / max(1, self.height())))


class EditButton(IconButton):
    """IconButton dentro de um campo de texto com o X de limpar do Qt: a esquerda do X e do tamanho dele (o addAction do
    Qt o poria a direita do X: QTBUG-59957); enquanto ele aparece, o texto do campo para antes dele."""

    def __init__(self, draw: Callable[[QPainter], None], edit: QLineEdit) -> None:
        clear = edit.findChild(QToolButton)  # o X (setClearButtonEnabled antes), o Qt o poe no lugar
        super().__init__(draw, edit)
        self.edit, self.clear = edit, clear
        self.setCursor(Qt.CursorShape.ArrowCursor)
        clear.installEventFilter(self)
        self.hide()

    def eventFilter(self, _watched, event) -> bool:  # noqa: N802 (Qt): o X mudou de lugar, este vai junto
        if event.type() in (QEvent.Type.Move, QEvent.Type.Resize):
            self._place()
        return False

    def _place(self) -> None:
        self.setGeometry(self.clear.geometry().translated(-self.clear.width(), 0))

    def setVisible(self, visible: bool) -> None:  # noqa: N802 (Qt)
        super().setVisible(visible)
        self._place()
        self.edit.setTextMargins(0, 0, self.width() if visible else 0, 0)

    def paintEvent(self, _event) -> None:  # noqa: N802 (Qt): so a figura, sem o fundo da folha, como o X
        self.paint_figure()


class TabBar(QTabBar):
    """Abas com a altura fixa `height` em qualquer estilo e fonte (mockup v8: 33 px); a largura e a do estilo."""

    def __init__(self, height: int, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.tab_height = height

    def tabSizeHint(self, index: int) -> QSize:  # noqa: N802 (Qt)
        size = super().tabSizeHint(index)
        size.setHeight(self.tab_height)
        return size

    def sizeHint(self) -> QSize:  # noqa: N802 (Qt): a linha embaixo das abas, fora delas, como Go e Rust (padronizar 16/12)
        return super().sizeHint() + QSize(0, 1)

    def minimumSizeHint(self) -> QSize:  # noqa: N802 (Qt)
        return super().minimumSizeHint() + QSize(0, 1)

    def paintEvent(self, event) -> None:  # noqa: N802 (Qt)
        # a linha tenue embaixo das abas ate a borda, como Go e Rust (a da folha, QTabWidget::pane, nao vale no
        # documentMode); o traco da escolhida fica logo acima dela
        QPainter(self).fillRect(0, self.height() - 1, self.width(), 1, self.palette().color(QPalette.ColorRole.Mid))
        super().paintEvent(event)


class SortHeader(QHeaderView):
    """Titulos das colunas que o Tab alcanca (igual nas 4): Esquerda/Direita escolhem a coluna, Enter ou Espaco
    ordenam como o clique (crescente, decrescente, sem ordem), Menu e Shift+F10 abrem o menu dela; o foco e um anel."""

    def __init__(self, parent: QWidget | None = None) -> None:
        super().__init__(Qt.Orientation.Horizontal, parent)
        self.focus_section = 0
        self.setFocusPolicy(Qt.FocusPolicy.TabFocus)

    def keyPressEvent(self, event) -> None:  # noqa: N802 (Qt)
        # so os titulos visiveis: a caixa de marcar (sem titulo) nao ordena; coluna oculta com o foco: a 1a visivel
        model = self.model()
        key, shown = event.key(), [s for s in range(self.count()) if not self.isSectionHidden(s) and model.headerData(s, Qt.Orientation.Horizontal, Qt.ItemDataRole.DisplayRole) is not None]
        if shown and self.focus_section not in shown:
            self.focus_section = shown[0]
        if key in (Qt.Key.Key_Left, Qt.Key.Key_Right) and shown:
            later = [s for s in shown if (s > self.focus_section) == (key == Qt.Key.Key_Right) and s != self.focus_section]
            self.focus_section = (later[0] if key == Qt.Key.Key_Right else later[-1]) if later else self.focus_section
            self.viewport().update()
        elif key in (Qt.Key.Key_Return, Qt.Key.Key_Enter, Qt.Key.Key_Space) and self.focus_section in shown:
            first = self.sortIndicatorSection() != self.focus_section
            descending = self.sortIndicatorOrder() == Qt.SortOrder.DescendingOrder
            self.setSortIndicator(self.focus_section if first or not descending else -1,
                                  Qt.SortOrder.AscendingOrder if first or descending else Qt.SortOrder.DescendingOrder)
        else:
            super().keyPressEvent(event)

    def event(self, event) -> bool:
        if event.type() == QEvent.Type.ShortcutOverride and event.key() in (Qt.Key.Key_Space, Qt.Key.Key_Return):
            event.accept()  # o Espaco do menu Marcar nao vale aqui
        elif event.type() == QEvent.Type.ContextMenu and event.reason() == QContextMenuEvent.Reason.Keyboard:
            self.customContextMenuRequested.emit(QPoint(self.sectionViewportPosition(self.focus_section) + 2, 2))
            return True
        return super().event(event)

    def paintEvent(self, event) -> None:  # noqa: N802 (Qt)
        super().paintEvent(event)
        painter, end = QPainter(self.viewport()), self.length() - self.offset()
        if self.count() > self.hiddenSectionCount() and end < self.width():
            # 1.5.3 (dono 14/12): a tabela termina na ultima coluna: depois dela o fundo da lista, sem o fundo nem a linha
            # de baixo do titulo (o Qt pinta ali um titulo vazio), como Go, Rust e Zig; a linha da direita dela fica
            painter.fillRect(end, 0, self.width() - end, self.height(), self.palette().color(QPalette.ColorRole.Base))
        if self.hasFocus() and self.count():
            painter.setPen(self.palette().color(QPalette.ColorRole.Accent))
            painter.drawRect(self.sectionViewportPosition(self.focus_section) + 1, 1, self.sectionSize(self.focus_section) - 3, self.height() - 4)


# Largura minima da caixa inteira dos menus, a do Tauri (1.5.3, como o Zig): os da barra e os dos botoes Exportar e
# Modelos (Menu.svelte .dropdown: 240 + 2 x 4 de margem + 2 x 1 de borda), os submenus deles (120 + 10), os de clique
# direito da grade (Grid.svelte .menu: 200 com a borda) e os submenus deles (.menu.sub, 160) e o Copiar da barra de
# status e da lista (App.svelte .context)
MENU_WIDTH, SUBMENU_WIDTH, GRID_MENU_WIDTH, GRID_SUBMENU_WIDTH, COPY_MENU_WIDTH = 250, 130, 200, 160, 150


class Menu(QMenu):
    """Menu do app como o do Tauri (1.5.3): o atalho na ponta direita do item e na cor apagada, como Go, Rust e Zig (o
    Qt poe os atalhos numa coluna alinhada a esquerda, na cor do texto), e a caixa com a largura minima do Tauri.

    !T: The style sheet draws the item without the shortcut (the tab stays in the text, so the sheet keeps its gap) and
    !T: paintEvent draws the shortcut afterwards, right-aligned like the arrow of a submenu
    """

    SHORTCUT_RIGHT = 13  # px da ponta do item ao atalho: a margem do item na folha (12) e a borda dele (1)

    def __init__(self, parent: QWidget, width: int = MENU_WIDTH) -> None:
        super().__init__(parent)
        self.setMinimumWidth(width)
        # o canto de 4 px de toda caixa de menu, como Go, Rust e Zig (theme.py: QMenu[rounded]); fora dele, transparente
        self.setProperty("rounded", True)
        self.setAttribute(Qt.WidgetAttribute.WA_TranslucentBackground)

    def initStyleOption(self, option, action) -> None:  # noqa: N802 (Qt)
        super().initStyleOption(option, action)
        label, tab, _shortcut = option.text.partition("\t")
        option.text = label + tab

    def shortcut_text(self, action) -> str:
        """O atalho que o Qt mostraria no item (o do texto depois da tabulacao ou o da acao)."""
        option = QStyleOptionMenuItem()
        QMenu.initStyleOption(self, option, action)
        return option.text.partition("\t")[2]

    def paintEvent(self, event) -> None:  # noqa: N802 (Qt)
        super().paintEvent(event)
        painter, colors = QPainter(self), QApplication.palette()  # a do tema: a folha troca a paleta do menu
        for action in self.actions():
            if not action.isVisible() or not (text := self.shortcut_text(action)):
                continue
            enabled = action.isEnabled()
            painter.setPen(colors.color(QPalette.ColorGroup.Active if enabled else QPalette.ColorGroup.Disabled,
                                        QPalette.ColorRole.PlaceholderText if enabled else QPalette.ColorRole.Text))
            painter.drawText(self.actionGeometry(action).adjusted(0, 0, -self.SHORTCUT_RIGHT, 0),
                             Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter, text)
