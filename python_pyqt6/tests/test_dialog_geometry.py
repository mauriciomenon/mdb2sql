"""Geometria de todos os dialogos, nos 3 idiomas: nada sai da caixa e os botoes de uma linha tem o mesmo tamanho.

O Go mostrou o Cancelar da pergunta de exportar metade fora da caixa (01/12): a comparacao de pixels so compara uma
versao com ela mesma; esta regra vale sozinha (REGRA_VISUAL: botoes alinhados, nada cortado; dono: botoes iguais).
"""

import sys
from pathlib import Path

import pytest
from PyQt6.QtCore import QPoint, QRect, Qt, QTimer
from PyQt6.QtTest import QTest
from PyQt6.QtWidgets import QAbstractButton, QAbstractScrollArea, QApplication, QComboBox, QDialog, QLabel, QLineEdit, QMessageBox, QProgressBar, QProgressDialog, QPushButton, QScrollBar, QTabWidget, QWidget

from shared import i18n
from shared.display import decide
from ui import theme
from ui.dialogs import PROGRESS_WIDTHS, AboutDialog, ColumnsDialog, DisplayWarning, Preferences, ProgressDialog, SearchHelp, TermsPreferences, widest_text
from ui.main_window import MainWindow
from ui.top_bar import CONTROL_HEIGHT

CHECKED = (QAbstractButton, QLabel, QLineEdit, QComboBox)
MARGIN, GAP = 20, 8  # decisao 15: distancia das bordas e entre botoes vizinhos


@pytest.fixture(autouse=True)
def themed(qapp):
    # 1.5.2: as regras de geometria valem com as cores e formas do app (theme.py), como no exe
    theme.apply(dark=False)


def problems(dialog: QDialog) -> list[str]:
    """O que sai da caixa do dialogo e as linhas de botoes com tamanhos diferentes."""
    found = []
    box = dialog.rect()
    rows: dict[int, list[tuple[str, int, int]]] = {}
    for widget in dialog.findChildren(QWidget):
        if not isinstance(widget, CHECKED) or not widget.isVisibleTo(dialog):
            continue
        parent = widget.parentWidget()
        while parent is not None and parent is not dialog and not isinstance(parent, QAbstractScrollArea):
            parent = parent.parentWidget()
        if isinstance(parent, QAbstractScrollArea):
            continue  # dentro de uma lista que rola: a propria area de rolagem e conferida
        rect = QRect(widget.mapTo(dialog, QPoint(0, 0)), widget.size())
        name = getattr(widget, "text", lambda: "")() or type(widget).__name__
        if not box.contains(rect):
            found.append(f"{type(dialog).__name__}: '{name}' {rect.getCoords()} fora de {box.getCoords()}")
        if isinstance(widget, QPushButton):
            row = next((top for top in rows if abs(top - rect.top()) <= 3), rect.top())
            rows.setdefault(row, []).append((name, rect.width(), rect.height()))
    for row in rows.values():
        if len({w for _, w, _ in row}) > 1 or len({h for _, _, h in row}) > 1:
            found.append(f"{type(dialog).__name__}: botoes diferentes na mesma linha {row}")
    return found


