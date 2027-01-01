import sqlite3
import sys
from pathlib import Path

import pytest
from PyQt6.QtCore import QPoint, Qt, QTimer
from PyQt6.QtGui import QAction, QContextMenuEvent, QFont, QFontMetrics
from PyQt6.QtTest import QSignalSpy, QTest
from PyQt6.QtWidgets import QAbstractScrollArea, QApplication, QCheckBox, QLabel, QRadioButton, QStyle, QStyleFactory, QStyleOptionButton, QWidget

from shared import i18n
from ui import theme
from ui.dialogs import COLUMN_LIST_MIN, ColumnsDialog, Preferences
from ui.main_window import MainWindow
from ui.widgets import MENU_WIDTH, CheckListDelegate, Menu, SortHeader
from test_main_window import _select_table

K = Qt.Key


def _width(text: str, pt: float) -> int:  # o texto na letra do tema (pt), como o QSS a poe
    font = QFont(QApplication.font())
    font.setPointSizeF(pt)
    return QFontMetrics(font).horizontalAdvance(text)


@pytest.mark.parametrize("dark", [False, True])
def test_the_check_box_shows_in_the_fusion_style(qtbot, dark: bool) -> None:
    # Debian e Windows 10: desmarcada no tema escuro, a moldura tinha quase a cor do fundo
    theme.apply(dark)
    box, style = QCheckBox("x"), QStyleFactory.create("Fusion")
    qtbot.addWidget(box)
    box.setStyle(style)
    image, y = box.grab().toImage(), box.sizeHint().height() // 2
    assert [image.pixelColor(x, y).name() for x in (0, 6, 12)] == [theme.COLORS[dark][k] for k in ("control_border", "surface", "control_border")]


