# Dialogos da janela principal: Sobre (Ajuda > Sobre), Colunas (ocultar/mostrar varias colunas de uma vez), as
# Preferencias (da Pesquisa Avancada e Configuracoes > Preferencias...), a
# pergunta com botoes proprios (sair com o SQLite convertido nao salvo, sair com exportacao em andamento) e o "Como a
# pesquisa compara" do ? da Pesquisa Avancada
# !T: About and Columns are opened with open() by the caller: no nested event loop, so tests and UI Automation do
# !T: not block

from pathlib import Path

from PyQt6.QtCore import QRect, QRectF, QSize, Qt, pyqtSignal
from PyQt6.QtGui import QColor, QFontMetrics, QGuiApplication, QPainter, QPalette, QPixmap
from PyQt6.QtWidgets import (
    QButtonGroup, QCheckBox, QDialog, QDialogButtonBox, QFileDialog, QGridLayout, QHBoxLayout, QLabel, QLineEdit, QListWidget,
    QListWidgetItem, QMessageBox, QProgressBar, QProgressDialog, QPushButton, QRadioButton, QStyle, QTabWidget,
    QVBoxLayout, QWidget,
)

from shared import i18n
from shared.about import LINKS, about_lines, link_html
from shared.bundle import resource
from shared.display import HELP, Notice
from shared.i18n import every_language, num, tr
from ui import theme
from ui.data_tab import DEFAULT_ROWS, rows_field
from ui.table_model import has_words, search_words
from ui.top_bar import CONTROL_HEIGHT, bar_width, button_width
from ui.widgets import BreakableLabel, CheckListDelegate, FaintLine, TabBar, breakable, selectable

# decisao 15 (01/12, igual nas 4): texto, campo e botao a pelo menos 20 px das bordas de todo dialogo; os botoes no
# canto de baixo a direita a exatamente 20 px, com 8 px entre eles
MARGIN, GAP = 20, theme.BUTTON_GAP
COLUMN_LIST_PAD = (10, 8, 10, 8)  # px: da moldura da lista da caixa Colunas aos nomes (esquerda, cima, direita, baixo), como Go
COLUMN_LIST_MIN = 80  # px: a lista da caixa Colunas, com moldura e respiro, no minimo (o min-height do .col-list do Go)
# px: cada caixa de Colunas no minimo (dono 17/12, como o Go: o meio termo, nome inteiro e sem branco demais) e o vao
# entre elas, que no Python entra na celula da grade
COLUMN_CELL_MIN, COLUMN_CELL_GAP = 160, 12
# padronizar 16/12, como o Rust (px): PREFS_GAPS, nas Preferencias, da linha das abas a 1a linha e da ultima ao OK (os 4 + 12
# e os 28 do .pref-page); ABOUT_GAPS, no Sobre, entre as linhas (a de 19 px + 5: o passo de 23-24 e a altura do Rust) e do
# texto ao Fechar (os 4 + 16 dele); HELP_GAPS, no ?, entre a frase, a tabela e as regras e delas ao Fechar (os 8 e 16 dele)
PREFS_GAPS, ABOUT_GAPS, HELP_GAPS = (16, 28), (5, 20), (8, 16)
# preferencias da Pesquisa Avancada (BRIEF 22): comparacao, onde pesquisar e as linhas que nao viram termo
TERMS_DEFAULTS = {"match": "whole", "scope": "all", "ignore_blank": True, "ignore_dash": True}
# pedido 102 (dono 16/12; as 14h: dois ou mais em encontra e em nao encontra): os exemplos da dica da caixa vazia e do
# dialogo do ?, dados iguais nos 3 idiomas e nas 4 versoes (os do Rust, grid.js): (modo, termo, encontra, nao
# encontra), {text} = o "(texto)" do idioma. test_terms confere cada um no motor (no do numero, 1234.5, 1234.50 e 1234
# sao celulas de coluna numerica; a de {text} e os outros valores, de coluna de texto). Dono ~14h58: 2 por modo, para
# caberem no espacamento padrao (a linha do numero saiu; a regra dele fica no ?, como o grid.js do Rust) e o Exato nao
# acha "ABC" (era "ABC 123": mais curto e mostra que um pedaco nao basta). Dono 17/12 (mais exemplos, se couber): 3 por
# modo, o terceiro com um codigo curto (U9A), mais estreito que os outros em cada coluna, como o grid.js do Rust
EXAMPLES = (("whole", "ABC-123", "ABC-123, abc-123", "ABC-1234, AB"), ("whole", "ação", "Ação, ACAO", "reação, ações"),
            ("whole", "U9A", "U9A, u9a", "U19A, U9A1"),
            ("contains", "ABC", "ABC-123, xabcx", "AB-C, A BC"), ("contains", "ação", "Reação, ACAO 1", "aça, ações"),
            ("contains", "U9", "U9A, XU9", "U19A, U 9"))
