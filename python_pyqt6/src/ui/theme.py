# Cores e formas da janela, iguais nas 4 versoes (dono 05/12): nada vem das cores do Windows. apply() poe a paleta e a
# folha no app inteiro; o estilo nativo por baixo (barra vertical fina, caixas de marcar, menus). Horizontal: 5 px
# accent: destaque CHEIO (tabela e celula escolhidas, botao em destaque); mark: traco fino (aba, foco, links);
# list, row_alt, line: base, listra e linha tenue da lista de tabelas e das grades

from PyQt6.QtGui import QColor, QPalette
from PyQt6.QtWidgets import QApplication

# letra num lugar so (dono 10/12): texto das 4 (14 px), abas um tamanho acima (peso normal), numero da linha um abaixo (pt)
# dono 17/12: nenhum motor de letra proprio por sistema (o FreeType no Windows, de 10/12, saiu): o padrao do Qt em cada um
FONTS = {"font": 10.5, "font_tab": 11.25, "font_small": 9.75}

# button_off, button_off_text, button_off_border: o botao desabilitado de Go e Rust (opacity 0.55 sobre o fundo; o accent_off
# e o mesmo para o em destaque), medidos nas fotos do build 10 (padronizar 16/12, ALVOS linha 10)
COLORS = {
    False: {"bg": "#f6f7f9", "surface": "#ffffff", "border": "#d5d9e0", "control_border": "#8690a0","text": "#1c2330", "muted": "#5d6778", "accent": "#1a5fb4",
            "accent_text": "#ffffff", "accent_off": "#7da3d3", "accent_text_off": "#eaf1fa", "mark": "#1a5fb4", "line": "#d8dce2",
            "list": "#ffffff", "row_alt": "#f2f4f7", "row_hover": "#e3edfb", "off": "#9aa3ad", "pressed": "#164f96", "scroll": "#8d8d8d",
            "button_off": "#fbfbfc", "button_off_text": "#7e828a", "button_off_border": "#b9bec8",
            "hint": "#b4b9c1", "wait_track": "#efefef", "wait_edge": "#d0d0d0"},  # dono 17/12: a dica da caixa vazia, a ajuda e o ? da Pesquisa Avancada, bem mais apagados (o --hint de Go e Rust)
    True: {"bg": "#1b1f24", "surface": "#22272e", "border": "#3a414b", "control_border": "#677080","text": "#e6e9ed", "muted": "#9aa3ad", "accent": "#2f5d8f",
           "accent_text": "#e6e9ed", "accent_off": "#26415f", "accent_text_off": "#909eb0", "mark": "#5aa0f0", "line": "#2c323a",
           "list": "#1b1f24", "row_alt": "#262b32", "row_hover": "#2c323a", "off": "#6b7480", "pressed": "#284f7a", "scroll": "#97999b",
           "button_off": "#1f2329", "button_off_text": "#8a8e92", "button_off_border": "#454b56", "hint": "#646c76", "wait_track": "#3b3b3b", "wait_edge": "#5f5f5f"},
}

# papel da paleta -> cor: o que o estilo nativo e as folhas com palette(...) leem
ROLES = {"Window": "bg", "WindowText": "text", "Base": "list", "AlternateBase": "row_alt", "Text": "text",
         "Button": "surface", "ButtonText": "text", "Highlight": "accent", "HighlightedText": "accent_text",
         "Accent": "mark", "Link": "mark", "PlaceholderText": "muted", "ToolTipBase": "surface", "ToolTipText": "text",
         "Mid": "border", "Midlight": "row_alt", "Light": "row_hover", "Dark": "pressed", "Shadow": "accent_off", "BrightText": "accent_text_off"}

