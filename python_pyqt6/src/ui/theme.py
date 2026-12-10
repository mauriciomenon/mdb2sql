# Cores e formas da janela, iguais nas 4 versoes (dono 05/12): nada vem das cores do Windows. apply() poe a paleta e a
# folha no app inteiro; o estilo nativo por baixo (barra vertical fina, caixas de marcar, menus). Horizontal: 5 px
# accent: destaque CHEIO (tabela e celula escolhidas, botao em destaque); mark: traco fino (aba, foco, links);
# list, row_alt, line: base, listra e linha tenue da lista de tabelas e das grades

from PyQt6.QtGui import QColor, QPalette
from PyQt6.QtWidgets import QApplication

COLORS = {
    False: {"bg": "#f6f7f9", "surface": "#ffffff", "border": "#d5d9e0", "text": "#1c2330", "muted": "#5d6778", "accent": "#1a5fb4",
            "accent_text": "#ffffff", "accent_off": "#7da3d3", "accent_text_off": "#eaf1fa", "mark": "#1a5fb4", "line": "#d8dce2",
            "list": "#ffffff", "row_alt": "#f2f4f7", "row_hover": "#e3edfb", "off": "#9aa3ad", "pressed": "#164f96", "scroll": "#8d8d8d"},
    True: {"bg": "#1b1f24", "surface": "#22272e", "border": "#3a414b", "text": "#e6e9ed", "muted": "#9aa3ad", "accent": "#2f5d8f",
           "accent_text": "#e6e9ed", "accent_off": "#26415f", "accent_text_off": "#909eb0", "mark": "#5aa0f0", "line": "#2c323a",
           "list": "#1b1f24", "row_alt": "#262b32", "row_hover": "#2c323a", "off": "#6b7480", "pressed": "#284f7a", "scroll": "#97999b"},
}

# papel da paleta -> cor: o que o estilo nativo e as folhas com palette(...) leem
ROLES = {"Window": "bg", "WindowText": "text", "Base": "list", "AlternateBase": "row_alt", "Text": "text",
         "Button": "surface", "ButtonText": "text", "Highlight": "accent", "HighlightedText": "accent_text",
         "Accent": "mark", "Link": "mark", "PlaceholderText": "muted", "ToolTipBase": "surface", "ToolTipText": "text",
         "Mid": "border", "Midlight": "row_alt", "Light": "row_hover", "Dark": "pressed", "Shadow": "accent_off", "BrightText": "accent_text_off"}

HEADER_X = 8  # titulo das grades: espaco de cada lado do texto (px); o cabecalho do Schema soma o SCHEMA_PAD a ele
SHEET = """
QPushButton, QToolButton {{ background: {surface}; color: {text}; border: 1px solid {border}; border-radius: 4px;
  padding: 2px 10px; }}
QPushButton:hover, QToolButton:hover {{ border-color: {mark}; }}
QPushButton:pressed, QToolButton:pressed {{ background: {row_hover}; }}
QPushButton:checked, QToolButton:checked {{ background: {accent}; color: {accent_text}; border-color: {accent}; }}
QPushButton:disabled, QToolButton:disabled {{ color: {off}; }}
QToolButton[autoRaise="true"] {{ background: transparent; border: none; color: {muted}; padding: 1px 6px; }}
QToolButton[autoRaise="true"]:hover {{ background: {row_hover}; color: {text}; }}
QLineEdit, QPlainTextEdit, QTextEdit {{ background: {surface}; color: {text}; border: 1px solid {border};
  border-radius: 4px; padding: 3px 6px; selection-background-color: {accent}; selection-color: {accent_text}; }}
QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus {{ border-color: {mark}; }}
QTabWidget::pane {{ border: none; border-top: 1px solid {border}; position: absolute; top: -1px; }}
QTabBar::tab {{ background: transparent; color: {muted}; border: none; border-bottom: 2px solid transparent;
  padding: 5px 12px; }}
QTabBar::tab:hover {{ color: {text}; }} QTabBar::tab:selected {{ color: {text}; border-bottom-color: {mark}; }}
QTreeView, QTableView, QListView {{ background: {list}; alternate-background-color: {row_alt};
  border: 1px solid {border}; border-radius: 4px; gridline-color: {line}; selection-background-color: {accent};
  selection-color: {accent_text}; }}
QTreeView::item {{ padding: 4px 4px; border-bottom: 1px solid {line}; border-right: 1px solid {line}; }}
QTableView::item:selected {{ background: {accent}; color: {accent_text}; }}
QTableView::indicator {{ width: 13px; height: 13px; }}
QTabBar {{ background: {bg}; }} QComboBox {{ min-height: 22px; }}
QHeaderView::section {{ background: {surface}; color: {text}; border: none; border-right: 1px solid {line};
  border-bottom: 2px solid {border}; padding: 3px {header_x}px; }}
QHeaderView::section:horizontal {{ font-weight: 600; }}
QHeaderView::section:vertical {{ border-bottom: 1px solid {line}; padding: 0 6px; }}
QTableCornerButton::section {{ background: {surface}; border: none; border-right: 1px solid {line};
  border-bottom: 2px solid {border}; }}
QStatusBar::item {{ border: none; }}
QMenuBar {{ background: {surface}; border-bottom: 1px solid {border}; padding: 0 8px; spacing: 2px; }}
QMenuBar::item {{ background: transparent; padding: 4px 11px; border-radius: 4px; }}
QMenuBar::item:selected, QMenuBar::item:pressed {{ background: {row_hover}; }}
QMenu {{ background: {surface}; color: {text}; border: 1px solid {border}; padding: 4px; }}
QMenu::item {{ padding: 4px 24px 4px 26px; border-radius: 4px; }}
QMenu::item:selected {{ background: {row_hover}; }} QMenu::item:disabled {{ color: {off}; }}
QMenu::separator {{ height: 1px; background: {border}; margin: 4px 6px; }}
QScrollBar:horizontal {{ height: 5px; background: transparent; }}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {{ width: 0; }}
QScrollBar::handle:horizontal {{ background: {scroll}; min-width: 24px; margin: 2px 0 1px 0; }} QScrollBar::handle:horizontal:disabled {{ background: transparent; }}
"""


def palette(dark: bool) -> QPalette:
    colors, result = COLORS[dark], QPalette()
    for role, key in ROLES.items():
        result.setColor(getattr(QPalette.ColorRole, role), QColor(colors[key]))
    for role in ("WindowText", "Text", "ButtonText"):  # desabilitado: apagado, sobre o mesmo fundo
        result.setColor(QPalette.ColorGroup.Disabled, getattr(QPalette.ColorRole, role), QColor(colors["off"]))
    return result


def apply(dark: bool) -> None:
    app = QApplication.instance()
    if isinstance(app, QApplication):
        app.setPalette(palette(dark))
        app.setStyleSheet(SHEET.format(**COLORS[dark], header_x=HEADER_X))