def button_problems(dialog: QDialog, common: int) -> list[str]:
    """Decisoes 1 e 2 (01/12, iguais nas 4): botao de dialogo com os 29 px da barra de cima e nunca mais estreito que a
    largura comum dos botoes dela nem que o proprio texto com 16 px de cada lado."""
    found = []
    for button in dialog.findChildren(QPushButton):
        if not button.isVisibleTo(dialog):
            continue
        text = button.fontMetrics().horizontalAdvance(button.text().replace("&", "")) + 32
        if button.height() != CONTROL_HEIGHT or button.width() < max(common, text):
            found.append(f"{type(dialog).__name__}: '{button.text()}' {button.width()}x{button.height()}"
                         f" (comum {common}x{CONTROL_HEIGHT}, texto {text})")
        # decisao 3: nenhum em cor de destaque; dono 14/12: o botao com o foco (o padrao ao abrir, como nas outras 3) com a propria borda mais forte
        edge = button.grab().toImage().pixelColor(0, button.height() // 2).name()
        if button.property("main") or button.styleSheet() or edge != theme.COLORS[False]["muted" if button.hasFocus() else "control_border"] or button.isDefault() != (dialog.focusWidget() is button):
            found.append(f"{type(dialog).__name__}: '{button.text()}' em destaque, com a borda {edge} ou com o foco em {type(dialog.focusWidget()).__name__} (tem o foco: {button.hasFocus()})")
    return found


def _outside_scroll(widget: QWidget, dialog: QDialog) -> bool:
    parent = widget.parentWidget()
    while parent is not None and parent is not dialog and not isinstance(parent, QAbstractScrollArea):
        parent = parent.parentWidget()
    return not isinstance(parent, QAbstractScrollArea)


def margin_problems(dialog: QDialog) -> list[str]:
    """Decisao 15 (01/12, igual nas 4): todo texto, campo e botao a pelo menos 20 px das 4 bordas da area interna; os
    botoes da ultima linha no canto de baixo a direita, a exatamente 20 px da borda direita e da de baixo, 8 px entre
    os vizinhos (um grupo a esquerda, quando ha, comeca a 20 px da borda esquerda)."""
    found, name = [], type(dialog).__name__
    inner = dialog.rect().adjusted(MARGIN, MARGIN, -MARGIN, -MARGIN)
    buttons = []
    for widget in dialog.findChildren(QWidget):
        if (not isinstance(widget, (*CHECKED, QAbstractScrollArea, QTabWidget, QProgressBar))
                or not widget.isVisibleTo(dialog) or not _outside_scroll(widget, dialog)):
            continue
        rect = QRect(widget.mapTo(dialog, QPoint(0, 0)), widget.size())
        if not inner.contains(rect):
            text = getattr(widget, "text", lambda: "")() or type(widget).__name__
            found.append(f"{name}: '{text}' {rect.getCoords()} a menos de {MARGIN} px da borda ({dialog.width()}x"
                         f"{dialog.height()})")
        if isinstance(widget, QPushButton):
            buttons.append(rect)
    if buttons:
        bottom = max(rect.bottom() for rect in buttons)
        row = sorted((rect for rect in buttons if abs(rect.bottom() - bottom) <= 3), key=QRect.left)
        right, below = dialog.width() - row[-1].right() - 1, dialog.height() - bottom - 1
        if (right, below) != (MARGIN, MARGIN):
            found.append(f"{name}: botoes de baixo a {right} px da direita e {below} px de baixo (nao {MARGIN})")
        for before, after in zip(row, row[1:]):
            gap = after.left() - before.right() - 1
            if gap != GAP and not (gap > GAP and row[0].left() == MARGIN):
                found.append(f"{name}: {gap} px entre botoes vizinhos (nao {GAP})")
    return found


def every_dialog(win: MainWindow) -> list[QDialog]:
    """Os dialogos como o app os cria, com os textos mais longos que podem aparecer."""
    _, notice = decide({"WAYLAND_DISPLAY": "wayland-0"}, "ID=debian\n", [])
    general = {"theme": "system", "language": i18n.language(), "scope": win.default_scope(), "show_null": False,
               "default_dir": ""}
    columns = [f"COLUNA_COM_NOME_LONGO_{n}" for n in range(40)]
    found_box, _, _ = win.found_rows_box(1_234_567)
    return [AboutDialog(win), ColumnsDialog("RANGER_SOACCU", columns, set(), win), DisplayWarning(notice, win),
            Preferences(general, win.terms_defaults(), False, win), Preferences(general, win.terms_defaults(), True, win),
            TermsPreferences(win.terms_options(), win), win.exit_box(Path("2026-11-13 DB3 com nome longo.accdb")),
            win.export_running_box("RANGER_SOACCU_com_nome_longo.xlsx"), found_box, win.found_rows_box(1)[0],
            win.overwrite_box(1_234), SearchHelp(win)]


@pytest.mark.parametrize("language", ["en", "es", "pt_BR"])
def test_every_dialog_keeps_its_contents_inside_and_equal_buttons(qtbot, real_font, language: str) -> None:
    i18n.set_language(language)
    try:
        win = MainWindow()
        qtbot.addWidget(win)
        found = []
        for dialog in every_dialog(win):
            dialog.show()
            QApplication.processEvents()
            found += problems(dialog)
            found += button_problems(dialog, win.open_button.width())
            found += margin_problems(dialog)
            dialog.close()
            dialog.deleteLater()
        assert found == [], "\n".join(found)
    finally:
        i18n.set_language("en")


@pytest.mark.parametrize("language", ["en", "es", "pt_BR"])
def test_progress_dialogs_keep_the_dialog_rules(qtbot, real_font, language: str) -> None:
    # o progresso de exportar, de Salvar e da Pesquisa Avancada (o mesmo _start_job) segue as regras dos outros
    # dialogos: nada fora, Cancelar de 29 px na largura comum (decisao 2), margem de 20 px com ele no canto (15)
    from backend.export import Cancelled

    def slow(_report, cancel):
        cancel.wait(30)
        raise Cancelled()

    i18n.set_language(language)
    try:
        win = MainWindow()
        qtbot.addWidget(win)
        win.resize(700, 600)  # o dialogo centrado cabe na tela virtual de 800 px do offscreen
        found = []
        out = Path("RANGER_SOACCU_com_nome_longo.xlsx")
        for start, end in ((lambda: win._start_export(out, slow, "rows"), lambda d: d.findChild(QAbstractButton).click()),
                           (lambda: win._start_export(out, slow, "tables", saving=True),
                            lambda d: QTest.keyClick(d, Qt.Key.Key_Escape)),
                           (lambda: win._start_job(i18n.tr("terms.run"), i18n.tr("terms.progress", done="1", total="12",
                                                                                 table="RANGER_SOACCU"), slow, print, ""),
                            lambda d: d.close())):  # Cancelar, Esc e o X cancelam do mesmo jeito (decisao 11)
            start()
            dialog = win.findChild(QProgressDialog)
            QApplication.processEvents()
            found += problems(dialog) + button_problems(dialog, win.open_button.width()) + margin_problems(dialog)
            # centrado na janela (REGRA_VISUAL); o Qt desconta ate 10 px de moldura. Varredura 01/12: estava 59 px a
            # direita no exe (centrado com o tamanho antigo e so depois aumentado)
            off = dialog.geometry().center().x() - win.geometry().center().x()
            found += [f"progresso a {off} px do centro da janela"] * (abs(off) > 12)
            end(dialog)
            qtbot.waitUntil(lambda: win._job is None and not win.findChildren(QProgressDialog), timeout=30000)
        assert found == [], "\n".join(found)
    finally:
        i18n.set_language("en")


def test_advanced_search_fits_the_1280_window_and_wraps_at_720(qtbot, real_font) -> None:
    # varredura 01/12 (como o Tauri db48ca4 e ba32336): na janela de 1280x800 (area interna 1264x761) a aba cabe sem
    # rolar, com os nao encontrados e o Copiar na tela (o resultado e a parte que encolhe); na de 720 as acoes descem
    # de linha: nada rola para o lado e nenhum botao sai da aba (Pesquisar e Salvar saiam cortados)
    font, style = QApplication.font(), QApplication.style().name()
    font.setPointSizeF(10.5)  # a fonte do exe (main.py)
    QApplication.setFont(font)
    exe_look = sys.platform == "win32" and QApplication.setStyle("windows11") is not None  # e o estilo dele
    try:
        win = MainWindow()
        qtbot.addWidget(win)
        win.show()
        win.stack.setCurrentWidget(win.tabs)
        win.tabs.setCurrentWidget(win.terms_page)
        page = win.terms_page
        for width in (1264, 704):
            win.resize(width, 761)
            QApplication.processEvents()
            view = page.viewport()
            outside = [b.text() for b in page.findChildren(QPushButton) if b.mapTo(view, QPoint(b.width(), 0)).x() > view.width()]
            # a altura so com a fonte e o estilo do exe: com outros as linhas tem outra altura
            down = page.verticalScrollBar().maximum() if width == 1264 and exe_look else 0
            assert (page.horizontalScrollBar().maximum(), down, outside) == (0, 0, []), width
            boxes = [page.widget().layout().itemAt(i).geometry() for i in range(page.widget().layout().count())]
            assert all(a.bottom() < b.top() for a, b in zip(boxes, boxes[1:])), (width, boxes)  # nada sobreposto
            # pedido 102: a ajuda e o ? da linha do rotulo descem de linha na estreita, nada cortado
            assert all(w.mapTo(view, QPoint(w.width(), 0)).x() <= view.width() for w in (win.terms_help, win.terms_help_button)), width
            # dono 16/12 14h, na letra do exe: o ? de 19 px (o 1lh do Go e do Rust) e o rotulo na caixa de 29 px do par
            assert sys.platform != "win32" or (win.terms_help_button.width(), win.terms_help_button.height(), win.terms_label.height()) == (19, 19, 29)
            # dono 16/12 14h10: na de 1264 os dois modos lado a lado cabem inteiros nos 3 idiomas (o Exato do es e o mais
            # largo); ~14h58: com o respiro do tema (FIELD_PAD, HINT_COLUMN), nunca menor; na estreita so a do modo
            # escolhido, inteira dentro da caixa
            fits, hint = [], win.terms_hint
            for code in ("en", "pt_BR", "es") if width == 1264 and exe_look else ():
                i18n.set_language(code)
                # 17/12 (tudo pelo Rust: respiro 4/12): no es o Exato do Qt media 464 px na metade de 460; o dono escolheu
                # encurtar o texto es nas 4 ("halla"/"no halla"), entao os dois modos cabem nos 3 idiomas, como Go e Rust
                fits += [len(hint.frames()) == 2] + [hint.width_of(rule, rows) <= frame.width() for (rule, rows), frame in zip(hint.blocks(), hint.frames())]
            i18n.set_language("en")
            assert fits == [True] * len(fits), (width, fits, [hint.width_of(*block) for block in hint.blocks()], [f.width() for f in hint.frames()])
            assert width == 1264 or [(f.left(), f.right()) for f in hint.frames()] == [(0, hint.width() - 1)], (width, hint.frames())
    finally:
        QApplication.setStyle(style)


def test_progress_box_keeps_its_size_through_the_job(qtbot, real_font) -> None:
    # dono 17/12: a caixa de andamento nao muda de tamanho com o nome de cada tabela (nasce no do mais longo), entre o
    # minimo e o maximo de PROGRESS_WIDTHS
    win = MainWindow()
    qtbot.addWidget(win)
    longest = "TABELA_COM_UM_NOME_BEM_LONGO_PARA_QUEBRAR_A_LINHA_DA_CAIXA_DE_ANDAMENTO"
    text = lambda name: i18n.tr("terms.progress", done="7", total="12", table=name)  # noqa: E731
    box = ProgressDialog(text("A"), win, text(longest))
    qtbot.addWidget(box)
    box.show()
    sizes = {(box.width(), box.height())}
    for name in ("B", longest, "MEDIA_TABELA", "C"):
        box.setLabelText(text(name))
        QApplication.processEvents()
        sizes.add((box.width(), box.height()))
    assert len(sizes) == 1 and PROGRESS_WIDTHS[0] <= box.width() <= PROGRESS_WIDTHS[1], sizes
    # PR 36: na exportacao por linhas o item e "N linhas", que a caixa reserva tambem (sem tabela de nome longo)
    seen = {}
    win._start_job = lambda *args, **kw: seen.update(kw)
    win._start_export(Path("x.csv"), lambda report, cancel: 0, "rows")
    rows = i18n.tr("export.running_item", name="x.csv", item=i18n.counted("export.rows", 123_456_789))
    assert box.fontMetrics().horizontalAdvance(seen["widest"]) >= box.fontMetrics().horizontalAdvance(rows), seen
    assert widest_text(["iiiiiiii", "MMMM"]) == "MMMM"  # PR 36: em pixels, nao em letras


def test_advanced_search_at_704_fits_without_a_scroll_bar(qtbot, real_font) -> None:
    # revisao 17/12 (linha 16 das diferencas, como Go e Rust): pt-BR, Contem (a linha do modo em 3 linhas), 704 x 761 na
    # letra e no tema do exe; com 8 px embaixo da aba ela rolava 4 px (build 16)
    font, style = QApplication.font(), QApplication.style().name()
    font.setPointSizeF(10.5)
    QApplication.setFont(font)
    exe_look = sys.platform == "win32" and QApplication.setStyle("windows11") is not None
    theme.apply(False)
    win = MainWindow()
    qtbot.addWidget(win)
    try:
        win.show()
        win.stack.setCurrentWidget(win.tabs)
        win.tabs.setCurrentWidget(win.terms_page)
        win.set_language("pt_BR")
        win.match_buttons[1].click()
        win.resize(704, 761)
        QApplication.processEvents()
        assert not exe_look or win.terms_page.verticalScrollBar().maximum() == 0
    finally:
        win.set_language("en")
        QApplication.setStyle(style)


def test_rows_box_is_as_high_as_its_neighbours_and_grids_do_not_stretch_the_last_column(qtbot, real_font) -> None:
    # dono 05/12: caixa "Rows" (item 9) e largura das colunas (item 16) como Rust e Go: a caixa tinha 26 px entre
    # vizinhos de 28 e a ultima coluna da grade esticava ate a borda
    font, style = QApplication.font(), QApplication.style().name()
    font.setPointSizeF(10.5)
    QApplication.setFont(font)
    QApplication.setStyle("windows11")
    try:
        win = MainWindow()
        qtbot.addWidget(win)
        win.show()
        win.stack.setCurrentWidget(win.tabs)
        win.tabs.setCurrentWidget(win.data_page)
        QApplication.processEvents()
        line = {w.accessibleName() or w.text(): w.height()
                for w in (win.search_edit, win.limit_combo, win.columns_button, *win.scope_buttons)}
        search = line.pop(win.search_edit.accessibleName() or win.search_edit.text())
        assert (search, set(line.values())) == (27, {29}), line  # dono 17/12, tudo pelo Rust: a busca 27, os vizinhos 29
        for view in (win.data_table, win.sql_table, win.terms_table, win.schema_table):
            assert not view.horizontalHeader().stretchLastSection(), view.accessibleName()
    finally:
        QApplication.setStyle(style)


def test_search_line_gaps_about_steps_and_mode_line_breaks_as_rust(qtbot, real_font) -> None:
    # padronizar 16/12 (ALVOS 21, 25 e 15, como o Rust), na letra do exe: 12 px entre os itens da linha da busca e 6 entre
    # as linhas que quebram; o Sobre com o passo de 24 px e 20 px do texto ao Fechar; o modo so quebra depois do "·"
    font = QApplication.font()
    font.setPointSizeF(10.5)
    QApplication.setFont(font)
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.stack.setCurrentWidget(win.tabs)
    QApplication.processEvents()
    pair, rows = win.scope_buttons[0].parentWidget(), win.limit_combo.parentWidget()
    edges = [(w.x(), w.geometry().right()) for w in (win.search_edit, pair, rows, win.columns_button)]
    assert [b[0] - a[1] - 1 for a, b in zip(edges, edges[1:])] == [12, 12, 12]
    win.resize(704, 761)
    QApplication.processEvents()
    # 6 px entre a 1a linha e a que quebrou (qual item desce depende das larguras: 17/12, tudo pelo Rust)
    items = (win.search_edit, pair, rows, win.columns_button)
    top = min(w.y() for w in items)
    first = [w for w in items if w.y() < top + 10]  # a 1a linha (a busca de 27 px fica 1 px abaixo, no meio dela)
    wrapped = [w.y() for w in items if w not in first]
    assert wrapped and min(wrapped) - max(w.geometry().bottom() for w in first) - 1 == 6
    about = AboutDialog(win)
    qtbot.addWidget(about)
    about.show()
    QApplication.processEvents()
    ys, close = [label.y() for label in about.lines + about.links], about.findChild(QPushButton)
    steps = {b - a for a, b in zip(ys, ys[1:])}
    assert (steps == ({24} if sys.platform == "win32" else {about.lines[0].height() + 5})) and close.mapTo(about, QPoint(0, 0)).y() - about.links[0].geometry().bottom() - 1 == 20
    shown = QLabel.text(win.terms_count)  # o texto como o Qt o quebra: so o espaco depois do "·" quebra a linha
    assert win.terms_count.text() == "0 input lines · Exact · All tables" and {shown[n - 1] for n, c in enumerate(shown) if c == " "} == {"·"}
    # dono 17/12, tudo pelo Rust: o rotulo dos termos com os lados dos botoes da linha (10 px e a borda), como o .terms-label
    label = win.terms_label
    assert (label.sizeHint().width() - label.fontMetrics().horizontalAdvance(label.text())) in ({2 * (theme.BUTTON_PAD + 1)} if sys.platform == "win32" else {2 * (theme.BUTTON_PAD + 1), 2 * (theme.BUTTON_PAD + 1) + 1})


BOXES = {"exit": lambda w: w.exit_box(Path("db.accdb")), "running": lambda w: w.export_running_box("x.csv"),
         "found": lambda w: w.found_rows_box(3)[0], "overwrite": lambda w: w.overwrite_box(2),
         "wide": lambda w: w.wide_box([("t", "c", 1, 2**64 - 1)] * 7)[0],
         "preferences": lambda w: Preferences({"theme": "system", "language": "en", "scope": "all", "show_null": False,
                                               "default_dir": ""}, w.terms_defaults(), False, w),
         "terms": lambda w: TermsPreferences(w.terms_options(), w), "about": AboutDialog, "help": SearchHelp,
         "columns": lambda w: ColumnsDialog("t", ["a"], set(), w),
         "warning": lambda w: DisplayWarning(decide({"WAYLAND_DISPLAY": "w"}, "ID=debian\n", [])[1], w)}


@pytest.mark.parametrize("name", list(BOXES))
def test_the_x_does_what_esc_does(qtbot, name: str) -> None:
    # decisao 11 (01/12, igual nas 4): todo dialogo tem o X e ele faz o mesmo que o Esc (o progresso: teste acima)
    win = MainWindow()
    qtbot.addWidget(win)
    outcomes = []
    for key in ("esc", "x"):
        box = BOXES[name](win)
        assert box.windowFlags() & Qt.WindowType.WindowCloseButtonHint
        QTimer.singleShot(0, lambda b=box, k=key: b.close() if k == "x" else QTest.keyClick(b, Qt.Key.Key_Escape))
        clicked = box.exec(), getattr(box, "choice", None), getattr(box, "clickedButton", lambda: None)()
        outcomes.append((*clicked[:2], clicked[2].text() if clicked[2] else None))
    assert outcomes[0] == outcomes[1], outcomes


def test_exit_questions_wrap_a_long_name_inside_the_maximum_width(qtbot, real_font) -> None:
    # PY-D1 (auditoria 01/12) e 19 x (10/12): o texto das perguntas ao sair quebra a linha numa caixa de 580 px fixos
    # (como Go, Rust e Zig); nada sai dela nem e cortado, nem um nome de arquivo sem espaco
    win = MainWindow()
    qtbot.addWidget(win)
    boxes = [win.exit_box(Path("2026-11-13 DB3 com um nome de arquivo bem longo para passar da largura maxima.accdb")),
             win.export_running_box("RANGER_SOACCU_com_nome_longo_sem_espacos_2026-11-30_relatorio_final_completo.xlsx")]
    for box in boxes:
        box.show()
        QApplication.processEvents()
        label = box.text
        drawn = label.fontMetrics().boundingRect(QRect(0, 0, label.width(), 10**5), Qt.TextFlag.TextWordWrap.value, label.text())
        assert (box.width(), min(b.y() for b in box.buttons.values()) - label.geometry().bottom() - 1) == (580, 14)  # 14 px ate os botoes, como Go
        assert problems(box) == []
        assert drawn.width() <= label.width() and drawn.height() <= label.height(), (drawn, label.size())
        box.close()


@pytest.mark.parametrize("language", ["en", "es", "pt_BR"])
def test_preferences_grow_with_the_content_and_keep_their_size_across_tabs(qtbot, real_font, language: str) -> None:
    # decisao 14 (01/12, igual nas 4): Preferencias da aba com minimo 340 px, as de Configuracoes com minimo 460; as
    # duas crescem com o conteudo (nada cortado) e nao mudam de tamanho ao trocar de aba
    i18n.set_language(language)
    try:
        win = MainWindow()
        qtbot.addWidget(win)
        small = TermsPreferences(win.terms_options(), win)
        small.show()
        QApplication.processEvents()
        assert small.minimumWidth() == 340 and small.width() >= max(340, small.sizeHint().width())
        assert problems(small) == []
        small.close()
        general = {"theme": "system", "language": language, "scope": "all", "show_null": False, "default_dir": ""}
        sizes = []
        for terms_first in (False, True):
            box = Preferences(general, win.terms_defaults(), terms_first, win)
            box.show()
            QApplication.processEvents()
            assert box.minimumWidth() == 460 and box.width() >= max(460, box.sizeHint().width())
            for tab in (1, 0, 1):
                box.tabs.setCurrentIndex(tab)
                QApplication.processEvents()
                sizes.append((box.width(), box.height()))
                assert problems(box) == []
            box.close()
        assert len(set(sizes)) == 1, sizes
    finally:
        i18n.set_language("en")


@pytest.mark.parametrize("language", ["en", "es", "pt_BR"])
def test_preferences_fit_the_1280_window_with_rows_as_the_data_tab_control(qtbot, real_font, language: str) -> None:
    # dono 16/12 (as 4): com as 5 Linhas da 1.5.4 em lista a aba Geral passava da janela de 1280x800 (Go 758 px); Linhas
    # vira o controle da aba Dados (rotulo e lista numa linha, a mesma lista, largura e altura) e as duas abas cabem na
    # area de 1264x761 com 20 px em volta, sem barra de rolagem; o espacamento nao diminui. Na fonte e no estilo do exe
    font = QApplication.font()
    font.setPointSizeF(10.5)
    QApplication.setFont(font)
    QApplication.setStyle("windows11")
    i18n.set_language(language)
    try:
        win = MainWindow()
        qtbot.addWidget(win)
        win.show()
        win.stack.setCurrentWidget(win.tabs)
        win.tabs.setCurrentWidget(win.data_page)
        general = {"theme": "system", "language": language, "scope": "all", "rows": 500, "show_null": False, "default_dir": ""}
        box = Preferences(general, win.terms_defaults(), False, win)
        qtbot.addWidget(box)
        box.show()
        bars = []
        for tab in (1, 0):
            box.tabs.setCurrentIndex(tab)
            QApplication.processEvents()
            bars += [bar for bar in box.findChildren(QScrollBar) if bar.isVisible()]
        assert (box.width() <= 1264 - 2 * MARGIN, box.height() <= 761 - 2 * MARGIN, bars) == (True, True, []), box.size()
        rows, data = box.rows, win.limit_combo
        pair = [(combo.parentWidget().findChild(QLabel), combo) for combo in (rows, data)]
        line = [(combo.x() - label.geometry().right(), abs(label.geometry().center().y() - combo.geometry().center().y()) <= 1) for label, combo in pair]
        items = [[(combo.itemText(i), combo.itemData(i)) for i in range(combo.count())] for combo in (rows, data)]
        assert (type(rows), rows.size(), line[0], items[0], rows.currentData()) == (type(data), data.size(), line[1], items[1], 500)  # o mesmo controle da aba Dados (17/12: RowsCombo nos dois)
        assert box.general()["rows"] == 500
    finally:
        i18n.set_language("en")


@pytest.mark.parametrize(("language", "texts"), [("en", ("2 of 3 visible", "1 of 3 visible", "3 of 3 visible")),
                                                 ("es", ("2 de 3 visibles", "1 de 3 visibles", "3 de 3 visibles")),
                                                 ("pt_BR", ("2 de 3 visíveis", "1 de 3 visíveis", "3 de 3 visíveis"))])
def test_columns_dialog_counts_the_visible_columns(qtbot, language: str, texts) -> None:
    # decisao 4 (01/12): "N de M visiveis" como Go, Tauri e Zig, na linha da busca a direita (como o Go); muda a cada
    # caixa marcada e com Mostrar todas
    i18n.set_language(language)
    try:
        dialog = ColumnsDialog("t", ["a", "b", "c"], {"b"})
        qtbot.addWidget(dialog)
        dialog.show()
        QApplication.processEvents()
        shown = [dialog.count.text()]
        dialog.list.item(0).setCheckState(Qt.CheckState.Unchecked)
        shown.append(dialog.count.text())
        dialog.set_all(True)
        shown.append(dialog.count.text())
        assert tuple(shown) == texts
        count, search = dialog.count.geometry(), dialog.search.geometry()
        assert abs(count.center().y() - search.center().y()) <= 2 and count.left() > search.right()
    finally:
        i18n.set_language("en")


@pytest.mark.parametrize(("language", "texts"), [("en", ("Yes", "No")), ("es", ("Sí", "No")), ("pt_BR", ("Sim", "Não"))])
@pytest.mark.parametrize("key", ["enter", "esc", "x"])
def test_overwrite_question_has_the_apps_yes_no_with_no_as_default(qtbot, language: str, texts, key: str) -> None:
    # PY-D2 e decisoes 12 e 13 (01/12): titulo Exportar; Sim/Nao do catalogo, os dois medidos com os 6 textos dos 3
    # idiomas; Nao e o padrao (Enter) e e o que o Esc e o X fazem
    i18n.set_language(language)
    try:
        win = MainWindow()
        qtbot.addWidget(win)
        box = win.overwrite_box(2)
        yes, no = box.button(QMessageBox.StandardButton.Yes), box.button(QMessageBox.StandardButton.No)
        assert (box.windowTitle(), box.icon(), yes.text(), no.text()) == (i18n.tr("export.title"), QMessageBox.Icon.NoIcon, *texts)  # 1.5.3: sem o "?"
        assert (box.defaultButton(), box.escapeButton(), box.layout().verticalSpacing()) == (no, no, 7)  # 2 x 7 = 14 px ate os botoes
        probe = QPushButton()
        for text in ("Yes", "No", "Sí", "Sim", "Não"):
            probe.setText(text)
            assert yes.width() >= probe.sizeHint().width() and yes.size() == no.size()
        box.deleteLater()

        def answer() -> None:
            shown = QApplication.activeModalWidget()
            if key == "x":
                shown.close()
            else:
                QTest.keyClick(shown, Qt.Key.Key_Return if key == "enter" else Qt.Key.Key_Escape)

        QTimer.singleShot(0, answer)
        assert win.ask_overwrite_many(2) is False
    finally:
        i18n.set_language("en")