HEADER_X, CELL_X, ARROW_X, HEADER_H = 5, 2, 14, 28  # dono 10/12 (px): titulo de 28 px; texto e celulas a 5 da linha (CELL_X + os 3 do estilo), lugar da seta a direita do titulo; o Schema soma o SCHEMA_PAD
# dono 10/12 (px): TIGHT = vao minimo grade -> linha de baixo -> caixa da barra de status; TEXT_LINE = linha do texto de
# 14 px; as setas de pagina tem a largura das outras 3 e a altura da linha de baixo, e ARROW_FONT desenha "◀ ▶" com os
# 10 x 11 px do Edge (a Segoe UI: 6 px); SIDE = margem dos lados da janela nas 4 (barra de cima, tabelas, grade, Log e a
# caixa da barra, a STATUS_EDGE do fundo); STATUS_INSIDE: os itens dentro dela (borda 1 + 4 em cima e embaixo e 10 dos
TIGHT, TEXT_LINE, STATUS_EDGE, SIDE, ARROW_FONT = 4, 20, 6, 16, "Segoe UI Symbol"  # lados, menos os 3/2/2 px da QStatusBar)
PAGE_BUTTON, STATUS_INSIDE = (34, TEXT_LINE + TIGHT), (SIDE + 5, TIGHT + 2, SIDE + 11, STATUS_EDGE + 3)
# FIELD_PAD (px, em cima e embaixo, nos lados): o respiro dos campos de texto, da borda ao texto (QSS abaixo; padronizar
# 16/12, decisao 10 de 05/12: os 4 e 12 de Go e Rust, eram 3 e 6). Pedido 102: os blocos da dica da
# caixa dos termos, dono 14h10 lado a lado com HINT_GAP entre as molduras (como a lista e a grade dos encontrados); dono
# 16/12 ~14h58: o texto a FIELD_PAD da moldura e HINT_COLUMN entre as colunas dos exemplos, o padrao do tema, nunca menos
# para caber (eram 3 e 4: "deformando regras... para exibir a porcaria de uma ajuda"); HELP_CELL o respiro das celulas da
# tabela do ? (o th/td do Rust, padronizar 16/12; era HELP_COLUMN, 16 px entre as colunas sem moldura). QLabel[field] (dono
# 16/12 14h): um texto numa caixa que nao recebe texto, com o jeito dos campos (o rotulo dos termos)
FIELD_PAD, HINT_COLUMN, HINT_GAP, HELP_CELL = (4, 12), 12, 8, (3, 10)
# padronizar 16/12, como Rust e Go (px): LINE_MARGIN, o 1 px em cima e embaixo e os 2 dos lados que o QLineEdit poe entre o
# padding e o texto (o padding dele e o respiro menos eles: 29 px de altura, como os botoes); SEARCH_PAD, os lados da busca da aba Dados (o --search-pad deles); AREA_GAP, entre as abas, a linha
# da busca, os filtros e a grade (o gap do main do Rust) e da barra de cima ao filtro da lista (o .workspace); BAR_GAPS, entre os itens de uma linha que quebra e entre as linhas
# (o .table-bar); BUTTON_GAP, entre botoes vizinhos (decisao 15); TAB_GAP, entre as abas; BUTTON_PAD, os lados dos botoes
# (o padding de 10 px deles); RADIUS, o canto dos campos, botoes e molduras; LIST_PAD e
# LIST_ARROW, os lados da lista Linhas (o select deles) e o lugar da seta dela (widgets.RowsCombo)
LINE_MARGIN, SEARCH_PAD, AREA_GAP, BAR_GAPS, BUTTON_GAP, TAB_GAP, BUTTON_PAD, RADIUS = (1, 2), 8, 8, (12, 6), 8, 4, 10, 4
LIST_PAD, LIST_ARROW = 6, 20
# dono 17/12: a espera da barra de baixo, a mesma linha fina nas 4 (a do WebView2 de Go e Rust, medida nas fotos do build 20):
# trilha de 6 px (a borda em cima e embaixo, wait_edge, e o miolo, wait_track) e o indicador de 6 px na cor do traco fino
WAIT_TRACK, WAIT_WIDTH = 6, 120  # px: a altura e a largura da linha (a do <progress> de Go e Rust)
# px: o respiro dos lados dos botoes com cara de texto (o padding 0 6px do Go) e, no Cancelar da espera, o vao a mais ate
# a linha (o Qt poe 6 px entre os itens da barra; no Go sao 22 da linha ao texto; medido no exe 17/12)
LINK_PAD, CANCEL_GAP = 6, 10
CHECK_FRAME = 127  # %: o Fusion desenha a moldura com o fundo em darker(140) e lighter(110); 140 / 110 desfaz as duas
SHEET = """
QMenuBar, QMenu, QAbstractItemView, QHeaderView, QStatusBar {{ font-size: {font}pt; }} QTabBar::tab {{ font-size: {font_tab}pt; }}
QPushButton, QToolButton {{ background: {surface}; color: {text}; border: 1px solid {control_border}; border-radius: {radius}px;
  padding: 2px {button_pad}px; }}
QPushButton:hover, QToolButton:hover {{ border-color: {mark}; }}
QDialog QPushButton:focus {{ border-color: {muted}; }} /* dono 14/12: na caixa, o botao com o foco (o padrao ao abrir) so com a propria borda mais forte, como nas outras 3 */
QPushButton:pressed, QToolButton:pressed {{ background: {row_hover}; }}
QPushButton:checked, QToolButton:checked {{ background: {accent}; color: {accent_text}; border-color: {accent}; }}
QPushButton:disabled, QToolButton:disabled {{ color: {off}; }}
QPushButton:disabled, QToolButton[autoRaise="false"]:disabled:!checked {{ background: {button_off}; color: {button_off_text}; border-color: {button_off_border}; }}
QToolButton[segment="first"] {{ border-top-right-radius: 0; border-bottom-right-radius: 0; }}
QToolButton[segment="last"] {{ border-top-left-radius: 0; border-bottom-left-radius: 0; border-left: none; }}
QToolButton[segment]:checked, QToolButton[segment]:hover {{ border-color: {control_border}; }} /* dono 17/12, tudo pelo Rust: o par numa moldura so, o escolhido cheio dentro dela */
QToolButton[autoRaise="true"] {{ background: transparent; border: none; color: {muted}; padding: 1px {link_pad}px; }}
QToolButton[cancel="true"] {{ margin-left: {cancel_gap}px; }}
QToolButton[autoRaise="true"]:hover {{ background: {row_hover}; color: {text}; }}
QLineEdit, QPlainTextEdit, QTextEdit {{ background: {surface}; color: {text}; border: 1px solid {control_border};
  border-radius: {radius}px; padding: {field_y}px {field_x}px; selection-background-color: {accent}; selection-color: {accent_text}; }}
QLineEdit {{ padding: {line_y}px {line_x}px; }} QLineEdit[search="true"] {{ padding: {line_y}px {search_x}px; }} QLabel[hint="true"] {{ color: {hint}; }} QProgressBar[wait="true"] {{ border: none; border-radius: 3px;
  background: qlineargradient(x1: 0, y1: 0, x2: 0, y2: 1, stop: 0 {wait_edge}, stop: 0.166 {wait_edge}, stop: 0.167 {wait_track}, stop: 0.833 {wait_track}, stop: 0.834 {wait_edge}, stop: 1 {wait_edge}); }}
QProgressBar[wait="true"]::chunk {{ border-radius: 3px; background: {mark}; }}
QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus {{ border-color: {mark}; }}
QTabWidget::pane {{ border: none; border-top: 1px solid {border}; position: absolute; top: -1px; }}
QTabBar::tab {{ background: transparent; color: {text}; border: none; border-bottom: 2px solid transparent;
  padding: 4px 12px 6px; margin-right: {tab_gap}px; }}
QTabBar::tab:selected {{ border-bottom-color: {mark}; }} QDialog QTabBar::tab {{ padding: {field_y}px {field_x}px; }} /* as da caixa: as do Rust */
QTreeView, QTableView, QListView {{ background: {list}; alternate-background-color: {row_alt};
  border: 1px solid {border}; border-radius: {radius}px; gridline-color: {line}; selection-background-color: {accent};
  selection-color: {accent_text}; }}
/* dono 17/12: a lista e a grade da Pesquisa Avancada numa moldura so, a borda das caixas de texto, e a linha tenue entre elas */
ResultArea {{ background: {list}; border: 1px solid {control_border}; border-radius: {radius}px; }} ResultArea::handle {{ background: {border}; }}
ResultArea > QListView, ResultArea > QTableView {{ border: none; border-radius: 0; }}
/* as tabelas com acerto: a escolhida no destaque da lista de tabelas (o windows11 a pintava com o traco fino, claro) */
QListView[found="true"]::item {{ height: 27px; padding: 0 7px; }} QListView[found="true"]::item:selected {{ background: {accent}; color: {accent_text}; }}
QTreeView::item {{ padding: 4px 4px; border-bottom: 1px solid {line}; border-right: 1px solid {line}; }}
QTableView::item:selected {{ background: {accent}; color: {accent_text}; }}
QCheckBox::indicator, QRadioButton::indicator, QTableView::indicator, QListView::indicator {{ width: 13px; height: 13px; }} QTableView::item {{ padding: 0 {cell_x}px; }}
QTabBar {{ background: {bg}; }} QToolBar {{ padding: 0; margin: 0; border: none; border-bottom: 1px solid {border}; }}
/* so a lista Linhas (widgets.RowsCombo desenha a seta): a caixa de outro QComboBox (o QFileDialog do Qt) fica com a dele; sem
   borda de destaque com o mouse, como o select de Go e Rust (revisao 17/12) */
RowsCombo {{ background: {surface}; color: {text}; border: 1px solid {control_border}; border-radius: {radius}px; padding: 0 {list_pad}px; }}
RowsCombo:disabled {{ background: {button_off}; color: {button_off_text}; border-color: {button_off_border}; }}
RowsCombo::drop-down {{ border: none; width: {list_arrow}px; }} RowsCombo::down-arrow {{ image: none; }}
QHeaderView::section {{ background: {surface}; color: {text}; border: none; border-right: 1px solid {line};
  border-bottom: 2px solid {border}; padding: 3px {arrow_pad}px 3px {header_x}px; }} QHeaderView::up-arrow, QHeaderView::down-arrow {{
  subcontrol-origin: padding; subcontrol-position: center right; right: 3px; width: 8px; height: 8px; }}
QTableView#schemaTable {{ margin-top: {area_gap}px; }} /* a grade do Schema a AREA_GAP das abas, como as outras paginas */
QHeaderView::section:vertical {{ border-bottom: 1px solid {line}; padding: 0 6px; font-size: {font_small}pt; }}
QTableCornerButton::section {{ background: {surface}; border: none; border-right: 1px solid {line};
  border-bottom: 2px solid {border}; }}
QStatusBar {{ background: {surface}; border: 1px solid {border}; border-radius: {radius}px; margin: {tight}px {side}px {edge}px; }}
QStatusBar QLabel {{ color: {muted}; }} QStatusBar::item {{ border: none; }}
QMenuBar {{ background: {surface}; border-bottom: 1px solid {border}; padding: 0 8px; spacing: 0px; }}
QMenuBar::item {{ background: transparent; padding: 4px 6px; border-radius: 4px; }}
QMenuBar::item:selected, QMenuBar::item:pressed {{ background: {row_hover}; }}
QMenu {{ background: {surface}; color: {text}; border: 1px solid {border}; padding: 4px; }} QMenu[rounded="true"] {{ border-radius: {radius}px; }}
QMenu::item {{ padding: 4px 12px; border: 1px solid transparent; border-radius: {radius}px; }} QMenu[arrows="true"]::item {{ padding-right: 40px; }}
QMenu::indicator {{ width: 20px; height: 19px; left: 12px; }} QMenu::right-arrow {{ width: 12px; height: 19px; right: 12px; }}
QMenu::item:selected {{ background: {row_hover}; }} QMenu::item:disabled {{ color: {off}; }}
QMenu::separator {{ height: 1px; background: {border}; margin: 4px 0; }}
QScrollBar:horizontal {{ height: 5px; background: transparent; }}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {{ width: 0; }}
QScrollBar::handle:horizontal {{ background: {scroll}; min-width: 24px; margin: 2px 0 1px 0; }} QScrollBar::handle:horizontal:disabled {{ background: transparent; }}
QScrollBar:vertical {{ width: 12px; background: transparent; }} QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {{ height: 0; }}
QScrollBar::add-page, QScrollBar::sub-page {{ background: transparent; }}
QScrollBar::handle:vertical {{ background: {scroll}; min-height: 24px; margin: 0 1px 0 9px; }}
"""