# botao em destaque (a acao principal da area: Pesquisar, Salvar, Copiar dos nao encontrados), na cor de destaque;
# nunca num dialogo
# !T: The windows11 style draws a default QPushButton almost like the others, so the emphasis is a style sheet
MAIN_BUTTON_STYLE = (
    "QPushButton { background: palette(highlight); color: palette(highlighted-text); border: 1px solid palette(highlight);"
    " border-radius: 4px; } QPushButton:hover { border-color: palette(highlighted-text); }"
    " QPushButton:pressed { background: palette(dark); } QPushButton:disabled { background: palette(shadow);"
    " color: palette(bright-text); border-color: palette(shadow); }")


def emphasize(button: QPushButton) -> None:
    """O botao em destaque da area, o unico caminho: a marca "main" (a janela reaplica a folha nos marcados quando o
    tema muda) e a cor de destaque."""
    button.setProperty("main", True)
    button.setStyleSheet(MAIN_BUTTON_STYLE)


def plain(key: str) -> str:
    return tr(key).replace("&", "")


def examples(mode: str | None = None) -> list[tuple[str, str, str, str]]:
    """Os exemplos de um modo (sem modo, todos): (modo, termo, acha, nao acha), com o "(texto)" do idioma."""
    return [(m, term, finds, misses.format(text=tr("terms.as_text"))) for m, term, finds, misses in EXAMPLES if mode in (None, m)]


def _title(layout: QVBoxLayout, key: str) -> None:
    # titulo do grupo, em cinza (o texto de fundo da paleta: legivel nos dois temas)
    label = QLabel(plain(key))
    label.setForegroundRole(QPalette.ColorRole.PlaceholderText)
    layout.addWidget(label)


def _radios(layout: QVBoxLayout, key: str, options: list[tuple[str, str]], current: str,
            parent: QWidget) -> dict[str, QRadioButton]:
    _title(layout, key)
    group, radios = QButtonGroup(parent), {}
    for value, text in options:
        radio = QRadioButton(text)
        radio.setChecked(value == current)
        group.addButton(radio)
        layout.addWidget(radio)
        radios[value] = radio
    return radios


def _checked(radios: dict[str, QRadioButton]) -> str:
    return next(value for value, radio in radios.items() if radio.isChecked())