@pytest.mark.parametrize("dark", [False, True])
def test_controls_menu_focus_pair_and_text_of_the_standard(qtbot, window: MainWindow, dark: bool) -> None:
    # F17 (caixas e opcoes de 13 px), F32 (texto copiavel nas caixas), F19 (item de menu com o foco: so o fundo), F22 (Rows
    # normal), F31 (par Tabela atual | Todas as tabelas colado), F58 (os titulos descrevem a lista), F20 (sem os atalhos
    # que o dono tirou), F27/F28/F37 (titulo de 28 px, normal e a esquerda; barra vertical fina), F29/F60 (letras)
    theme.apply(dark)
    colors, general = theme.COLORS[dark], {"theme": "system", "language": "en", "scope": "all", "show_null": False, "default_dir": ""}
    prefs, columns = Preferences(general, window.terms_defaults(), False, window), ColumnsDialog("t", ["a"], set(), window)
    qtbot.addWidget(prefs)
    qtbot.addWidget(columns)
    # dono 17/12: a caixa Colunas com a caixa de marcar da grade (a do estilo do Windows sumia), marcada com o traco fino
    columns.show()
    QApplication.processEvents()
    ink = {columns.list.viewport().grab().toImage().pixelColor(x, y).name() for x in range(40) for y in range(30)}
    assert isinstance(columns.list.itemDelegate(), CheckListDelegate) and {colors["control_border"], colors["mark"]} <= ink, ink
    assert columns.list.height() == COLUMN_LIST_MIN  # dono 17/12, como o Go: uma linha de nomes, a lista no minimo (a caixa tinha 300 px)
    for control in (*prefs.findChildren(QCheckBox), *prefs.findChildren(QRadioButton), window.only_marked_box):
        option, element = QStyleOptionButton(), QStyle.SubElement.SE_CheckBoxIndicator if isinstance(control, QCheckBox) else QStyle.SubElement.SE_RadioButtonIndicator
        option.initFrom(control)
        assert control.style().subElementRect(element, option, control).size().width() == 13, control.text()
    assert all(label.textInteractionFlags() & Qt.TextInteractionFlag.TextSelectableByMouse for box in (prefs, columns, window.exit_box(Path("x.accdb"))) for label in box.findChildren(QLabel) if label.text())
    fresh = MainWindow()  # criada com o tema ja posto (as folhas de uma janela criada sem tema so chegam aos menus ao reabrir)
    qtbot.addWidget(fresh)
    fresh.show()
    menu = fresh.menuBar().actions()[0].menu()
    menu.popup(fresh.mapToGlobal(QPoint(300, 200)))
    QTest.keyClick(menu, K.Key_Down)
    item, image = menu.actionGeometry(menu.activeAction()), menu.grab().toImage()
    assert {image.pixelColor(item.left() + d, item.center().y()).name() for d in (1, 2, 3)} | {image.pixelColor(item.center().x(), item.top() + d).name() for d in (1, 2, 3)} == {colors["row_hover"]}
    menu.close()
    assert not window.limit_label.font().bold() and window.limit_label.palette().windowText().color().name() == colors["text"]
    # dono 17/12: a espera da barra de baixo e a linha fina das 4 (4 px, a folha QProgressBar[wait]), nao uma barra larga
    assert (window.progress.minimumHeight(), window.progress.maximumHeight(), window.progress.property("wait")) == (theme.WAIT_TRACK,) * 2 + (True,)
    # e o desenho do <progress> do WebView2 de Go e Rust (fotos do build 20): borda em cima, miolo, e o indicador inteiro
    bar, seen = window.progress, []
    bar.setRange(0, 100)
    for value in (0, 100):
        bar.setValue(value)
        shot = bar.grab().toImage()
        seen += [shot.pixelColor(bar.width() // 2, y).name() for y in (0, 2)]
    assert (bar.width(), seen) == (theme.WAIT_WIDTH, [colors["wait_edge"], colors["wait_track"], colors["mark"], colors["mark"]])
    # o Cancelar da espera como o do Go (fotos do build 21): a tinta a 22 px da linha; a etiqueta do leitor so com um banco
    # (vazia ela ainda empurrava o Cancelar 18 px para longe da borda)
    go_gap = 22
    bar.show()
    window._set_opening(True)
    QApplication.processEvents()
    cancel = window.open_cancel
    img = cancel.grab().toImage()
    ink = [x for x in range(img.width()) if any(img.pixelColor(x, y) != img.pixelColor(0, y) for y in range(img.height()))]
    assert cancel.x() + ink[0] - bar.geometry().right() - 1 == go_gap
    # sem banco a etiqueta do leitor sai (a fixture abre um banco: o caso sem ele e medido aqui; PR 36)
    manager, window.manager = window.manager, None
    window._show_reader()
    alone = window.reader_label.isVisible()
    window.manager = manager
    window._show_reader()
    assert (alone, window.reader_label.isVisible()) == (False, True)
    # o idioma trocado no meio da abertura refaz a largura com o texto novo (PR 36)
    window._cancel_text("Cancelar" * 3)
    assert cancel.width() == cancel.fontMetrics().horizontalAdvance("Cancelar" * 3) + theme.CANCEL_GAP + 2 * theme.LINK_PAD
    window._cancel_text(i18n.tr("button.cancel"))
    window._set_opening(False)
    # revisao 17/12: a folha da lista Linhas e so dela (RowsCombo), e pega: a borda de cima na cor dos controles
    assert window.limit_combo.grab().toImage().pixelColor(window.limit_combo.width() // 2, 0).name() == colors["control_border"]
    first, last = window.scope_buttons
    corners = [QPoint(0, 0), QPoint(first.width() - 1, 0), QPoint(first.width(), 0), QPoint(first.width() + last.width() - 1, 0)]
    page, row = window.data_page.grab().toImage(), first.mapTo(window.data_page, QPoint(0, first.height() // 2))
    top = [page.pixelColor(first.mapTo(window.data_page, c)).name() for c in corners]
    assert last.x() - first.geometry().right() == 1 and top[0] == top[3] == colors["bg"] and colors["bg"] not in (top[1], top[2])
    # dono 17/12, tudo pelo Rust: entre os dois uma linha so, de 1 px, na cor da borda (o escolhido cheio dentro da moldura)
    assert [page.pixelColor(row.x() + first.width() + d, row.y()).name() for d in (-3, -2, -1, 0, 1, 2)].count(colors["control_border"]) == 1
    # e a largura do Rust: os 2 textos, 10 px de cada lado de cada um e 3 bordas de 1 px (revisao 17/12: eram 4)
    assert first.width() + last.width() == sum(b.fontMetrics().horizontalAdvance(b.text()) for b in (first, last)) + 4 * theme.BUTTON_PAD + 3
    assert window.table_list.accessibleDescription() == "Table Rows"
    assert not {"Ctrl+1", "Ctrl+2", "Ctrl+3", "Ctrl+4", "Ctrl+T", "Ctrl+L", "Ctrl+Shift+C"} & {a.shortcut().toString() for a in window.findChildren(QAction)}
    # dono 17/12: a lista e a grade da Pesquisa Avancada numa moldura so (a borda das caixas de texto), a linha tenue entre elas
    window.tabs.setCurrentWidget(window.terms_page)
    QApplication.processEvents()
    shot, mid, line = window.terms_results.grab().toImage(), window.terms_results.height() // 2, window.terms_found.geometry().right() + 1
    assert [w.frameWidth() for w in (window.terms_found, window.terms_table)] + [shot.pixelColor(0, mid).name(), shot.pixelColor(line, mid).name()] == [0, 0, colors["control_border"], colors["border"]]
    _select_table(qtbot, window, "people")
    window.tabs.setCurrentWidget(window.schema_table)
    for view in (window.data_table, window.schema_table, window.sql_table, window.terms_table):
        header = view.horizontalHeader()
        assert header.height() == theme.HEADER_H == 28 and not header.font().bold() and header.defaultAlignment() & Qt.AlignmentFlag.AlignLeft
    assert window.table_list.header().height() == 28 and window.data_table.verticalScrollBar().width() == 12 and "QScrollBar::add-line:vertical" in theme.SHEET
    bar = window.tabs.tabBar()  # a largura da aba = o texto na letra de 15 px + 12 de cada lado; o numero da linha, na de 13 px
    got_tabs, want_tabs = [bar.tabRect(i).width() - 24 - theme.TAB_GAP for i in range(2)], [_width(bar.tabText(i), theme.FONTS["font_tab"]) for i in range(2)]
    assert got_tabs == want_tabs if sys.platform == "win32" else all(abs(a - b) <= 1 for a, b in zip(got_tabs, want_tabs))
    assert f"padding: 0 6px; font-size: {theme.FONTS['font_small']}pt;" in QApplication.instance().styleSheet()  # o numero da linha: 13 px


def test_keyboard_reaches_the_titles_and_the_menus_and_nothing_fires_behind_them(qtbot, window: MainWindow, monkeypatch) -> None:
    # F45 (setas), F46 (Tab ate o titulo, Enter/Espaco ordenam), F48 (tecla Menu na celula e no titulo), F51 (menu ou dialogo
    # aberto: nenhum atalho age atras dele)
    _select_table(qtbot, window, "people")
    view, header = window.data_table, window.data_table.horizontalHeader()
    assert isinstance(header, SortHeader) and not view.tabKeyNavigation()
    window.search_edit.setFocus()
    QTest.keyClick(window.search_edit, K.Key_Tab)
    assert QApplication.focusWidget() is header
    for key, sort in ((K.Key_Return, ("id", False)), (K.Key_Space, ("id", True)), (K.Key_Return, None)):
        QTest.keyClick(header, key)
        qtbot.waitUntil(lambda: window._busy == 0 and window.data_sort == sort, timeout=30000)
    QTest.keyClick(header, K.Key_Right)
    QTest.keyClick(header, K.Key_Space)
    qtbot.waitUntil(lambda: window._busy == 0 and window.data_sort == ("name", False), timeout=30000)
    asked = []
    monkeypatch.setattr(window, "_popup_header_menu", lambda v, pos: asked.append(v.horizontalHeader().logicalIndexAt(pos)))
    for target in (header, view):
        if target is view:  # a celula: o menu abre na hora (exec); o Esc o fecha e devolve o foco a grade (as 4)
            view.setFocus()
            QTimer.singleShot(200, lambda: QTest.keyClick(QApplication.activePopupWidget(), K.Key_Escape))
        QApplication.sendEvent(target, QContextMenuEvent(QContextMenuEvent.Reason.Keyboard, QPoint(5, 5), target.mapToGlobal(QPoint(5, 5))))  # Menu / Shift+F10
    assert (asked, QApplication.focusWidget()) == ([1], view)  # o titulo com o foco (name); a celula: o foco de volta
    menus = [window.menuBar().actions()[0].menu(), window.menuBar().actions()[1].menu()]
    QTest.keyClick(window, K.Key_F, Qt.KeyboardModifier.AltModifier)  # a barra de menus abre o Arquivo
    assert QApplication.activePopupWidget() is menus[0]
    QTest.keyClick(menus[0], K.Key_Down)
    assert menus[0].activeAction() is not None
    QTest.keyClick(menus[0], K.Key_Right)  # a barra de menus: Direita passa para o menu seguinte
    assert QApplication.activePopupWidget() is menus[1]
    fired = QSignalSpy(window.favorite_action.triggered)
    spies = [QSignalSpy(a.triggered) for a in (window.open_action, window.save_action, window.reload_action, window.close_db_action, window.quit_action)]

    def keys(target: QWidget) -> None:
        for key, mod in ((K.Key_O, Qt.KeyboardModifier.ControlModifier), (K.Key_S, Qt.KeyboardModifier.ControlModifier), (K.Key_F5, Qt.KeyboardModifier.NoModifier),
                         (K.Key_W, Qt.KeyboardModifier.ControlModifier), (K.Key_Q, Qt.KeyboardModifier.ControlModifier)):
            QTest.keyClick(target, key, mod)

    keys(menus[1])
    menus[1].close()
    box = ColumnsDialog("t", ["a"], set(), window)
    qtbot.addWidget(box)
    box.open()
    keys(box)
    keys(window)
    box.close()
    assert [len(s) for s in spies] == [0] * 5
    window.table_list.setFocus()
    QTest.keyClick(window, K.Key_D, Qt.KeyboardModifier.ControlModifier)
    assert len(fired) == 1  # a prova de que o teste entrega atalhos: Ctrl+D (favorita) age na janela livre


def test_the_title_arrows_skip_the_mark_box_and_a_hidden_column(qtbot, window: MainWindow) -> None:
    # PR 32: a caixa de marcar e a ultima coluna do modelo; Direita la e Enter limpavam
    # a ordem. Coluna oculta com o foco: Enter nao fazia nada
    _select_table(qtbot, window, "people")
    header = window.data_table.horizontalHeader()
    for _ in range(4):  # id, name, score e para
        QTest.keyClick(header, K.Key_Right)
    QTest.keyClick(header, K.Key_Return)
    qtbot.waitUntil(lambda: window._busy == 0 and window.data_sort == ("score", False), timeout=5000)
    header.focus_section = 0
    window.data_table.setColumnHidden(0, True)
    QTest.keyClick(header, K.Key_Return)  # a 1a visivel: name
    qtbot.waitUntil(lambda: window._busy == 0 and window.data_sort == ("name", False), timeout=5000)


def test_menus_have_the_tauri_marks_also_after_a_theme_switch(qtbot, people_db: Path) -> None:
    # PR 32: o menu do titulo, o da linha de status e o da celula (o Qt o cria no clique) nasciam
    # sem o estilo dos menus. 13/12: trocado o tema, Configuracoes > Tema fechava o programa (o PyQt entregava a opcao
    # do item como QStyleOptionViewItem e o checkType dava erro em menus.py)
    theme.apply(False)  # como o main.py: a folha antes da janela
    window = MainWindow()
    qtbot.addWidget(window)
    window.show()
    window.open_database(people_db)
    qtbot.waitUntil(lambda: window.loaded_table is not None and window._busy == 0, timeout=30000)
    styled, drawn = [], []  # o menu da celula some ao fechar (exec): le antes
    popup = QApplication.activePopupWidget
    QTimer.singleShot(200, lambda: (styled.append(popup().testAttribute(Qt.WidgetAttribute.WA_SetStyle)), popup().close()))
    QApplication.sendEvent(window.data_table.viewport(), QContextMenuEvent(QContextMenuEvent.Reason.Mouse, QPoint(5, 40)))
    theme.apply(True)  # o usuario troca o tema com a janela aberta
    theme.apply(False)
    for menu in (window.header_menu(0), next(a.menu() for a in window.settings_menu.actions() if a.menu())):  # ✓ e ●
        menu.popup(QPoint(10, 10))
        qtbot.waitUntil(menu.isVisible, timeout=2000)
        image = menu.grab().toImage()
        drawn.append(any(image.pixelColor(x, y).name() == theme.COLORS[False]["mark"] for y in range(image.height()) for x in range(40)))
        menu.close()
    status = window.status_menu(window.status_label)
    status.popup(QPoint(10, 10))  # o estilo entra no polish, ao abrir
    styled.append(status.testAttribute(Qt.WidgetAttribute.WA_SetStyle))
    assert (drawn, styled) == ([True, True], [True, True])


def test_menu_shortcuts_sit_at_the_right_in_the_muted_color_in_a_box_as_wide_as_tauri(qtbot) -> None:
    # 1.5.3 (dono 14/12): o Qt punha os atalhos numa coluna alinhada a esquerda e na cor do texto; Go, Rust e Zig os
    # poem na ponta direita do item, na cor apagada. A caixa tem ao menos a largura da do Tauri (a da barra: 250 px)
    theme.apply(False)  # como o main.py: a folha antes da janela (o menu tem estilo proprio e so a pega ao nascer)
    window = MainWindow()
    qtbot.addWidget(window)
    window.show()
    file_menu = window.menuBar().actions()[0].menu()
    file_menu.popup(QPoint(10, 10))
    qtbot.waitUntil(file_menu.isVisible, timeout=2000)
    image = file_menu.grab().toImage()
    rows = [file_menu.actionGeometry(action) for action in (window.open_action, window.reload_action)]  # Ctrl+O, F5
    file_menu.close()
    # o canto de 4 px de toda caixa de menu, como Go, Rust e Zig: o pixel do canto fica de fora (transparente)
    assert (image.pixelColor(0, 0).alpha(), image.pixelColor(image.width() // 2, 0).alpha()) == (0, 255)
    inks = [[(x, image.pixelColor(x, y)) for x in range(rect.center().x(), rect.right())
             for y in range(rect.top(), rect.bottom()) if image.pixelColor(x, y).lightness() < 200] for rect in rows]
    ends = [max(x for x, _color in ink) for ink in inks]
    # os dois atalhos terminam juntos na ponta do item (numa coluna a esquerda o F5 terminaria bem antes do Ctrl+O)
    assert abs(ends[0] - ends[1]) <= 2 and rows[0].right() - ends[0] <= Menu.SHORTCUT_RIGHT + 6
    assert min((color for _x, color in inks[0]), key=lambda color: color.lightness()).name() == theme.COLORS[False]["muted"]
    assert file_menu.width() >= max(MENU_WIDTH, 250)  # 250 = o Tauri, fora da constante do app (que poderia mudar junto)
    assert window.createPopupMenu() is None  # sem o menu do Qt de Tabelas e Log no clique direito das barras


def test_reopening_a_changed_file_keeps_filter_sort_and_hidden_columns_by_name(qtbot, tmp_path: Path) -> None:
    # F43, F44: no F5 de um arquivo que ganhou uma coluna na frente, a seta de ordenar, as ocultas e o filtro seguem o NOME
    path, conn = tmp_path / "f5.sqlite", None
    conn = sqlite3.connect(path)
    conn.execute("create table t (a integer, b text, c text)")
    conn.executemany("insert into t values (?, ?, ?)", [(i, f"b{i % 3}", f"c{i}") for i in range(9)])
    conn.commit()
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(path)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    header = win.data_table.horizontalHeader()
    header.setSortIndicator(1, Qt.SortOrder.DescendingOrder)
    win.set_hidden_columns({"c"})
    win.add_filter("b", "b1")
    qtbot.waitUntil(lambda: win._busy == 0 and win.matched_rows == 3, timeout=30000)
    conn.executescript("drop table t; create table t (z integer, a integer, b text, c text);"
                       "insert into t values (100, 1, 'b1', 'c1'), (104, 4, 'b1', 'c4'), (107, 7, 'b1', 'c7'), (108, 8, 'b2', 'c8');")
    conn.commit()
    win.reload_action.trigger()
    qtbot.waitUntil(lambda: win.table_model.columns == ["z", "a", "b", "c"] and win._busy == 0, timeout=30000)
    assert (win.data_sort, header.sortIndicatorSection(), header.sortIndicatorOrder()) == (("b", True), 2, Qt.SortOrder.DescendingOrder)
    assert (win.hidden_columns, win.filters, [win.data_table.isColumnHidden(c) for c in range(4)]) == ({"c"}, [("b", "b1")], [False, False, False, True])
    assert [win.data_proxy.index(r, 1).data() for r in range(win.data_proxy.rowCount())] == ["1", "4", "7"]
    conn.executescript("drop table t; create table t (z integer, a integer); insert into t values (1, 2);")
    conn.commit()
    win.reload_action.trigger()  # a coluna da ordem, do filtro e oculta sumiu: a tabela abre sem elas, sem erro (as 4)
    qtbot.waitUntil(lambda: win.table_model.columns == ["z", "a"] and win._busy == 0, timeout=10000)
    assert (win.data_sort, header.sortIndicatorSection(), win.filters, win.hidden_columns) == (None, -1, [], set())
    conn.close()


def test_other_screens_keep_their_colors_without_focus_and_have_no_extra_scroll_bar(qtbot, real_font, window: MainWindow) -> None:
    # F62 (abas e a linha embaixo iguais com a janela sem foco), F64 (Schema, SQL e Pesquisa Avancada: so a barra da grade)
    window.activateWindow()
    qtbot.waitUntil(window.isActiveWindow, timeout=5000)
    before = window.tabs.grab().toImage()
    other = QWidget()
    qtbot.addWidget(other)
    other.show()
    other.activateWindow()
    qtbot.waitUntil(lambda: not window.isActiveWindow(), timeout=5000)
    assert window.tabs.grab().toImage() == before
    for index, view in ((1, window.schema_table), (2, window.sql_table), (3, window.terms_table)):
        window.tabs.setCurrentIndex(index)
        QApplication.processEvents()
        around = []
        parent = view.parentWidget()
        while parent is not None and parent is not window.tabs.parentWidget():
            around += [bar for bar in (parent.verticalScrollBar(), parent.horizontalScrollBar()) if bar.isVisible()] if isinstance(parent, QAbstractScrollArea) else []
            parent = parent.parentWidget()
        assert around == [], index


def test_preferences_enter_and_choose_and_the_texts_of_the_search_and_the_line(qtbot, window: MainWindow, monkeypatch) -> None:
    # F49 (Enter numa caixa de marcar = OK sem marcar; no Escolher... abre a pasta e nao fecha), F40 (a busca da aba Dados nos
    # 3 idiomas, sem o nome da tabela), F02/F05/F56 (setas no lugar e linha de baixo com a tabela velha ate a nova chegar)
    general = {"theme": "system", "language": "en", "scope": "all", "show_null": False, "default_dir": ""}
    box = Preferences(general, window.terms_defaults(), False, window)
    qtbot.addWidget(box)
    box.show()
    QTest.keyClick(box.show_null, K.Key_Return)
    assert box.result() == 1 and not box.show_null.isChecked()
    chosen = []
    monkeypatch.setattr("ui.dialogs.QFileDialog.getExistingDirectory", lambda *a: chosen.append(a[1]) or "")
    box = Preferences(general, window.terms_defaults(), False, window)
    qtbot.addWidget(box)
    box.show()
    QTest.keyClick(box.choose_dir, K.Key_Return)
    assert len(chosen) == 1 and box.result() == 0
    # pedido 101 (dono 16/12): em Tabela atual a dica diz o nome da tabela aberta (era "Pesquisar na tabela inteira")
    for language, text in (("en", "Search the current table empty_table"), ("es", "Buscar en la tabla actual empty_table"),
                           ("pt_BR", "Pesquisar na tabela atual empty_table")):
        i18n.set_language(language)
        window.retranslate()
        assert window.search_edit.placeholderText() == text
    i18n.set_language("en")
    # PR 35: a dica segue a tabela no clique, antes de ela chegar, como G, R e Z (ficava a anterior ate a carga)
    window.table_list.setCurrentItem(window.table_list.findItems("people", Qt.MatchFlag.MatchExactly)[0])
    assert window.search_edit.placeholderText() == "Search the current table people"
    _select_table(qtbot, window, "people")
    previous, following = window.page_buttons
    place, line = (previous.x(), following.geometry().right()), window.info_label.text()
    window.scope_buttons[1].click()
    window.search_edit.setText("zzz")
    window._search_now()
    assert [(previous.x(), following.geometry().right()), previous.isEnabled(), following.isEnabled()] == [place, False, False]
    window.search_edit.setText("")
    window.scope_buttons[0].click()
    qtbot.waitUntil(lambda: window._busy == 0, timeout=30000)
    window._apply_search()
    window.table_list.setCurrentItem(window.table_list.findItems("empty_table", Qt.MatchFlag.MatchExactly)[0])
    assert window.info_label.text() == line and window.table_model.first_row == 1  # a tabela nova ainda nao chegou
    qtbot.waitUntil(lambda: window.loaded_table is not None and window.loaded_table[0] == "empty_table" and window._busy == 0, timeout=30000)
    assert window.info_label.text() != line