def palette(dark: bool) -> QPalette:
    colors, result = COLORS[dark], QPalette()
    for role, key in ROLES.items():
        result.setColor(getattr(QPalette.ColorRole, role), QColor(colors[key]))
    for role in ("WindowText", "Text", "ButtonText"):  # desabilitado: apagado, sobre o mesmo fundo
        result.setColor(QPalette.ColorGroup.Disabled, getattr(QPalette.ColorRole, role), QColor(colors["off"]))
    return result


def colors() -> dict[str, str]:
    """As cores do tema aplicado (o fundo da paleta do app diz qual)."""
    return COLORS[QApplication.palette().color(QPalette.ColorRole.Window).name() == COLORS[True]["bg"]]


def apply(dark: bool) -> None:
    app = QApplication.instance()
    if isinstance(app, QApplication):
        app.setPalette(palette(dark))
        # Fusion (Debian, Windows 10): a moldura da caixa de marcar sai do fundo da janela escurecido e sumia no tema escuro; com
        # estas duas cores ela fica na borda de controle sobre a superficie, como paint_check; o windows11 nao as usa
        boxes = palette(dark)
        boxes.setColor(QPalette.ColorRole.Window, QColor(COLORS[dark]["control_border"]).lighter(CHECK_FRAME))
        boxes.setColor(QPalette.ColorRole.Base, QColor(COLORS[dark]["surface"]))
        app.setPalette(boxes, "QCheckBox")
        # o Qt corta o titulo arrow_pad antes da linha; a seta do estilo (~7 px) fica a 3 px da linha (o lugar: ARROW_X)
        app.setStyleSheet(SHEET.format(**COLORS[dark], **FONTS, header_x=HEADER_X, area_gap=AREA_GAP, cell_x=CELL_X, arrow_pad=ARROW_X - 8, tight=TIGHT, edge=STATUS_EDGE, side=SIDE,
                                       field_y=FIELD_PAD[0], field_x=FIELD_PAD[1], line_y=FIELD_PAD[0] - LINE_MARGIN[0],
                                       line_x=FIELD_PAD[1] - LINE_MARGIN[1], search_x=SEARCH_PAD - LINE_MARGIN[1], radius=RADIUS, button_pad=BUTTON_PAD, tab_gap=TAB_GAP,
                                       list_pad=LIST_PAD, list_arrow=LIST_ARROW, link_pad=LINK_PAD, cancel_gap=CANCEL_GAP))