class SearchOptions(QWidget):
    """Os 3 grupos das preferencias da Pesquisa Avancada, um item por linha, com uma linha tenue entre eles."""

    def __init__(self, values: dict, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        layout = QVBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(6)
        self.match = _radios(layout, "menu.terms_match", [("whole", plain("terms.whole")),
                                                         ("contains", plain("terms.contains"))], values["match"], self)
        for radio in self.match.values():  # 1.5.3: o que cada comparacao faz, como Go, Rust e Zig
            radio.setToolTip(tr("terms.match_tip"))
        layout.addWidget(FaintLine())
        self.scope = _radios(layout, "scope.name", [("table", plain("scope.table")), ("all", plain("scope.all"))],
                             values["scope"], self)
        layout.addWidget(FaintLine())
        _title(layout, "terms.input_lines")
        self.blank = QCheckBox(tr("terms.ignore_blank"))
        self.blank.setChecked(values["ignore_blank"])
        self.dash = QCheckBox(tr("terms.ignore_dash"))
        self.dash.setChecked(values["ignore_dash"])
        layout.addWidget(self.blank)
        layout.addWidget(self.dash)
        layout.addStretch(1)

    def values(self) -> dict:
        return {"match": _checked(self.match), "scope": _checked(self.scope), "ignore_blank": self.blank.isChecked(),
                "ignore_dash": self.dash.isChecked()}


def _ok_cancel(dialog: QDialog) -> QHBoxLayout:
    ok = QPushButton(tr("button.ok"))
    ok.setDefault(True)  # Enter; sem cor de destaque nos dialogos (decisao 3, igual nas 4): o padrao so tem a borda mais forte
    ok.clicked.connect(dialog.accept)
    cancel = QPushButton(tr("button.cancel"))
    cancel.clicked.connect(dialog.reject)
    same_size([ok, cancel], every_language("button.ok") + every_language("button.cancel"))
    row = QHBoxLayout()
    row.setSpacing(GAP)
    row.addStretch(1)
    row.addWidget(ok)
    row.addWidget(cancel)
    return row


def _focus_default(dialog: QDialog) -> None:
    """Dono 14/12, como nas outras 3: o foco ao abrir no botao padrao (Enter); a borda mais forte segue o foco (theme.py).
    Chamar com os botoes ja na caixa (antes disso o Qt perde o foco ao mudar o pai)."""
    next(button for button in dialog.findChildren(QPushButton) if button.isDefault()).setFocus()


class TermsPreferences(QDialog):
    """Botao Preferencias... da Pesquisa Avancada: vale para as proximas pesquisas desta execucao (nao grava)."""

    def __init__(self, values: dict, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.setWindowTitle(tr("terms.prefs_title"))
        self.setMinimumWidth(340)
        self.options = SearchOptions(values)
        layout = QVBoxLayout(self)
        layout.setContentsMargins(MARGIN, MARGIN, MARGIN, MARGIN)
        layout.setSpacing(PREFS_GAPS[1])
        layout.addWidget(self.options)
        layout.addLayout(_ok_cancel(self))
        selectable(*self.findChildren(QLabel))  # texto copiavel em toda caixa (dono 10/12, so o Python e o Go/Rust)
        _focus_default(self)


class Preferences(QDialog):
    """Configuracoes > Preferencias...: Geral (o que o menu Configuracoes tem) e Pesquisa Avancada (os padroes)."""

    def __init__(self, general: dict, terms: dict, terms_first: bool, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.setWindowTitle(tr("prefs.title"))
        self.setMinimumWidth(460)
        page = QWidget()
        layout = QVBoxLayout(page)
        layout.setContentsMargins(0, PREFS_GAPS[0], 0, 0)
        layout.setSpacing(6)
        self.theme = _radios(layout, "menu.theme", [(name, plain(f"theme.{name}")) for name in ("system", "light", "dark")],
                             general["theme"], self)
        layout.addWidget(FaintLine())
        self.language = _radios(layout, "menu.language", [(code, plain(f"language.{code}")) for code in i18n.LANGUAGES],
                                general["language"], self)
        layout.addWidget(FaintLine())
        self.scope = _radios(layout, "menu.search_scope", [("table", plain("scope.table")), ("all", plain("scope.all"))],
                             general["scope"], self)
        layout.addWidget(FaintLine())
        # 1.5.4 (dono 15/12): as Linhas com que o programa abre (a ultima e Ajustar a janela). Dono 16/12: o controle da aba
        # Dados numa linha (as 5 opcoes em lista passavam da janela de 1280x800 em Go e Rust), nas 4
        rows, label, self.rows = rows_field(general.get("rows", DEFAULT_ROWS))
        label.setText(plain("prefs.rows"))
        layout.addWidget(rows)
        layout.addWidget(FaintLine())
        self.show_null = QCheckBox(plain("settings.show_null"))
        self.show_null.setChecked(general["show_null"])
        layout.addWidget(self.show_null)
        layout.addWidget(FaintLine())
        _title(layout, "prefs.default_dir")
        self.default_dir = QLineEdit(general["default_dir"])  # a pasta em uso; vazio volta a Downloads
        self.default_dir.setAccessibleName(plain("prefs.default_dir"))
        self.choose_dir = QPushButton(tr("button.choose"))
        self.choose_dir.clicked.connect(self._choose_dir)
        same_size([self.choose_dir], every_language("button.choose"))
        row = QHBoxLayout()
        row.setSpacing(GAP)
        row.addWidget(self.default_dir, 1)
        row.addWidget(self.choose_dir)
        layout.addLayout(row)
        layout.addStretch(1)
        self.terms = SearchOptions(terms)
        terms_page = QWidget()
        terms_layout = QVBoxLayout(terms_page)
        terms_layout.setContentsMargins(0, PREFS_GAPS[0], 0, 0)
        terms_layout.addWidget(self.terms)
        self.tabs = QTabWidget()  # padronizar 16/12: as abas de 29 px e a linha embaixo do Rust, sem a moldura do pane
        self.tabs.setTabBar(TabBar(CONTROL_HEIGHT))
        self.tabs.setDocumentMode(True)
        self.tabs.tabBar().setDrawBase(False)
        self.tabs.addTab(page, tr("prefs.general"))
        self.tabs.addTab(terms_page, tr("tab.terms"))
        self.tabs.setCurrentIndex(1 if terms_first else 0)  # aberta da Pesquisa Avancada: ja na aba dela
        outer = QVBoxLayout(self)
        outer.setContentsMargins(MARGIN, MARGIN, MARGIN, MARGIN)
        outer.addWidget(self.tabs)
        outer.addLayout(_ok_cancel(self))
        # o QTabWidget pede uns px a mais que as abas e a maior pagina (CT_TabWidget do Qt), que ficam embaixo dela: tirados
        # do vao, a ultima linha fica a PREFS_GAPS[1] do OK
        self.ensurePolished()
        pages = max(self.tabs.widget(n).sizeHint().height() for n in range(self.tabs.count()))
        outer.setSpacing(PREFS_GAPS[1] - (self.tabs.sizeHint().height() - self.tabs.tabBar().sizeHint().height() - pages))
        selectable(*self.findChildren(QLabel))
        _focus_default(self)

    def general(self) -> dict:
        return {"theme": _checked(self.theme), "language": _checked(self.language), "scope": _checked(self.scope),
                "rows": self.rows.currentData(), "show_null": self.show_null.isChecked(),
                "default_dir": self.default_dir.text().strip()}

    def _choose_dir(self) -> None:
        chosen = QFileDialog.getExistingDirectory(self, plain("prefs.default_dir"), self.default_dir.text().strip())
        if chosen:
            self.default_dir.setText(str(Path(chosen)))


def same_size(buttons: list, texts: list[str]) -> None:
    """Os botoes de uma caixa com a mesma largura e altura, iguais nas 4 versoes (decisoes 1 e 2 de 01/12): os 29 px
    da barra de cima e o maior texto de `texts` (os 3 idiomas) com 16 px de cada lado, nunca mais estreitos que os
    botoes da barra de cima; a caixa nao muda com o idioma nem com o texto de cada botao."""
    metrics = QPushButton().fontMetrics()  # !T: the font of the dialog buttons, as the top bar measures its own
    width = max(button_width(metrics, texts), bar_width(metrics))
    for button in buttons:
        button.setFixedSize(width, CONTROL_HEIGHT)


def message_margins(box: QMessageBox) -> None:
    """A pergunta do Qt (exportar, substituir) com a margem dos outros dialogos: o estilo dava 11 px e 6 entre botoes."""
    box.layout().setContentsMargins(MARGIN, MARGIN, MARGIN, MARGIN)
    box.layout().setVerticalSpacing(7)  # texto, linha vazia, botoes: 2 x 7 = 14 px ate os botoes, como Go, Rust e Zig
    box.findChild(QDialogButtonBox).layout().setSpacing(GAP)


# a caixa de andamento (dono 17/12: nao muda de tamanho durante o trabalho): no minimo e no maximo 460 e 640 px de texto
# dentro das bordas, como o Rust (a mais larga quebra a linha)
PROGRESS_WIDTHS = (502, 682)


def widest_text(texts: list[str]) -> str:
    """O texto mais largo em pixels na letra das caixas: o mais longo em letras pode ser mais estreito (cubic no PR 36:
    "MMM" e mais largo que "iiiii") e a caixa de andamento, fixa nele, cortaria o outro."""
    return max(texts, key=QFontMetrics(QGuiApplication.font()).horizontalAdvance, default="")


class ProgressDialog(QProgressDialog):
    """Progresso com Cancelar (exportar, Salvar, Pesquisa Avancada) com a margem dos outros dialogos. `widest`: o texto
    mais largo que o trabalho pode mostrar (o nome de tabela mais longo do arquivo); a caixa nasce no tamanho dele e nao
    muda mais (dono 17/12: ela mudava com o nome de cada tabela).

    !T: QProgressDialog places its label, bar and button by hand (no QLayout), with the style margins (11 px) and the
    !T: label at y=0; they are placed again here after its own layout, and sizeHint counts the same parts
    """

    def __init__(self, label: str, parent: QWidget, widest: str = "") -> None:
        super().__init__(label, tr("button.cancel"), 0, 0, parent)
        self.widest = widest or label
        same_size([self.findChild(QPushButton)], every_language("button.cancel"))  # como os outros (decisao 2)
        self.findChild(QLabel).setWordWrap(True)  # o texto mais largo que o maximo quebra a linha
        self.setFixedSize(self.sizeHint())  # ja no tamanho final e fixo: o setLabelText do Qt so o aumentava

    def _parts(self) -> tuple[QLabel, QProgressBar, QPushButton]:
        return self.findChild(QLabel), self.findChild(QProgressBar), self.findChild(QPushButton)

    def sizeHint(self) -> QSize:  # noqa: N802 (Qt)
        label, bar, button = self._parts()
        if label is None or bar is None or button is None:
            return super().sizeHint()
        metrics, texts = label.fontMetrics(), (label.text(), self.widest)
        low, high = PROGRESS_WIDTHS
        width = min(max(low, button.width() + 2 * MARGIN, *(metrics.horizontalAdvance(t) + 2 * MARGIN for t in texts)), high)
        flags = Qt.AlignmentFlag.AlignLeft.value | Qt.TextFlag.TextWordWrap.value  # PyQt6: enums de tipos diferentes so somam em int
        text_h = max(metrics.boundingRect(QRect(0, 0, width - 2 * MARGIN, high), flags, t).height() for t in texts)
        return QSize(width, text_h + bar.sizeHint().height() + button.height() + 2 * MARGIN + 2 * GAP)

    def _place(self) -> None:
        label, bar, button = self._parts()
        if label is None or bar is None or button is None:
            return  # ainda sendo montado pelo QProgressDialog
        inner = self.width() - 2 * MARGIN
        button.move(self.width() - MARGIN - button.width(), self.height() - MARGIN - button.height())
        bar.setGeometry(MARGIN, button.y() - GAP - bar.sizeHint().height(), inner, bar.sizeHint().height())
        label.setGeometry(MARGIN, MARGIN, inner, bar.y() - GAP - MARGIN)

    def resizeEvent(self, event) -> None:  # noqa: N802 (Qt)
        super().resizeEvent(event)
        self._place()

    def changeEvent(self, event) -> None:  # noqa: N802 (Qt)
        super().changeEvent(event)  # !T: a style change makes QProgressDialog lay out again
        self._place()


class AboutDialog(QDialog):
    def __init__(self, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.setWindowTitle(tr("about.title"))

        icon = QLabel()
        icon.setPixmap(
            QPixmap(str(resource("mdb2sql.png"))).scaled(
                72, 72, Qt.AspectRatioMode.KeepAspectRatio, Qt.TransformationMode.SmoothTransformation
            )
        )
        # so as linhas tecnicas, iguais nas 4 versoes (BRIEF 18 b), na fonte do app (uma fonte so: 18 e);
        # selecionaveis para copiar o commit
        self.lines: list[QLabel] = []
        text = QVBoxLayout()
        text.setSpacing(ABOUT_GAPS[0])
        for line in about_lines():
            label = QLabel(line)
            label.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
            self.lines.append(label)
            text.addWidget(label)
        self.title = self.lines[0]
        # GitHub / GitLab: os dois links numa linha, abrem no navegador padrao, tambem por Tab + Enter
        self.links = [QLabel(" / ".join(link_html(url, label) for label, url in LINKS))]
        self.links[0].setOpenExternalLinks(True)
        self.links[0].setTextInteractionFlags(Qt.TextInteractionFlag.TextBrowserInteraction)
        self.links[0].setAccessibleName(" / ".join(f"{label} {url}" for label, url in LINKS))
        text.addWidget(self.links[0])
        top = QHBoxLayout()
        top.setSpacing(16)
        top.addWidget(icon, 0, Qt.AlignmentFlag.AlignTop)
        top.addLayout(text, 1)

        buttons = QDialogButtonBox()
        close = buttons.addButton(tr("button.close"), QDialogButtonBox.ButtonRole.AcceptRole)
        close.setDefault(True)  # Enter
        same_size([close], every_language("button.close"))
        buttons.accepted.connect(self.accept)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(MARGIN, MARGIN, MARGIN, MARGIN)
        layout.setSpacing(ABOUT_GAPS[1])
        layout.addLayout(top)
        layout.addWidget(buttons)
        _focus_default(self)


QUESTION_WIDTH, QUESTION_TEXT = 580, 538  # perguntas ao sair: a caixa e onde o texto quebra (dono 13/12: 1 linha em en/es), as 4
HELP_WIDTH, HELP_TEXT = 682, 640  # o ? da Pesquisa Avancada: 640 px de texto dentro das bordas, como Go e Rust (revisao 17/12)
HELP_SIDES = 32  # px: o ? nunca mais largo que a janela menos 16 de cada lado (o padding do fundo de Go e Rust)


class ChoiceBox(QDialog):
    """Pergunta sem icone com botoes proprios (chave -> texto): os de `left` a esquerda e os de `right` a direita,
    lado a lado, como OK/Cancelar. Depois de exec(), `choice` e a chave do botao clicado; Esc e o X da caixa deixam
    `escape`. Enter aciona `default`. Todos os botoes com o tamanho do maior texto de `sizes` (os textos deles nos 3
    idiomas; sem `sizes`, os textos de agora)."""

    def __init__(self, title: str, text: str, left: dict[str, str], right: dict[str, str], default: str, escape: str,
                 parent: QWidget | None = None, sizes: list[str] | None = None, widths: tuple[int, int] = (QUESTION_WIDTH, QUESTION_TEXT)) -> None:
        super().__init__(parent)
        self.setWindowTitle(title)
        self.choice = escape
        # a caixa tem sempre a largura de `widths` (QUESTION_WIDTH, 580, as 4); o texto que cabe fica numa linha, o resto quebra
        self.setFixedWidth(widths[0])
        self.text = BreakableLabel(breakable(text, self.fontMetrics(), widths[1]))  # Ctrl+C sem os ZWSP (cubic 4906793608)
        self.text.setWordWrap(True)
        self.text.setFixedWidth(widths[1])
        self.buttons: dict[str, QPushButton] = {}
        row = QHBoxLayout()
        row.setSpacing(GAP)
        for side in (left, right):
            for key, caption in side.items():
                button = self.buttons[key] = QPushButton(caption)
                button.setDefault(key == default)
                button.clicked.connect(lambda _checked=False, k=key: self._pick(k))
                row.addWidget(button)
            if side is left:
                row.addStretch(1)
        same_size(list(self.buttons.values()), sizes or [*left.values(), *right.values()])
        layout = QVBoxLayout(self)
        layout.setContentsMargins(MARGIN, MARGIN, MARGIN, MARGIN)
        layout.setSpacing(14)  # do texto aos botoes: 14 px, como Go, Rust e Zig
        layout.addWidget(self.text)
        layout.addLayout(row)
        self.buttons[default].setFocus()
        selectable(self.text)

    def _pick(self, key: str) -> None:
        self.choice = key
        self.accept()


class SearchHelp(ChoiceBox):
    """O ? da Pesquisa Avancada (pedido 102): como a pesquisa compara (a dica dos modos, como Go e Rust), com os exemplos
    da dica da caixa numa tabela (Modo | Termo | Encontra | Nao encontra) e as regras; a caixa, as margens e o Fechar
    (Enter e Esc) das outras perguntas."""

    def __init__(self, parent: QWidget | None = None) -> None:
        # numa janela estreita, como o max-width de Go e Rust: 672 px na de 720 (revisao 2, 17/12)
        width = min(HELP_WIDTH, parent.window().width() - HELP_SIDES) if parent else HELP_WIDTH
        text = width - (HELP_WIDTH - HELP_TEXT)
        super().__init__(tr("terms.help_title"), tr("terms.match_tip"), {}, {"close": tr("button.close")}, "close", "close",
                         parent, every_language("button.close"), (width, text))
        titles = [tr(f"terms.help_{key}") for key in ("mode", "term", "finds", "misses")]
        self.table = ExamplesTable([titles, *([tr(f"terms.{mode}"), *rest] for mode, *rest in examples())])
        rules = QLabel("\n".join(f"• {tr(f'terms.help_rule{n}')}" for n in range(1, 5)))
        rules.setWordWrap(True)
        rules.setFixedWidth(text)
        self.layout().setSpacing(HELP_GAPS[0])  # padronizar 16/12, como o Rust: 8 px entre a frase, a tabela e as regras
        self.layout().insertWidget(1, self.table, 0, Qt.AlignmentFlag.AlignLeft)
        self.layout().insertWidget(2, rules)
        self.layout().insertSpacing(3, HELP_GAPS[1] - HELP_GAPS[0])  # e 16 ate o Fechar
        selectable(*self.findChildren(QLabel))


class ExamplesTable(QWidget):
    """A tabela dos exemplos do ? como a do Rust (padronizar 16/12, ALVOS 13): a moldura e o fundo das listas, os titulos
    na cor do texto, a linha das grades entre as linhas e a listra nas pares do corpo; o respiro das celulas, HELP_CELL."""

    def __init__(self, rows: list[list[str]]) -> None:
        super().__init__()
        grid, (pad_y, pad_x) = QGridLayout(self), theme.HELP_CELL
        grid.setContentsMargins(1, 1, 1, 1)  # a borda
        grid.setSpacing(0)
        for row, texts in enumerate(rows):
            for column, text in enumerate(texts):
                label = QLabel(text)
                label.setContentsMargins(pad_x, pad_y, pad_x, pad_y + 1)  # + a linha de baixo
                grid.addWidget(label, row, column)

    def paintEvent(self, _event) -> None:  # noqa: N802 (Qt)
        painter, colors, grid = QPainter(self), theme.colors(), self.layout()
        painter.setRenderHint(QPainter.RenderHint.Antialiasing)
        painter.setPen(QColor(colors["border"]))
        painter.setBrush(QColor(colors["list"]))
        painter.drawRoundedRect(QRectF(self.rect()).adjusted(0.5, 0.5, -0.5, -0.5), theme.RADIUS, theme.RADIUS)
        for row in range(grid.rowCount()):
            cell = grid.cellRect(row, 0)
            band = QRect(1, cell.top(), self.width() - 2, cell.height())
            if row and not row % 2:
                painter.fillRect(band.adjusted(0, 0, 0, -1), QColor(colors["row_alt"]))
            if row < grid.rowCount() - 1:
                painter.fillRect(band.left(), band.bottom(), band.width(), 1, QColor(colors["line"]))


class DisplayWarning(QDialog):
    """Linux sem X11: 'X11 indisponivel; usando Wayland.', 'Falta: ...', '<distro>: <comando>' (selecionavel, Copiar)
    e o link Ajuda (abre o navegador)."""

    def __init__(self, notice: Notice, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.setWindowTitle(tr("display.title"))
        icon = QLabel()
        size = self.style().pixelMetric(QStyle.PixelMetric.PM_MessageBoxIconSize)
        icon.setPixmap(self.style().standardIcon(QStyle.StandardPixmap.SP_MessageBoxWarning).pixmap(size, size))
        text = QLabel("\n".join(notice.lines))
        text.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        lines = QVBoxLayout()
        lines.addWidget(text)
        self.command = QLineEdit(notice.command or "")
        if notice.command:
            self.command.setReadOnly(True)
            self.command.setMinimumWidth(self.command.fontMetrics().horizontalAdvance(notice.command) + 24)
            copy = QPushButton(tr("display.copy"))
            copy.clicked.connect(lambda: QGuiApplication.clipboard().setText(notice.command))
            row = QHBoxLayout()
            row.addWidget(QLabel(f"{notice.distro}:"))
            row.addWidget(self.command, 1)
            row.addWidget(copy)
            lines.addLayout(row)
        top = QHBoxLayout()
        top.setSpacing(16)
        top.addWidget(icon, 0, Qt.AlignmentFlag.AlignTop)
        top.addLayout(lines, 1)

        self.help = QLabel(link_html(HELP, tr("display.help")))
        self.help.setOpenExternalLinks(True)  # abre no navegador padrao
        self.help.setTextInteractionFlags(Qt.TextInteractionFlag.TextBrowserInteraction)
        ok = QPushButton(tr("button.ok"))
        ok.setDefault(True)
        ok.clicked.connect(self.accept)
        same_size([copy, ok] if notice.command else [ok], every_language("display.copy") + every_language("button.ok"))
        bottom = QHBoxLayout()
        bottom.addWidget(self.help)
        bottom.addStretch(1)
        bottom.addWidget(ok)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(MARGIN, MARGIN, MARGIN, MARGIN)
        layout.setSpacing(14)
        layout.addLayout(top)
        layout.addLayout(bottom)
        _focus_default(self)


def grid_columns(available: int, cell: int) -> int:
    """Colunas da grade de caixas: quantas celulas cabem na largura, de 1 a 6."""
    return max(1, min(6, available // max(1, cell)))


class ColumnsDialog(QDialog):
    """Caixas em grade (marcada = visivel); cada mudanca vale na hora (hiddenChanged), Fechar so fecha."""

    hiddenChanged = pyqtSignal(object)  # set[str] com as colunas ocultas

    def __init__(self, table: str, columns: list[str], hidden: set[str], parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.setWindowTitle(tr("columns.title", table=table))  # "Colunas de <tabela>" nas 4 versoes

        self.search = QLineEdit()
        self.search.setPlaceholderText(tr("columns.search"))
        self.search.setClearButtonEnabled(True)
        self.search.setAccessibleName(tr("columns.search"))
        self.search.textChanged.connect(self._filter)
        self.count = QLabel()  # "N de M visiveis" a direita da busca, como Go, Tauri e Zig (decisao 4)

        # !T: Wrapping LeftToRight list: a responsive grid with vertical scroll only; the font stays the base font
        self.list = QListWidget()
        self.list.setAccessibleName(tr("columns.visible"))
        self.list.setItemDelegate(CheckListDelegate(self.list))  # a caixa de marcar da grade (dono 17/12: sumia)
        self.list.setViewportMargins(*COLUMN_LIST_PAD)  # o respiro da lista ate a moldura, como o .col-list de Go
        self.list.setSelectionMode(QListWidget.SelectionMode.ExtendedSelection)
        self.list.setFlow(QListWidget.Flow.LeftToRight)
        self.list.setWrapping(True)
        self.list.setResizeMode(QListWidget.ResizeMode.Adjust)
        self.list.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
        self.list.setTextElideMode(Qt.TextElideMode.ElideNone)  # nome inteiro: a celula ja cabe o mais longo
        for name in columns:
            item = QListWidgetItem(name)
            item.setToolTip(name)
            item.setFlags(item.flags() | Qt.ItemFlag.ItemIsUserCheckable)
            item.setCheckState(Qt.CheckState.Unchecked if name in hidden else Qt.CheckState.Checked)
            self.list.addItem(item)
        self.list.itemChanged.connect(self._item_changed)
        self.hiddenChanged.connect(self._show_count)
        self._show_count(self.hidden())

        # celula da grade: nome mais longo + caixa + espaco, nunca menor que a do Go (COLUMN_CELL_MIN e o vao)
        metrics = self.list.fontMetrics()
        indicator = self.style().pixelMetric(QStyle.PixelMetric.PM_IndicatorWidth)
        longest = max((metrics.horizontalAdvance(name) for name in columns), default=0)
        self.cell = max(longest + indicator + 24, COLUMN_CELL_MIN + COLUMN_CELL_GAP)
        self.row_height = metrics.height() + 10

        show_all = QPushButton(tr("columns.show_all"))
        show_all.clicked.connect(lambda: self.set_all(True))
        hide_all = QPushButton(tr("columns.hide_all"))
        hide_all.clicked.connect(lambda: self.set_all(False))
        close = QPushButton(tr("button.close"))
        close.setDefault(True)
        close.clicked.connect(self.accept)
        same_size([show_all, hide_all, close], [text for key in ("columns.show_all", "columns.hide_all", "button.close")
                                                for text in every_language(key)])
        buttons = QHBoxLayout()
        buttons.setSpacing(GAP)
        buttons.addWidget(show_all)
        buttons.addWidget(hide_all)
        buttons.addStretch(1)
        buttons.addWidget(close)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(MARGIN, MARGIN, MARGIN, MARGIN)
        layout.setSpacing(10)
        top = QHBoxLayout()
        top.addWidget(self.search, 1)
        top.addWidget(self.count)
        layout.addLayout(top)
        layout.addWidget(self.list, 1)
        layout.addLayout(buttons)
        selectable(self.count)
        _focus_default(self)  # a busca so depois de um clique ou do Tab, como nas outras 3

        # ~65% da janela principal (420..900 px) e altura ate 70% dela; sem janela, o tamanho padrao do app. Dono 17/12
        # (Colunas como o Go): a lista da altura das linhas de nomes, COLUMN_LIST_MIN no minimo (a caixa tinha 300 px e a
        # lista sobrava vazia embaixo)
        base = parent.window().size() if parent else QSize(1200, 800)
        width = max(420, min(900, round(base.width() * 0.65)))
        columns_here = grid_columns(width - 60, self.cell)
        rows = -(-len(columns) // columns_here)
        list_h = max(COLUMN_LIST_MIN, rows * self.row_height + 2 * self.list.frameWidth() + COLUMN_LIST_PAD[1] + COLUMN_LIST_PAD[3])
        rest = layout.sizeHint().height() - self.list.sizeHint().height()  # a busca, os botoes, as margens e os vaos
        self.resize(width, min(round(base.height() * 0.7), rest + list_h))
        self.setMinimumSize(420, rest + COLUMN_LIST_MIN)

    def resizeEvent(self, event) -> None:  # noqa: N802 (Qt)
        super().resizeEvent(event)
        self._layout_grid()

    def available_width(self) -> int:
        # largura da lista menos a barra vertical, apareca ela ou nao: a grade nao muda quando a barra surge depois
        scrollbar = self.style().pixelMetric(QStyle.PixelMetric.PM_ScrollBarExtent)
        sides = COLUMN_LIST_PAD[0] + COLUMN_LIST_PAD[2]  # o respiro dos lados (setViewportMargins)
        return self.list.width() - 2 * self.list.frameWidth() - sides - scrollbar - 4

    def _layout_grid(self) -> None:
        # redimensionar recalcula a grade: as colunas dividem a largura por igual
        available = self.available_width()
        self.columns_shown = grid_columns(available, self.cell)
        self.list.setGridSize(QSize(available // self.columns_shown, self.row_height))

    def _show_count(self, hidden: set[str]) -> None:
        total = self.list.count()
        self.count.setText(tr("columns.count", shown=num(total - len(hidden)), total=num(total)))

    def _filter(self, text: str) -> None:
        words = search_words(text)  # a regra da lista de tabelas (1.5.3: aqui nao tirava os acentos)
        for row in range(self.list.count()):
            item = self.list.item(row)
            item.setHidden(not has_words(item.text(), words))

    def _item_changed(self, changed: QListWidgetItem) -> None:
        # varias selecionadas (Shift/Ctrl + clique): marcar uma aplica o mesmo estado a todas
        self.list.blockSignals(True)
        if changed.isSelected():
            for item in self.list.selectedItems():
                item.setCheckState(changed.checkState())
        self._keep_one(changed)
        self.list.blockSignals(False)
        self.hiddenChanged.emit(self.hidden())

    def set_all(self, visible: bool) -> None:
        state = Qt.CheckState.Checked if visible else Qt.CheckState.Unchecked
        listed = [self.list.item(row) for row in range(self.list.count()) if not self.list.item(row).isHidden()]
        self.list.blockSignals(True)
        for item in listed:
            item.setCheckState(state)
        if listed:
            self._keep_one(listed[0])  # Ocultar todas: a primeira listada fica (como no Zig)
        self.list.blockSignals(False)
        self.hiddenChanged.emit(self.hidden())

    def _keep_one(self, item: QListWidgetItem) -> None:
        # sempre fica ao menos uma coluna visivel (igual nas 4 versoes): sem nenhuma marcada, `item` volta
        if len(self.hidden()) == self.list.count():
            item.setCheckState(Qt.CheckState.Checked)

    def hidden(self) -> set[str]:
        items = (self.list.item(row) for row in range(self.list.count()))
        return {item.text() for item in items if item.checkState() == Qt.CheckState.Unchecked}
