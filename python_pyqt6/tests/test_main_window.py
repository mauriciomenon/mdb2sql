import re
import sys
from pathlib import Path
from unittest.mock import Mock

import pytest
from PyQt6.QtCore import QMargins, QSettings, QSize, Qt
from PyQt6.QtGui import QColor, QGuiApplication, QStandardItemModel, QTextCursor
from PyQt6.QtWidgets import QAbstractButton, QApplication, QFileDialog, QLabel, QProgressDialog, QStyle, QStyleOptionMenuItem, QTableView, QTreeWidgetItem, QWidget

from ui import theme
from ui.dialogs import COLUMN_CELL_GAP, COLUMN_CELL_MIN, ColumnsDialog, grid_columns, tr
from ui.main_window import MainWindow


def _select_table(qtbot, win: MainWindow, name: str) -> None:
    win.table_list.setCurrentItem(win.table_list.findItems(name, Qt.MatchFlag.MatchExactly)[0])
    qtbot.waitUntil(lambda: win.loaded_table is not None and win.loaded_table[0] == name, timeout=30000)


def _column(win: MainWindow, column: int) -> list[str]:
    proxy = win.data_proxy
    return [proxy.index(row, column).data() for row in range(proxy.rowCount())]


def test_starts_empty(qtbot) -> None:
    win = MainWindow()
    qtbot.addWidget(win)

    assert win.stack.currentWidget() is win.empty_label
    assert win.windowTitle() == "mdb2sql 1.5.11 - Python"
    assert win.empty_label.text() == "No database loaded" and win.status_label.text() == ""
    assert win.progress.isHidden()
    assert not win.templates_action.isEnabled()  # Exibir > Modelos... so com um banco aberto, como nas outras 3


def test_with_no_database_the_enabled_items_are_those_of_tauri(qtbot) -> None:
    # sem banco, com o campo do caminho e o Log vazios: valem os mesmos itens de menu e botoes da barra de cima do
    # Tauri (commands.svelte.js, TopBar.svelte); "Menu > item", com os submenus habilitados abertos
    win = MainWindow()
    qtbot.addWidget(win)

    def enabled(menu, prefix: str = "") -> list[str]:
        items = []
        for action in menu.actions():
            if action.isEnabled() and not action.isSeparator():
                text = prefix + action.text().split("\t")[0].replace("&", "")
                items += [text, *(enabled(action.menu(), text + " > ") if action.menu() else [])]
        return items

    assert enabled(win.menuBar()) == [
        "File", "File > Open...", "File > Reopen", "File > Exit", "Edit", "View", "View > Data", "View > Schema",
        "View > SQL", "View > Advanced Search", "View > Rows", "View > Rows > 50", "View > Rows > 100", "View > Rows > 500",
        "View > Rows > 1000", "View > Rows > Fit to window", "View > Search in", "View > Search in > Current table", "View > Search in > All tables",
        "View > Log", "Settings", "Settings > Theme", "Settings > Theme > System", "Settings > Theme > Light",
        "Settings > Theme > Dark", "Settings > Language", "Settings > Language > English",
        "Settings > Language > Português (Brasil)", "Settings > Language > Español", "Settings > Default search scope",
        "Settings > Default search scope > Current table", "Settings > Default search scope > All tables",
        "Settings > Term matching", "Settings > Term matching > Exact", "Settings > Term matching > Contains",
        "Settings > Show NULL", "Settings > Preferences...", "Help", "Help > About mdb2sql"]
    assert win.open_button.isEnabled() and not win.export_button.isEnabled()


def test_window_has_app_icon_without_main(qtbot) -> None:
    # a janela aberta sem main.py (testes, codigo) tambem leva o icone: .ico com varios tamanhos, lido pelo Qt
    win = MainWindow()
    qtbot.addWidget(win)
    assert 16 in {size.width() for size in win.windowIcon().availableSizes()}


def test_missing_database_reports_error(qtbot, tmp_path: Path) -> None:
    win = MainWindow()
    qtbot.addWidget(win)
    win.open_database(tmp_path / "nope.duckdb")

    assert win.status_label.text() == f"File not found: {tmp_path / 'nope.duckdb'}"
    assert win.current_db_path is None
    win.open_database(tmp_path)  # uma pasta (o Go dava o texto do sistema, GetFileAttributesEx)
    assert win.status_label.text() == f"File not found: {tmp_path}" and win.current_db_path is None


@pytest.mark.parametrize(("language", "prefix"), [("en", "Could not open the file: "),
                                                  ("es", "No se pudo abrir el archivo: "),
                                                  ("pt_BR", "Não foi possível abrir o arquivo: ")])
def test_open_errors_have_the_prefix_of_the_four_versions(qtbot, tmp_path: Path, language: str, prefix: str) -> None:
    # decisao 6 (01/12): um prefixo so nas 4 ao abrir ("Nao foi possivel abrir o arquivo: {motor}"), no lugar de
    # "Erro:"; tipo nao suportado e arquivo que nao e banco
    from shared import i18n

    i18n.set_language(language)
    try:
        win = MainWindow()
        qtbot.addWidget(win)
        (tmp_path / "notes.txt").write_text("x", encoding="utf-8")
        (tmp_path / "broken.duckdb").write_bytes(b"not a database at all")
        for name in ("notes.txt", "broken.duckdb"):
            win.open_database(tmp_path / name)  # Abrir... desabilitado ate o erro chegar
            qtbot.waitUntil(lambda: win.open_action.isEnabled(), timeout=30000)
            assert win.status_label.property("alert") == "error"
            assert win.status_label.text().startswith(prefix), win.status_label.text()
        assert win.log_view.toPlainText().count(prefix) == 2
        assert prefix + i18n.tr("error.extension", suffix=".txt") in win.log_view.toPlainText()
    finally:
        i18n.set_language("en")


def test_open_lists_tables_and_loads_first(window: MainWindow) -> None:
    names = window.table_names()

    assert names == ["empty_table", "people"]
    # lista de tabelas com a contagem de linhas ao lado (igual nas 4 versoes): Tabela | Linhas, numero a direita
    header = window.table_list.headerItem()
    assert [header.text(0), header.text(1)] == ["Table", "Rows"]
    assert [window.table_list.topLevelItem(i).text(1) for i in range(2)] == ["0", "3"]
    assert window.table_list.topLevelItem(1).textAlignment(1) & Qt.AlignmentFlag.AlignRight
    # listras na lista de tabelas e na de "Todas as tabelas", como a grade e as outras 3 (revisao 07/12)
    assert all(w.alternatingRowColors() for w in (window.table_list, window.found_list, window.terms_found))
    assert window.status_label.text() == "Loaded: people.duckdb (2 tables)"
    assert window.reader_label.text() == "Opened via DuckDB"  # fixo a direita da barra de baixo
    assert window.windowTitle() == "people.duckdb - mdb2sql 1.5.11 - Python"
    assert window.stack.currentWidget() is window.tabs
    # tabela vazia ainda mostra as colunas do schema
    assert window.info_label.text() == "empty_table: showing 0 of 0 rows"
    assert window.data_table.empty_text == "This table has no rows."
    assert window.table_model.columns == ["code", "label"]
    assert window.progress.isHidden()


def test_table_list_shows_name_and_count_without_scrolling(qtbot, tmp_path: Path) -> None:
    # nomes como os do DB4 e contagem de milhares: o painel abre com as duas colunas inteiras (a coluna Linhas
    # nao fica cortada atras de uma rolagem horizontal)
    import duckdb

    db_file = tmp_path / "db4like.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        for name in ("RANGER_SOACCU", "RANGER_SOANLG", "RANGER_SOM_AIN_DAY", "RANGER_SOSTAT"):
            conn.execute(f"CREATE TABLE {name} AS SELECT i FROM range(4460) r(i)")
    win = MainWindow()
    qtbot.addWidget(win)
    win.resize(1280, 800)
    win.show()
    win.open_database(db_file)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    tree = win.table_list
    qtbot.waitUntil(lambda: tree.horizontalScrollBar().maximum() == 0, timeout=3000)
    assert tree.topLevelItem(0).text(1) == "4,460"
    assert tree.columnWidth(1) >= tree.sizeHintForColumn(1)
    assert tree.columnWidth(0) >= tree.sizeHintForColumn(0)


def test_open_shows_the_list_and_the_first_table_before_the_row_counts(qtbot, people_db: Path, monkeypatch) -> None:
    # abrir nao espera as contagens (aqui um contador lento, como as 287 tabelas do DB3): a lista e a 1a tabela
    # aparecem, e a coluna Linhas se preenche depois
    import threading

    from backend.db_manager import DBManager

    count, counted = DBManager.table_counts, threading.Event()
    monkeypatch.setattr(DBManager, "table_counts", lambda self, *stop: counted.wait(30) and count(self, *stop))
    win = MainWindow()
    qtbot.addWidget(win)
    try:
        # 1.5.2 (dono, foto 05/12): o filtro diz quantas tabelas o arquivo tem, como nas outras 3 (era "Filter
        # tables"), e o painel nao tem o titulo "Tables" em cima do filtro
        assert win.table_filter.placeholderText() == win.table_filter.accessibleName() == "Filter 0 tables"
        assert win.tables_dock.titleBarWidget() is not None and win.tables_dock.titleBarWidget().maximumHeight() == 0
        win.open_database(people_db)
        qtbot.waitUntil(lambda: win.loaded_table is not None, timeout=10000)
        assert win.table_filter.placeholderText() == win.table_filter.accessibleName() == "Filter 2 tables"
        assert win.table_names() == ["empty_table", "people"]
        assert [win.table_list.topLevelItem(i).text(1) for i in range(2)] == ["", ""]
        assert win.info_label.text() == "empty_table: showing 0 of 0 rows" and win.table_model.columns == ["code", "label"]
    finally:
        counted.set()
    qtbot.waitUntil(lambda: win._busy == 0, timeout=10000)
    assert [win.table_list.topLevelItem(i).text(1) for i in range(2)] == ["0", "3"]


def test_closing_or_opening_another_file_stops_the_row_counts(qtbot, people_db: Path, tmp_path: Path, monkeypatch) -> None:
    # a contagem em segundo plano e do arquivo aberto: abrir outro ou fechar a para, e o que ela devolver nao entra
    import time

    import duckdb

    from backend.db_manager import DBManager

    count, stopped = DBManager.table_counts, []

    def slow(self, stop=lambda: False):  # people.duckdb conta ate o app mandar parar; o outro arquivo, na hora
        if Path(self.current_db).name != people_db.name:
            return count(self, stop)
        deadline = time.monotonic() + 30
        while not stop() and time.monotonic() < deadline:
            time.sleep(0.01)
        stopped.append(stop())
        return {"empty_table": 7, "people": 7, "t": 7}

    monkeypatch.setattr(DBManager, "table_counts", slow)
    other = tmp_path / "other.duckdb"
    with duckdb.connect(str(other)) as conn:
        conn.execute("CREATE TABLE t AS SELECT 1 AS x")
    win = MainWindow()
    qtbot.addWidget(win)
    win.open_database(people_db)
    qtbot.waitUntil(lambda: win.loaded_table is not None, timeout=10000)
    win.open_database(other)
    qtbot.waitUntil(lambda: win.current_db_path == other and win._busy == 0, timeout=10000)
    assert stopped == [True]
    assert win.table_counts == {"t": 1} and win.table_list.topLevelItem(0).text(1) == "1"

    win.open_database(people_db)
    qtbot.waitUntil(lambda: win.current_db_path == people_db and win.loaded_table is not None, timeout=10000)
    win.release_database()  # Arquivo > Fechar
    qtbot.waitUntil(lambda: win._busy == 0, timeout=10000)
    assert stopped == [True, True] and win.table_list.topLevelItemCount() == 0


def test_schema_shows_the_primary_key_only_in_a_table_with_one(window: MainWindow) -> None:
    model = window.schema_model
    keyed = [{"column_name": "x", "column_type": "INTEGER", "null": "NO", "key": 1}, {"column_name": "y", "column_type": "TEXT", "null": "YES", "key": None}]
    window.set_show_null(True)  # a coluna fora da chave fica vazia: nao e um NULL do banco
    for schema, title, cells in ((keyed, "Primary key", ["1", ""]), ([{k: v for k, v in c.items() if k != "key"} for c in keyed], "Nullable", ["No", "Yes"])):
        window.loaded_schema = schema
        window._show_schema()
        last = model.columnCount() - 1
        assert model.headerData(last, Qt.Orientation.Horizontal) == title and [model.index(r, last).data() for r in range(2)] == cells


def test_select_sort_search_and_copy(qtbot, window: MainWindow) -> None:
    _select_table(qtbot, window, "people")
    assert window.info_label.text() == "people: rows 1 to 3 of 3"
    assert _column(window, 0) == ["1", "2", "10"]
    assert window.schema_model.rowCount() == 3
    # Schema: titulos e nulidade traduzidos (nao as chaves nem o YES/NO do backend), igual nas 4 versoes
    schema = window.schema_model
    assert [schema.headerData(c, Qt.Orientation.Horizontal) for c in range(3)] == ["Column", "Type", "Nullable"]
    assert [schema.index(r, 2).data() for r in range(3)] == ["No", "Yes", "Yes"]
    # 6 px a mais de cada lado do texto, nas celulas e no cabecalho do Schema (as outras grades nao mudam)
    from PyQt6.QtWidgets import QStyle

    def margins(view):
        return [view.style().pixelMetric(m, None, view) for m in (QStyle.PixelMetric.PM_FocusFrameHMargin,
                                                                  QStyle.PixelMetric.PM_HeaderMargin)]
    grid, header = margins(window.data_table), margins(window.schema_table)
    # item 20 (07/12): o cabecalho anda pelo padding do QSS, nao pelo PM_HeaderMargin (que so alargava a secao)
    assert [b - a for a, b in zip(grid, header)] == [6, 0]

    # numeros ordenam como numeros (10 > 2), nao como texto
    window.data_table.sortByColumn(0, Qt.SortOrder.DescendingOrder)
    assert _column(window, 0) == ["10", "2", "1"]

    window.search_edit.setText("CARLA")
    # 300 ms depois da ultima tecla a consulta sai na hora: sem os 150 ms da navegacao pela lista (eram ~470 ms)
    request = window._table_request
    window.search_timer.timeout.emit()
    assert window._table_request == request + 1 and not window.table_load_timer.isActive()
    qtbot.waitUntil(lambda: window.data_proxy.rowCount() == 1, timeout=5000)
    assert _column(window, 1) == ["carla"]
    assert window.info_label.text() == "people: row 1 of 1 found"
    assert window.data_table.empty_text == "No row matches."  # so aparece com a grade vazia

    window.data_table.selectAll()
    window.copy_selection()
    assert QApplication.clipboard().text() == "10\tcarla\t7.25"
    theme.apply(False)  # o QSS do app, como no main.py; o 1o titulo do Schema ("Column") numa grade comum igual
    plain, model, schema_head = QTableView(), QStandardItemModel(0, 1), window.schema_table.horizontalHeader()
    model.setHorizontalHeaderLabels(["Column"])
    plain.setModel(model)
    qtbot.addWidget(plain)
    plain.setFont(window.schema_table.font())
    plain.setSortingEnabled(True)
    plain.horizontalHeader().setDefaultAlignment(schema_head.defaultAlignment())
    plain.show()

    def title(head):  # nos pixels, onde o texto do 1o titulo comeca; e a largura pedida pela secao
        image, size = head.grab().toImage(), head.sectionSize(0)
        back = image.pixelColor(size - 3, 3).lightness()
        return next(x for x in range(size - 2) for y in range(2, head.height() - 3)
                    if abs(image.pixelColor(x, y).lightness() - back) > 60), head.sectionSizeHint(0)
    (at, hint), (plain_at, plain_hint) = title(schema_head), title(plain.horizontalHeader())
    assert (at - plain_at, hint - plain_hint) == (6, 12)  # o titulo 6 px depois; a secao 6 px maior de cada lado

    # PR 32: copiar na aba Schema nao copiava nada (a pagina era uma caixa em volta da grade; hoje e a grade)
    window.tabs.setCurrentWidget(window.schema_table)
    first = window.schema_table.model().index(0, 0)
    window.schema_table.setCurrentIndex(first)
    QApplication.clipboard().setText("")
    window.copy_selection()
    assert QApplication.clipboard().text() == str(first.data())


def test_top_bar_path_open_and_drop(qtbot, window: MainWindow, people_db: Path, tmp_path: Path) -> None:
    # linha de cima igual nas 4 versoes: caminho do arquivo aberto, Abrir... / Exportar... (BRIEF 14)
    from PyQt6.QtCore import QMimeData, QPointF, QUrl
    from PyQt6.QtGui import QDropEvent

    assert window.path_edit.text() == str(people_db)
    assert window.findChild(type(window.path_edit)) is window.path_edit
    # caminho maior que o campo, sem foco: mostra o fim (o nome do arquivo), com "..." no comeco
    window.path_edit.resize(200, window.path_edit.height())
    shown = window.path_edit.shown_text()
    assert shown.startswith("…") and str(people_db).endswith(shown[1:]) and len(shown) > 5
    # o desenho sem foco passa pelo caminho que corta o comeco (e nao pelo do QLineEdit): pinta sem erro
    painted = []
    original = type(window.path_edit).paintEvent

    def spy(edit, event):
        painted.append(not edit.hasFocus() and edit.fontMetrics().horizontalAdvance(edit.text()) > 150)
        original(edit, event)

    from unittest import mock

    with mock.patch.object(type(window.path_edit), "paintEvent", spy):
        window.path_edit.grab()
    assert painted and painted[-1]

    # caminho digitado + Enter abre; caminho que nao existe: erro e o aberto continua
    import duckdb

    other = tmp_path / "other.duckdb"
    with duckdb.connect(str(other)) as conn:
        conn.execute("CREATE TABLE b AS SELECT 1 AS x")
    window.path_edit.setText(str(tmp_path / "missing.duckdb"))
    window.path_edit.returnPressed.emit()
    assert window.current_db_path == people_db
    assert window.status_label.text() == f"File not found: {tmp_path / 'missing.duckdb'}"
    window.path_edit.setText(f'"{other}"')  # aspas do "Copiar como caminho" do Windows
    window.open_typed_action.trigger()  # Arquivo > Abrir o caminho digitado
    qtbot.waitUntil(lambda: window.current_db_path == other and window._busy == 0, timeout=30000)

    # arquivo arrastado para a janela ou para um campo de texto dela abre como o Abrir
    # !T: QApplication.sendEvent does not deliver a Drop outside a real drag: the handlers are called directly
    for target in (window, window.search_edit):
        data = QMimeData()
        data.setUrls([QUrl.fromLocalFile(str(people_db if target is window else other))])
        drop = QDropEvent(QPointF(5, 5), Qt.DropAction.CopyAction, data, Qt.MouseButton.LeftButton,
                          Qt.KeyboardModifier.NoModifier)
        drop.ignore()
        if target is window:
            window.dropEvent(drop)
        else:
            assert window.eventFilter(target, drop)  # tratado pela janela, nao vira texto do campo
        assert drop.isAccepted()
        expected = people_db if target is window else other
        qtbot.waitUntil(lambda: window.current_db_path == expected and window._busy == 0, timeout=30000)
    assert window.search_edit.text() == ""  # o arquivo nao virou texto da pesquisa


def test_open_button_and_empty_enter_ask_for_the_file(window: MainWindow, people_db: Path, monkeypatch) -> None:
    # BRIEF 14: Abrir... = a caixa de escolher arquivo (Ctrl+O); Procurar... saiu; relativo nunca abre
    asked = []
    monkeypatch.setattr(QFileDialog, "getOpenFileName", lambda *a: asked.append(a) or ("", ""))
    top = [b.text() for b in window.top_bar.findChildren(QAbstractButton) if b.isVisible()]
    assert top == ["Open...", "Export..."] and window.open_button.toolTip().endswith("(Ctrl+O)")
    window.open_button.click()
    window.path_edit.setText("  ")
    window.path_edit.returnPressed.emit()
    assert len(asked) == 2 and window.current_db_path == people_db
    for typed in ("data", "people.duckdb"):  # nem a pasta do exe nem a de trabalho resolvem um caminho relativo
        window.path_edit.setText(typed)
        window.path_edit.returnPressed.emit()
        assert window.status_label.text() == f"File not found: {typed}"
        assert window.log_view.toPlainText().splitlines()[-1].endswith(f"File not found: {typed}")
    assert len(asked) == 2 and window.current_db_path == people_db
    window.release_database()
    window.reload_action.trigger()  # F5 sem banco aberto: a caixa, nunca um banco padrao
    assert len(asked) == 3 and window.current_db_path is None


def test_narrow_window_wraps_the_data_bar_and_the_search_stretches(qtbot, window: MainWindow) -> None:
    # janela estreita (720 px) igual ao Go: a barra quebra a linha, nada cortado nem num menu "»"; o campo de busca
    # estica sem maximo (eram 420 px)
    from PyQt6.QtWidgets import QToolBar

    def inside(widget) -> bool:
        right = widget.mapTo(window.data_page, widget.rect().topRight()).x()
        return widget.isVisible() and 0 <= widget.mapTo(window.data_page, widget.rect().topLeft()).x() and \
            right < window.data_page.width()

    window.resize(1600, 800)
    qtbot.waitUntil(lambda: window.search_edit.width() > 420, timeout=3000)
    assert window.search_edit.maximumWidth() > 10_000
    window.resize(720, 800)
    qtbot.waitUntil(lambda: window.width() == 720, timeout=3000)
    QApplication.processEvents()
    for widget in (window.search_edit, window.columns_button, *window.scope_buttons):
        assert inside(widget), widget
    assert window.search_edit.width() >= 160
    # quebra a linha exatamente quando a barra inteira nao cabe na largura da aba Data
    spacing = 6
    needed = (window.search_edit.minimumWidth() + window.scope_buttons[0].parentWidget().sizeHint().width()
              + window.limit_combo.parentWidget().sizeHint().width() + window.columns_button.sizeHint().width()
              + 3 * spacing + 12)
    wrapped = window.columns_button.y() > window.search_edit.geometry().bottom()
    assert wrapped == (needed > window.data_page.width())
    window.resize(1600, 800)  # mais largura: a mesma barra volta para uma linha so
    qtbot.waitUntil(lambda: window.columns_button.y() < window.search_edit.geometry().bottom(), timeout=3000)
    assert needed <= window.data_page.width()
    for toolbar in window.findChildren(QToolBar):  # nada escondido no "»" da barra de cima
        extension = toolbar.findChild(QAbstractButton, "qt_toolbar_ext_button")
        assert extension is None or not extension.isVisible()


def test_data_tab_has_one_line_then_filters_grid_and_table_line(qtbot, real_font, window: MainWindow) -> None:
    # aba Dados igual nas 4 (item 24): busca | Tabela atual | Todas as tabelas | Linhas | Colunas numa linha so
    # (1280 px), a linha dos filtros so com filtro, a grade e a linha da tabela embaixo; nada mais
    _select_table(qtbot, window, "people")
    window.resize(1280, 800)
    QApplication.processEvents()
    line = [window.search_edit, *window.scope_buttons, window.limit_label, window.limit_combo, window.columns_button]
    xs = [w.mapTo(window.data_page, w.rect().topLeft()).x() for w in line]
    # centros a no maximo 2 px um do outro (arredondamento de altura impar; revisao 1.4.1: era < 8)
    centers = [w.mapTo(window.data_page, w.rect().center()).y() for w in line]
    assert xs == sorted(xs) and max(centers) - min(centers) <= 2  # nesta ordem, na mesma linha
    assert window.tabs.cornerWidget(Qt.Corner.TopRightCorner) is None  # Linhas nao fica mais ao lado das abas
    page = window.data_page.layout()
    widgets = [page.itemAt(i).widget() or page.itemAt(i).layout() for i in range(page.count())]
    assert widgets[1:] == [window.filters_bar, window.data_stack, window.info_row]
    # a linha da tabela, as paginas ◀ ▶ (13 h) e, so com marcadas, "So as marcadas"
    # dono 09/12: as setas fixas na ponta direita (nao andam com o texto), a caixa logo antes, como nas outras 3
    assert [window.info_row.itemAt(i).widget() for i in range(5)] == [window.info_label, None, window.only_marked_box,
                                                                     *window.page_buttons]
    assert window.info_row.itemAt(1).spacerItem() is not None and window.info_row.stretch(0) > window.info_row.stretch(1)
    # o texto ocupa so a largura dele (e ainda quebra a linha na janela estreita)
    window.info_label.setText("people: rows 1 to 3 of 3")
    assert window.info_label.wordWrap() and window.info_label.maximumWidth() == (
        window.info_label.fontMetrics().horizontalAdvance("people: rows 1 to 3 of 3") + 0 + 6 + 4)  # 1.5.3: 0 a esquerda (na borda da grade)
    # botoes com aparencia de texto (as setas do Log, Cancelar da abertura): sem caixa no tema do app; os do Log, com caixa
    assert "QToolButton[autoRaise=\"true\"] { background: transparent; border: none;" in theme.SHEET.replace("{{", "{")
    assert all(getattr(window, n).autoRaise() for n in ("log_toggle", "log_collapse", "open_cancel"))
    assert not window.log_copy_button.autoRaise() and not window.log_clear_button.autoRaise()
    assert window.filters_bar.isHidden()
    _reloaded(qtbot, window, lambda: window.add_filter("name", "Ana"))
    assert not window.filters_bar.isHidden()
    assert window.info_label.text() == "people: row 1 of 1 found"


def test_long_bottom_bar_message_stays_on_one_line_cut_with_an_ellipsis(qtbot, real_font, window: MainWindow) -> None:
    # decisao 7 (01/12, igual nas 4; REGRA_VISUAL:47): a barra fica em UMA linha; a mensagem longa (caminho sem
    # espacos, erro) e cortada no fim com "…" e o texto inteiro fica na dica e no Log; Copiar e os testes leem o texto
    # como ele e (ate 1.4.0 a mensagem quebrava a linha e a barra crescia)
    long = r"1 linha exportada para C:\Users\x\Downloads\Temp\mdb2sql_pendencias_2026-11-24\padrao\export\found.csv"
    window.resize(720, 800)
    qtbot.waitUntil(lambda: window.width() == 720, timeout=3000)
    window._set_message(window.status_label, "Loaded: people.duckdb (2 tables)")
    QApplication.processEvents()
    one_line = window.status_label.height()
    label = window.status_label
    for text, error in ((long, False), (f"Could not open the file: {long}", True)):
        window._set_message(label, text, error=error)
        QApplication.processEvents()
        assert label.text() == text and label.toolTip() == text and text in window.log_view.toPlainText()
        assert label.height() == one_line
        shown = label.shown_text()
        assert shown.endswith("…") and text.startswith(shown[:-1])
        assert label.fontMetrics().horizontalAdvance(shown) <= label.contentsRect().width()
        if error:  # o texto cortado continua na cor do erro
            image = label.grab().toImage()
            assert window._alert_color("error") in {image.pixelColor(x, y).name() for x in range(image.width())
                                                    for y in range(image.height())}
    window.set_log_visible(True)  # erro lido: a barra volta a mostrar a ultima acao
    window._set_message(window.status_label, "Loaded: people.duckdb (2 tables)")
    qtbot.waitUntil(lambda: window.status_label.height() == one_line, timeout=3000)
    assert label.shown_text() == "Loaded: people.duckdb (2 tables)"


def test_flow_layout_wraps_and_gives_the_spare_width_to_the_search(qtbot) -> None:
    from PyQt6.QtWidgets import QLineEdit, QPushButton, QSizePolicy

    from ui.widgets import FlowLayout

    host = QWidget()
    qtbot.addWidget(host)
    layout = FlowLayout(host)
    search = QLineEdit()
    search.setMinimumWidth(160)
    search.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
    buttons = [QPushButton(text) for text in ("one", "two")]
    for button in buttons:
        button.setFixedWidth(100)
    for widget in (search, *buttons):
        layout.addWidget(widget)
    host.show()
    host.resize(600, 200)
    QApplication.processEvents()
    assert search.width() == 600 - 200 - 2 * layout.spacing() and buttons[0].y() < search.geometry().bottom()  # 1 linha
    host.resize(250, 200)  # 160 + 6 + 100 nao cabe
    QApplication.processEvents()
    assert search.width() == 250 and buttons[0].y() > search.geometry().bottom()  # quebrou: o campo fica sozinho
    assert buttons[1].x() > buttons[0].x() and buttons[1].y() == buttons[0].y()
    assert layout.heightForWidth(250) > layout.heightForWidth(600)


def test_table_filter_hides_non_matching(qtbot, window: MainWindow) -> None:
    # filtro da lista e pesquisa da aba Data: 300 ms depois da ultima tecla, igual nas 4 versoes
    assert window.table_filter_timer.interval() == window.search_timer.interval() == 300
    window.table_filter.setText("peo")
    assert not window.table_list.topLevelItem(0).isHidden() and window.table_filter_timer.isActive()  # ainda esperando

    qtbot.waitUntil(lambda: window.table_list.topLevelItem(0).isHidden(), timeout=2000)
    hidden = {window.table_list.topLevelItem(i).text(0): window.table_list.topLevelItem(i).isHidden() for i in range(2)}
    assert hidden == {"empty_table": True, "people": False}
    window.table_filter.setText("TABLE Émpty")  # todas as palavras, qualquer ordem, sem caixa nem acento
    qtbot.waitUntil(lambda: [window.table_list.topLevelItem(i).isHidden() for i in range(2)] == [False, True], timeout=2000)


def test_enter_applies_the_filter_and_the_search_at_once(qtbot, window: MainWindow) -> None:
    # Enter nao espera os 300 ms (igual nas 4 versoes): filtro da lista e pesquisa da aba Data
    from PyQt6.QtTest import QTest

    window.table_filter.setText("peo")
    QTest.keyClick(window.table_filter, Qt.Key.Key_Return)
    assert window.table_list.topLevelItem(0).isHidden() and not window.table_filter_timer.isActive()

    _select_table(qtbot, window, "people")
    request = window._table_request
    window.search_edit.setText("carla")
    QTest.keyClick(window.search_edit, Qt.Key.Key_Return)
    assert window._table_request == request + 1 and not window.search_timer.isActive()
    qtbot.waitUntil(lambda: window.data_proxy.rowCount() == 1 and window._busy == 0, timeout=5000)


def test_row_limit_reloads_table(qtbot, window: MainWindow) -> None:
    _select_table(qtbot, window, "people")
    request = window._table_request
    window.limit_combo.setCurrentIndex(window.limit_combo.findData(500))
    qtbot.waitUntil(lambda: window._table_request > request and window._busy == 0, timeout=30000)

    assert window.info_label.text() == "people: rows 1 to 3 of 3"


def _menu(win: MainWindow, title: str):
    return next(a.menu() for a in win.menuBar().actions() if a.text() == title)


def test_decimal_without_scale_shows_as_integer(qtbot, tmp_path: Path) -> None:
    import duckdb

    db_file = tmp_path / "dec.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        conn.execute("CREATE TABLE t AS SELECT 1::DECIMAL(10,0) AS rtuno, 2.50::DECIMAL(10,2) AS v")
    win = MainWindow()
    qtbot.addWidget(win)
    win.open_database(db_file)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)

    assert _column(win, 0) == ["1"] and _column(win, 1) == ["2.50"]
    assert win.table_model.numeric == [True, True]


def _tree(menu) -> list:
    """Itens de um menu: '-' (separador), 'texto Atalho' ou ('submenu', [itens]); sem os & dos atalhos de letra."""
    items: list = []
    for action in menu.actions():
        text = action.text().replace("&", "")
        if action.isSeparator():
            items.append("-")
        elif action.menu():
            items.append((text, _tree(action.menu())))
        elif "\t" in text:  # o Qt mostra o que vem depois da tabulacao no lugar do atalho da acao
            items.append(text.replace("\t", " "))
        else:
            items.append(f"{text} {action.shortcut().toString()}".strip())
    return items


def test_menu_tree_is_the_same_in_the_four_versions(window: MainWindow) -> None:
    # secao 4 do brief 27-33: todo botao tem menu; arvore igual nas 4 versoes, nesta ordem
    titles = [a.text() for a in window.menuBar().actions()]
    assert titles == ["&File", "&Edit", "&View", "&Settings", "&Help"]
    schema = ["CSV...", "Excel (.xlsx)..."]
    formats = [*schema, "SQLite (.sqlite)...", "DuckDB (.duckdb)..."]
    export = [("Current table", formats), ("Marked rows", formats), ("Current table schema", schema),
              ("Database schema", schema), "All tables to CSV (one file per table)...", ("SQL result", formats),
              "All-tables search result (Excel)...",
              ("Advanced Search report", ["Excel (.xlsx)...", "CSV...", "SQLite (.sqlite)...", "DuckDB (.duckdb)..."]), "-",
              ("Whole database", ["Excel (.xlsx)...", "SQLite (.sqlite)...", "DuckDB (.duckdb)..."])]  # 5 versoes, dono 31/12
    assert _tree(_menu(window, "&File")) == [
        "Open... Ctrl+O", "Open the typed path", "Reopen F5", "-", "Save Ctrl+S", "Save as... Ctrl+Shift+S",
        ("Export", export), "-", "Close Ctrl+W", "-", "Exit Ctrl+Q"]
    assert _tree(window.export_menu) == export  # o botao Exportar... abre o mesmo menu
    assert _tree(_menu(window, "&Edit")) == [
        "Copy value Ctrl+C", "Copy row", "Copy row with header", "Copy the whole log", "-",
        "Search Ctrl+F", "Filter by this value", "Clear filters", "-", "Mark or unmark row Space", "Unmark all rows"]
    assert _tree(_menu(window, "&View")) == [
        "Data", "Schema", "SQL", "Advanced Search", "-", ("Rows", ["50", "100", "500", "1000", "Fit to window"]),
        "Columns", ("Search in", ["Current table", "All tables"]), "Only marked rows", "Go to the table list",
        "Favorite or unfavorite table Ctrl+D", "-", "Run SQL Ctrl+Enter", "Templates...", "Search terms Enter", "-", "Log"]
    assert _tree(_menu(window, "&Settings")) == [
        ("Theme", ["System", "Light", "Dark"]), ("Language", ["English", "Português (Brasil)", "Español"]),
        ("Default search scope", ["Current table", "All tables"]), ("Term matching", ["Exact", "Contains"]),
        "Show NULL", "-", "Preferences..."]
    assert _tree(_menu(window, "&Help")) == ["About mdb2sql"]
    # sai o "Painel de tabelas" (Ctrl+B) e o X do painel: ele nao fecha
    from PyQt6.QtWidgets import QDockWidget

    assert window.tables_dock.features() == QDockWidget.DockWidgetFeature.NoDockWidgetFeatures
    assert window.export_button.isEnabled()
    # dono 10/12, menus do Tauri: itens de 29 px (a linha + 2 x 4 + a borda); seta (▸) apagada, bolinha e visto no traco fino
    theme.apply(False)
    menu, option, painter, pe = _menu(window, "&Settings"), QStyleOptionMenuItem(), Mock(), QStyle.PrimitiveElement
    menu.setStyle(window.menu_style)  # !T: as in main.py, the sheet comes before the menu's own style
    assert window.export_menu.testAttribute(Qt.WidgetAttribute.WA_SetStyle)  # todos os menus da janela, nao so a barra
    assert menu.actionGeometry(menu.actions()[0]).height() == menu.fontMetrics().height() + 10
    for element, check, mark, color in ((pe.PE_IndicatorArrowRight, 0, "▸", "muted"), (pe.PE_IndicatorMenuCheckMark, 1, "●", "mark"), (pe.PE_IndicatorMenuCheckMark, 2, "✓", "mark")):
        option.checkType = QStyleOptionMenuItem.CheckType(check)
        window.menu_style.drawPrimitive(element, option, painter, menu)
        assert (painter.drawText.call_args.args[2], painter.setPen.call_args.args[0]) == (mark, QColor(theme.COLORS[False][color]))


def test_schema_tab_is_called_schema_in_every_language(window: MainWindow) -> None:
    # 13 c): "Schema" nos 3 idiomas: a aba, Exibir e os dois itens de Exportar; nenhum "Esquema" na tela
    from shared import i18n

    for code, table_schema, db_schema in (("pt_BR", "Schema da tabela atual", "Schema do banco"),
                                          ("es", "Schema de la tabla actual", "Schema de la base de datos"),
                                          ("en", "Current table schema", "Database schema")):
        window.set_language(code)
        assert window.tabs.tabText(1) == "Schema" and window.schema_tab_action.text().replace("&", "") == "Schema"
        assert {table_schema, db_schema} <= {a.text() for a in window.export_menu.actions()}
        assert not [key for key, text in i18n.catalog(code).items() if "squema" in text.lower()]


def test_terms_tab_is_called_advanced_search_in_every_language(window: MainWindow) -> None:
    # 13 d): a aba, Exibir e Exportar > Relatorio; o botao da aba e "Pesquisar" (BRIEF 21)
    for code, tab, report, button in (("pt_BR", "Pesquisa Avançada", "Relatório da Pesquisa Avançada", "Pesquisar"),
                                      ("es", "Búsqueda Avanzada", "Informe de la Búsqueda Avanzada", "Buscar"),
                                      ("en", "Advanced Search", "Advanced Search report", "Search")):
        window.set_language(code)
        assert window.tabs.tabText(3) == tab == window.terms_tab_action.text().replace("&", "")
        assert report in {a.text() for a in window.export_menu.actions()} and window.terms_run_button.text() == button


def test_terms_label_and_background_text(window: MainWindow) -> None:
    # dono 29/12: sem o rotulo "Termos para pesquisa", a linha comeca no Exato | Contem; na caixa vazia, a regra de cada
    # modo com os exemplos (dados iguais nos 3 idiomas) no lugar do placeholder; dono 16/12 14h: so o modo e a regra curta
    # (o "um termo por linha" fica na ajuda), encontra / nao encontra, nunca acha (os textos do Rust)
    window.set_language("pt_BR")
    assert "Termos para pesquisa" not in [label.text() for label in window.terms_page.findChildren(QLabel)]
    assert [rule for rule, _rows in window.terms_hint.blocks()] == ["Exato: a célula inteira é igual ao termo", "Contém: a célula contém o termo"]
    # dono 16/12 ~14h58: 2 exemplos por modo (a linha do numero saiu; a regra dele fica no ?) e o Exato nao acha "ABC"
    assert window.terms_hint.blocks()[0][1][0] == ("ABC-123", "encontra: ABC-123, abc-123", "não encontra: ABC-1234, AB")
    window.set_language("en")
    assert [row[0] for _rule, rows in window.terms_hint.blocks() for row in rows] == ["ABC-123", "ação", "U9A", "ABC", "ação", "U9"]
    # dono 13/12: pesquisa, achou e nao achou em partes iguais, crescem juntas com a janela, 80 px no minimo; a
    # divisoria passa altura de uma para a vizinha e para nos 80 px
    from PyQt6.QtCore import QPoint
    from PyQt6.QtTest import QTest
    window.tabs.setCurrentWidget(window.terms_page)
    boxes = [window.terms_edit, window.terms_results, window.not_found_edit]
    QApplication.processEvents()
    before = [b.height() for b in boxes]
    # dono 13/12: antes de pesquisar a lista e a grade aparecem vazias; dono 17/12: numa moldura so, a borda das caixas de
    # texto, e a linha tenue de 1 px entre elas (as cores, com a folha do tema: test_safeguards), as 4
    assert [(w.isVisible(), w.parent() is window.terms_results) for w in (window.terms_found, window.terms_table)] + [window.terms_results.handleWidth()] == [(True, True)] * 2 + [1]
    # 1.5.3: a lista com 220 px com a linha a direita, a grade colada na linha, como Go, Rust e Zig; o titulo antes de pesquisar
    assert (window.terms_found.width() + 1, window.terms_table.x() - window.terms_found.geometry().right() - 1, window.terms_summary.text()) == (220, 1, "Found (0)")
    # dono 13/12: so a caixa dos termos e de entrada; os nao encontrados vazios sem cursor de texto nem clique, como os encontrados
    nf = window.not_found_edit
    assert (nf.focusPolicy(), nf.textInteractionFlags(), nf.viewport().cursor().shape()) == (Qt.FocusPolicy.NoFocus, Qt.TextInteractionFlag.NoTextInteraction, Qt.CursorShape.ArrowCursor)
    window.resize(window.width(), window.height() + 90)
    QApplication.processEvents()
    grown = [b.height() - h for b, h in zip(boxes, before)]
    line = window.terms_dividers[0]
    QTest.mousePress(line, Qt.MouseButton.LeftButton)
    QTest.mouseMove(line, QPoint(5, 500))  # muito para baixo: o achou para em 80 px
    QTest.mouseRelease(line, Qt.MouseButton.LeftButton, pos=QPoint(5, 500))
    QApplication.processEvents()
    assert (max(before) - min(before) <= 1, min(before) >= 80, max(grown) - min(grown) <= 1, sum(grown) >= 85, window.terms_results.height()) == (True, True, True, True, 80)


def test_advanced_search_layout(real_font, qtbot, window: MainWindow) -> None:
    # BRIEF 22 (mockup v8): "N linhas de entrada" | Nova pesquisa/No resultado Limpar Voltar Pesquisar; linha tenue;
    # Preferencias... | Exportar... Copiar Dados Salvar; linha tenue; nao encontrados e Copiar embaixo a direita.
    # Sem seletores na aba, sem moldura; todos os botoes do mesmo tamanho; em destaque Pesquisar, Salvar e Copiar
    from PyQt6.QtWidgets import QPushButton, QScrollArea, QToolButton

    from ui.widgets import FaintLine

    window.resize(1280, 800)
    window.tabs.setCurrentWidget(window.terms_page)
    window.terms_edit.setPlainText("a\nb\nA\n")
    QApplication.processEvents()
    page = window.terms_page
    assert isinstance(page, QScrollArea)  # a aba rola quando nao cabe

    def pos(widget):
        return widget.mapTo(page, widget.rect().topLeft())

    assert window.terms_count.text() == "3 input lines · Exact · All tables"
    top = [window.terms_count, *window.terms_target_buttons, window.terms_clear_button,
           window.terms_back_button, window.terms_run_button]
    assert [w.text() for w in top[1:]] == ["New search", "In results", "Clear", "Back", "Search"]
    assert [pos(w).x() for w in top] == sorted(pos(w).x() for w in top)
    assert len({w.mapTo(page, w.rect().center()).y() // 8 for w in top}) == 1
    actions = [window.terms_prefs_button, window.terms_export_button, window.terms_copy_rows_button, window.terms_save_button]
    assert [b.text() for b in actions] == ["Preferences...", "Export...", "Copy Data", "Save"]
    assert [pos(w).x() for w in actions] == sorted(pos(w).x() for w in actions)
    order = [window.match_buttons[0], window.terms_edit, window.terms_run_button, window.terms_summary,
             window.terms_table, window.terms_info, window.terms_save_button, window.not_found_title,
             window.not_found_edit, window.not_found_copy]
    assert [pos(w).y() for w in order] == sorted(pos(w).y() for w in order)
    assert pos(window.not_found_copy).x() > pos(window.not_found_edit).x() + window.not_found_edit.width() // 2
    assert [b for b in page.findChildren(QToolButton) if b.isVisible()] == [
        *window.match_buttons, window.terms_help_button, *window.terms_target_buttons]
    assert type(window.terms_summary.parentWidget()) is QWidget  # sem moldura em volta do resultado
    assert len([line for line in page.findChildren(FaintLine) if line.isVisible()]) == 2
    buttons = [b for b in page.findChildren(QPushButton) if b.isVisible()] + [window.open_button, window.export_button]
    assert len(buttons) == 10 and len({(b.width(), b.height()) for b in buttons}) == 1
    assert {b for b in buttons if b.property("main")} == {window.terms_run_button, window.terms_save_button,
                                                         window.not_found_copy}
    assert not any(b.isEnabled() for b in (*actions[1:], window.not_found_copy))  # sem resultado


def test_top_strip_has_the_mockup_v8_positions(real_font, window: MainWindow) -> None:
    # revisao 1.4.1 c, mockup v8 (y a partir do topo da area interna): menu 0-30 e a linha; barra de cima ate 78 com o
    # campo e os botoes de 29 px em y=40; lateral e abas abaixo dela, abas de 33 px em y=82 (dono 10/12; eram 86);
    # Exato | Contem (29 px) em 130; caixa dos termos em 165. Em qualquer estilo e fonte (aqui o Fusion do offscreen; o exe usa o windows11)
    window.resize(1280, 800)
    window.tabs.setCurrentWidget(window.terms_page)
    QApplication.processEvents()

    def box(widget: QWidget) -> tuple[int, int]:
        return widget.mapTo(window, widget.rect().topLeft()).y(), widget.height()

    menu = window.menuBar()
    assert box(menu) == (0, 30)
    assert all(menu.rect().contains(menu.actionGeometry(a)) for a in menu.actions())  # item mais alto some da barra
    assert box(window.top_bar) == (30, 48)
    assert {box(w) for w in (window.path_edit, window.open_button, window.export_button)} == {(40, 29)}
    assert box(window.tables_dock)[0] == box(window.stack)[0] == 78
    # 1.5.3: a lista de tabelas com 262 px a 16 px da borda, como Go, Rust e Zig (nomes curtos: o minimo)
    x = lambda w: w.mapTo(window, w.rect().topLeft()).x()  # noqa: E731
    assert (x(window.table_list), window.table_list.width(), x(window.not_found_edit) - x(window.table_list) - window.table_list.width()) == (16, 262, 16)
    tabs = window.tabs.tabBar()
    assert box(tabs)[0] == 82 and {tabs.tabRect(i).height() for i in range(tabs.count())} == {33}  # dono 10/12: 4 px (eram 8)
    # dono 29/12: a linha comeca no Exato | Contem de 29 px, na esquerda da caixa dos termos; ela 6 px abaixo
    assert (box(window.match_buttons[0]), x(window.match_buttons[0])) == ((130, 29), x(window.terms_edit))
    assert (box(window.terms_edit)[0], window.terms_edit.height()) == (165, window.not_found_edit.height())  # dono 13/12: partes iguais


def test_the_four_tabs_start_16_px_after_the_list_and_end_at_the_side(qtbot, people_db: Path, real_font) -> None:
    # 1.5.3: Dados, Schema e SQL comecavam 7 px depois da lista (a pesquisa e o SQL 13) e a Pesquisa Avancada 14 no exe;
    # Go, Rust e Zig: 16, e o fim a SIDE da borda. No Fusion e no windows11 (o do exe: o separador do dock tem 4 px)
    theme.apply(False)  # a folha do exe (o theme_untouched devolve)
    for style in ("Fusion", "windows11") if sys.platform == "win32" else ("Fusion",):
        QApplication.setStyle(style)
        win = MainWindow()
        qtbot.addWidget(win)
        win.resize(1280, 800)
        win.show()
        win.open_database(people_db)
        qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
        x = lambda w: w.mapTo(win, w.rect().topLeft()).x()  # noqa: E731
        edges = (x(win.table_list) + win.table_list.width() + 16, win.width() - theme.SIDE)
        # (a caixa da esquerda, a da direita) de cada linha da aba
        for page, rows in ((win.data_page, ((win.search_edit, win.columns_button), (win.data_table,) * 2)), (win.schema_table, ((win.schema_table,) * 2,)),
                           (win.sql_page, ((win.sql_edit,) * 2, (win.sql_table,) * 2)), (win.terms_page, ((win.terms_edit,) * 2, (win.not_found_edit,) * 2))):
            win.tabs.setCurrentWidget(page)
            QApplication.processEvents()
            assert {(x(left), x(right) + right.width()) for left, right in rows} == {edges}, (style, page)
        # abas so texto e a linha tenue embaixo delas ate a borda, como Go e Rust; com o documentMode
        # o windows11 desenhava uma caixa fraca em volta da faixa e nenhuma linha
        bar, image = win.tabs.tabBar(), win.grab().toImage()
        top, right = bar.mapTo(win, bar.rect().topLeft()).y(), edges[1] - 20
        assert [image.pixelColor(right, y).name() for y in (top, top + bar.height() - 1)] == [theme.COLORS[False][k] for k in ("bg", "border")], style


def test_terms_box_keys_zero_lines_and_clear(qtbot, window: MainWindow, monkeypatch) -> None:
    # BRIEF 21 (dono 26/11): Enter pesquisa; Ctrl+Enter quebra a linha. Revisao 29/11: "0 linhas de entrada" na caixa
    # vazia; Limpar so com algo a limpar e desabilita as acoes do resultado; Shift+Enter tambem quebra a linha (como
    # nas outras 3), so o Enter sozinho pesquisa
    from PyQt6.QtTest import QTest

    runs = []
    monkeypatch.setattr(window, "run_terms", lambda: runs.append(1))
    window.tabs.setCurrentWidget(window.terms_page)
    assert window.terms_count.text() == "0 input lines · Exact · All tables" and not window.terms_clear_button.isEnabled()
    window.terms_edit.setFocus()
    for done, modifier in enumerate((Qt.KeyboardModifier.ControlModifier, Qt.KeyboardModifier.ShiftModifier)):
        window.terms_edit.setPlainText("a")
        window.terms_edit.moveCursor(QTextCursor.MoveOperation.End)
        QTest.keyClick(window.terms_edit, Qt.Key.Key_Return, modifier)
        assert window.terms_edit.toPlainText() == "a\n" and len(runs) == done and window.terms_clear_button.isEnabled()
        # !T: a key without modifier after it: Qt keeps the last modifiers as the application state for the next tests
        QTest.keyClick(window.terms_edit, Qt.Key.Key_Return)
        assert len(runs) == done + 1 and window.terms_edit.toPlainText() == "a\n"
    assert QApplication.keyboardModifiers() == Qt.KeyboardModifier.NoModifier
    assert window.terms_count.text() == "1 input line · Exact · All tables"  # a quebra no fim nao abre linha (como a colagem do Excel)
    window.terms_result = {"hits": [("people", {0: 1})], "terms": ["a"], "rows": {"people": 1}}
    window._update_export_actions()
    assert all(b.isEnabled() for b in (window.terms_export_button, window.terms_copy_rows_button, window.terms_save_button))
    window._clear_terms()  # o que a busca nova e a troca de banco chamam, nao so o botao Limpar
    assert not any(b.isEnabled() for b in (window.terms_export_button, window.terms_copy_rows_button, window.terms_save_button))
    window.terms_result = {"hits": [], "terms": ["a"], "rows": {}}  # 0 tabelas achadas: nada a gravar nem copiar
    window._update_export_actions()
    assert not any(b.isEnabled() for b in (window.terms_export_button, window.terms_copy_rows_button, window.terms_save_button))
    window.terms_clear_button.click()
    assert window.terms_edit.toPlainText() == "" and window.terms_result is None
    assert not window.terms_clear_button.isEnabled() and not window.terms_save_button.isEnabled()


def test_terms_this_table_needs_an_open_table(qtbot, window: MainWindow) -> None:
    # revisao 29/11: Pesquisar em "Tabela atual" sem tabela aberta nao pesquisa: Pesquisar e Ctrl+Enter desligados
    window.tabs.setCurrentWidget(window.terms_page)
    window.terms_edit.setPlainText("Ana")
    assert window.terms_run_button.isEnabled()  # Todas as tabelas
    window.terms_scope_actions["table"].setChecked(True)
    window._count_terms()
    assert window.terms_run_button.isEnabled()  # ha tabela aberta
    window.loaded_table = None
    window._count_terms()
    assert not window.terms_run_button.isEnabled() and not window.run_terms_action.isEnabled()
    window.terms_scope_actions["all"].setChecked(True)
    window._count_terms()
    assert window.terms_run_button.isEnabled()


@pytest.mark.parametrize(("language", "text"), [("en", "Search cancelled"), ("es", "Búsqueda cancelada"),
                                                ("pt_BR", "Pesquisa cancelada")])
def test_cancelled_advanced_search_shows_a_warning(qtbot, window: MainWindow, monkeypatch, language: str, text: str) -> None:
    # decisao 9 (01/12, igual nas 4): Pesquisa Avancada cancelada avisa "Pesquisa cancelada" (aviso, nao erro); ate
    # 1.4.0 a barra nao dizia nada
    from backend.export import Cancelled
    from shared import i18n
    from ui import terms_tab

    def slow(_manager, _terms, _contains, _tables, _progress, cancel):
        cancel.wait(60)
        raise Cancelled()

    monkeypatch.setattr(terms_tab, "search_terms", slow)
    i18n.set_language(language)
    try:
        window.terms_scope_actions["all"].setChecked(True)
        window.terms_edit.setPlainText("Ana")
        window.run_terms()
        window.findChild(QProgressDialog).findChild(QAbstractButton).click()  # o Cancelar do progresso
        qtbot.waitUntil(lambda: window._job is None, timeout=30000)
        assert (window.status_label.text(), window.status_label.property("alert")) == (text, "warning")
        assert window.terms_result is None
    finally:
        i18n.set_language("en")


def test_integers_beyond_sqlite_ask_before_saving(qtbot, window: MainWindow, monkeypatch, tmp_path: Path) -> None:
    # dono 28/12: a pergunta mostra o valor e o que seria gravado; Enter = o maior valor aceito; Cancelar = erro, sem arquivo
    import sqlite3

    import duckdb

    source, out = tmp_path / "wide.duckdb", tmp_path / "wide.sqlite"
    with duckdb.connect(str(source)) as conn:
        conn.execute("CREATE TABLE w AS SELECT 18446744073709551615::UBIGINT AS u")
    window.open_database(source)
    qtbot.waitUntil(lambda: window._opening is None and window.current_db_path == source, timeout=30000)
    box, limit, _text = window.wide_box([("w", "u", 1, 2**64 - 1)])
    assert "w.u\n18446744073709551615\u00a0\u2192\u00a09223372036854775807" in box.text()
    assert box.defaultButton() is limit
    box.deleteLater()
    monkeypatch.setattr(window, "_ask_save_path", lambda *_args: out)
    for choice, saved in ((None, None), ("limit", [(2**63 - 1,)]), ("text", [("18446744073709551615",)])):
        monkeypatch.setattr(window, "ask_wide", lambda _columns, choice=choice: choice)
        window.save_database()
        qtbot.waitUntil(lambda: window._job is None and window._busy == 0, timeout=30000)
        if choice is None:
            assert not out.exists()
            assert window.status_label.property("alert") == "error"
            continue
        lite = sqlite3.connect(out)
        assert lite.execute("SELECT u FROM w").fetchall() == saved
        lite.close()


def test_cancelled_step_edit_does_not_duplicate_the_step(window: MainWindow, monkeypatch) -> None:
    # editar a etapa 1 de 2 e Cancelar (done nunca chega): a antiga ficava na pilha e filtrava junto com a editada
    window.terms_scope_actions["all"].setChecked(True)
    window.terms_steps = [{"text": t, "terms": [t], "contains": False} for t in ("Ana", "9.5")]
    monkeypatch.setattr(window, "_start_job", lambda *_args, **_kwargs: None)
    window._edit_term_step(0)
    assert [step["text"] for step in window.terms_steps] == ["9.5"]
    assert window.terms_edit.toPlainText() == "Ana"


def test_cancelled_new_search_keeps_the_scope_of_the_steps(window: MainWindow, monkeypatch) -> None:
    # Nova pesquisa em outro escopo e Cancelar (done nunca chega): o No resultado seguinte pesquisava nas tabelas erradas
    window.terms_steps = [{"text": "Ana", "terms": ["Ana"], "contains": False}]
    window._terms_scope = ("people", ["people"])
    monkeypatch.setattr(window, "_start_job", lambda *_args, **_kwargs: None)
    window.terms_scope_actions["all"].setChecked(True)
    window.terms_edit.setPlainText("9.5")
    window.run_terms()
    assert window._terms_scope == ("people", ["people"])


def test_terms_this_table_without_a_table_does_not_search(qtbot, window: MainWindow, monkeypatch) -> None:
    # revisao 1.4.1: "Tabela atual" sem tabela aberta nao pesquisa por nenhum caminho (botao, Ctrl+Enter, Enter na
    # caixa, chamada direta); o Enter da caixa chama run_terms sem passar pelo botao desligado
    from PyQt6.QtTest import QTest

    jobs = []
    monkeypatch.setattr(window, "_start_job", lambda *a, **k: jobs.append(a))
    window.tabs.setCurrentWidget(window.terms_page)
    window.terms_edit.setPlainText("Ana")
    window.terms_scope_actions["table"].setChecked(True)
    window.loaded_table = None
    window._count_terms()
    window.terms_run_button.click()
    window.run_terms_action.trigger()
    window.terms_edit.setFocus()
    QTest.keyClick(window.terms_edit, Qt.Key.Key_Return)
    window.run_terms()
    assert jobs == [] and window._job is None and window.terms_result is None
    window.terms_scope_actions["all"].setChecked(True)  # a mesma caixa em Todas as tabelas pesquisa
    window._count_terms()
    window.terms_run_button.click()
    assert len(jobs) == 1


def test_terms_preferences_enter_is_ok_except_on_cancel(qtbot, window: MainWindow) -> None:
    # revisao 1.4.1 (como Go, Tauri e Zig): Enter com o foco no Cancelar cancela; num radio, aplica o OK
    from PyQt6.QtTest import QTest
    from PyQt6.QtWidgets import QDialog, QPushButton
    from ui.dialogs import TermsPreferences

    def open_box() -> TermsPreferences:
        before = set(window.findChildren(TermsPreferences))
        window.show_terms_preferences()
        (box,) = set(window.findChildren(TermsPreferences)) - before
        assert {r.toolTip() for r in box.options.match.values()} == {tr("terms.match_tip")}  # dono 14/12, como G, R e Z
        box.options.match["contains"].setChecked(True)
        return box

    box = open_box()
    cancel = next(b for b in box.findChildren(QPushButton) if b.text() == "Cancel")
    QTest.keyClick(cancel, Qt.Key.Key_Return)
    assert box.result() == QDialog.DialogCode.Rejected and window.match_actions["whole"].isChecked()
    box = open_box()
    QTest.keyClick(box.options.match["contains"], Qt.Key.Key_Return)
    assert box.result() == QDialog.DialogCode.Accepted and window.match_actions["contains"].isChecked()


def test_terms_preferences_apply_to_this_run_only(qtbot, window: MainWindow) -> None:
    # BRIEF 22: Preferencias... muda as proximas pesquisas e nada grava; linha em branco e " - " contam conforme a caixa
    from ui.dialogs import TermsPreferences

    window.terms_edit.setPlainText("a\n - \n\nb")
    # as linhas da caixa (BRIEF 22), com as Preferencias padrao; ao lado, o modo ativo (1.5.0)
    assert window.terms_count.text() == "4 input lines · Exact · All tables"
    window.show_terms_preferences()
    box = window.findChild(TermsPreferences)
    assert box.options.values() == {"match": "whole", "scope": "all", "ignore_blank": True, "ignore_dash": True}
    box.options.match["contains"].setChecked(True)
    box.options.scope["table"].setChecked(True)
    box.options.dash.setChecked(False)
    box.options.blank.setChecked(False)
    box.accept()
    assert window.match_actions["contains"].isChecked() and window.terms_scope_actions["table"].isChecked()
    # a contagem nao muda; "-" e a em branco viram termo; o modo ativo muda na hora
    assert window.terms_count.text() == "4 input lines · Contains · Current table"
    assert window._terms() == (["a", "-", "", "b"], 0)
    assert QSettings().value("terms_match", "whole") == "whole" and QSettings().value("terms_ignore_dash") is None


def test_advanced_search_label_line_has_the_mode_selector_the_help_and_the_question_dialog(qtbot, window: MainWindow) -> None:
    # pedido 102 (dono 16/12) e 29/12 (sem o rotulo): [Exato | Contem] ... "Um termo por linha; Ctrl+Enter nova linha" [?],
    # nos 3 idiomas; o seletor e as Preferencias desta pesquisa mudam o mesmo modo; o ? (clique, ou Tab e Enter) abre o
    # dialogo "Como a pesquisa compara" e o Esc fecha
    from PyQt6.QtCore import QPoint
    from PyQt6.QtTest import QTest
    from ui.dialogs import SearchHelp, TermsPreferences

    for code, texts in (("pt_BR", ["Exato", "Contém", "Um termo por linha; Ctrl+Enter nova linha", "Como a pesquisa compara"]),
                        ("es", ["Exacto", "Contiene", "Un término por línea; Ctrl+Enter nueva línea", "Cómo compara la búsqueda"]),
                        ("en", ["Exact", "Contains", "One term per line; Ctrl+Enter new line", "How the search compares"])):
        window.set_language(code)
        assert [*(b.text() for b in window.match_buttons), window.terms_help.text(), window.terms_help_button.toolTip()] == texts
    assert {b.toolTip() for b in window.match_buttons} == {tr("terms.match_tip")} and tr("terms.match_tip").startswith("Exact: the whole cell")
    window.match_buttons[1].click()
    assert window.terms_options()["match"] == "contains" and window.terms_count.text() == "0 input lines · Contains · All tables"
    window.show_terms_preferences()
    box = window.findChild(TermsPreferences)
    assert box.options.match["contains"].isChecked()
    box.options.match["whole"].setChecked(True)
    box.accept()
    assert window.match_buttons[0].isChecked() and not window.match_buttons[1].isChecked()
    window.tabs.setCurrentWidget(window.terms_page)
    for open_it in (window.terms_help_button.click, lambda: QTest.keyClick(window.terms_help_button, Qt.Key.Key_Return)):
        window.match_buttons[1].setFocus()
        QTest.keyClick(window.match_buttons[1], Qt.Key.Key_Tab)
        assert QApplication.focusWidget() is window.terms_help_button
        before = set(window.findChildren(SearchHelp))
        open_it()
        (shown,) = set(window.findChildren(SearchHelp)) - before
        assert shown.isVisible() and shown.windowTitle() == "How the search compares"
        assert (shown.width(), shown.text.width()) == (682, 640)  # revisao 17/12: 640 px de texto, como Go e Rust (era 538)
        QTest.keyClick(shown, Qt.Key.Key_Escape)
        assert not shown.isVisible()
    size = window.size()  # e na janela de 720 (704 de area): 672, como Go e Rust
    window.resize(704, size.height())
    narrow = SearchHelp(window)
    assert (narrow.width(), narrow.text.width()) == (672, 630)
    narrow.deleteLater()
    window.resize(size)
    theme.apply(False)  # o ? na cor da dica, sobre o fundo da aba (a 1a versao vinha num quadrado preto)
    window.match_buttons[0].setFocus()
    QApplication.processEvents()
    help_button, colors = window.terms_help_button, theme.COLORS[False]

    def inks() -> list[QColor]:
        page, at = window.terms_page.grab().toImage(), help_button.parentWidget().mapTo(window.terms_page, help_button.pos())
        return [page.pixelColor(at + QPoint(x, y)) for x in range(help_button.width()) for y in range(help_button.height())]

    rest = inks()
    assert (rest[0].name(), QColor(colors["muted"]).lightness() <= min(c.lightness() for c in rest) < QColor(colors["bg"]).lightness()) == (colors["bg"], True)
    # dono 16/12 14h: o ? classico, um circulo com o ? dentro, da altura da linha do texto; apagado, e no traco fino
    # (Accent) com o mouse em cima ou o foco
    from PyQt6.QtCore import QEvent, QPointF
    from PyQt6.QtGui import QEnterEvent

    line = help_button.fontMetrics().height()
    side = line - 1 + line % 2  # a altura da linha, impar (a haste do ? nitida); 19 px na letra de 14 px do exe

    def ink() -> str:  # a cor do traco: o pixel mais escuro e a mistura do fundo com ela (a borda suavizada)
        bg, dark = QColor(colors["bg"]), min(inks(), key=QColor.lightness)
        for name in ("muted", "mark"):
            share = (bg.lightness() - dark.lightness()) / (bg.lightness() - QColor(colors[name]).lightness())
            if share > 0.3 and all(abs(d - (b + share * (c - b))) <= 12 for d, b, c in zip(dark.getRgb()[:3], bg.getRgb()[:3], QColor(colors[name]).getRgb()[:3])):
                return name
        return dark.name()

    ring = [rest[x * side + y].name() != colors["bg"] for x, y in ((0, side // 2), (side - 1, side // 2), (side // 2, 0), (side // 2, side - 1))]
    assert (help_button.size(), ink(), ring) == (QSize(side, side), "muted", [True] * 4)  # o circulo encosta nos 4 lados
    QApplication.sendEvent(help_button, QEnterEvent(QPointF(2, 2), QPointF(2, 2), QPointF(2, 2)))
    hovered = ink()
    QApplication.sendEvent(help_button, QEvent(QEvent.Type.Leave))
    left = ink()
    window.activateWindow()  # a janela volta a ser a ativa depois do dialogo (o foco so vale nela)
    qtbot.waitUntil(window.isActiveWindow, timeout=3000)
    help_button.setFocus()
    assert (hovered, left, ink()) == ("mark", "muted", "mark")
    # dono 29/12: nada antes do Exato | Contem: o canto dele e o da caixa dos termos
    corner = [w.mapTo(window.terms_page, QPoint(0, 0)).x() for w in (window.match_buttons[0], window.terms_edit)]
    assert corner[0] == corner[1]


def test_empty_terms_box_shows_the_chosen_mode_on_top_and_hides_with_text(qtbot, window: MainWindow, real_font) -> None:
    # pedido 102: na caixa vazia, um bloco por modo (a regra e 3 exemplos), o do modo escolhido em cima, na cor da dica e
    # (dono 17/12: sem moldura, no cinza da dica); some com texto e nao recebe o mouse (o clique vai para a caixa)
    theme.apply(False)  # as cores do app (o theme_untouched devolve as de antes)
    window.resize(1280, 800)
    window.tabs.setCurrentWidget(window.terms_page)
    QApplication.processEvents()
    hint, viewport = window.terms_hint, window.terms_edit.viewport()
    assert hint.isVisible() and hint.size() == viewport.size() and viewport.childAt(20, 20) is None
    assert hint.blocks()[0] == ("Exact: the whole cell equals the term", [
        ("ABC-123", "finds: ABC-123, abc-123", "does not find: ABC-1234, AB"), ("ação", "finds: Ação, ACAO", "does not find: reação, ações"),
        ("U9A", "finds: U9A, u9a", "does not find: U19A, U9A1")])  # 3 por modo (dono 17/12)
    # "se couber": o terceiro so quando cabe inteiro (a 720 px a caixa tem 80 e ele saia cortado); os 2 sempre
    line, edge = hint.fontMetrics().height(), 2 * (theme.FIELD_PAD[0] + 1)
    assert [(hint.resize(hint.width(), edge + h * line), hint.shown_rows())[1] for h in (2, 3, 4, 6)] == [2, 2, 3, 3]
    hint.resize(viewport.size())
    first, second = hint.frames()
    image = viewport.grab().toImage()
    assert image.pixelColor(first.left(), first.top() + 10).name() == theme.COLORS[False]["surface"]  # dono 17/12: sem moldura (era a linha tenue)
    # dono 16/12 ~14h58: o texto a FIELD_PAD da moldura (o respiro dos campos do tema; era 3 px), a moldura com a regra e
    # as linhas dos exemplos (3 desde 17/12) nesse respiro
    surface = theme.COLORS[False]["surface"]
    # 17/12 (tudo pelo Rust): a borda de 1 px com cantos redondos e o respiro dentro dela; a tinta procurada fora da borda
    # e dos cantos
    rows_y = range(first.top() + theme.RADIUS + 1, first.bottom() - theme.RADIUS)
    ink = next(x for x in range(first.left() + 1, first.right()) if any(image.pixelColor(x, y).name() != surface for y in rows_y))
    line = hint.fontMetrics().height()
    assert (ink - first.left() - 1 - theme.FIELD_PAD[1] in (0, 1, 2), first.height()) == (True, 2 * (theme.FIELD_PAD[0] + 1) + 4 * line), (ink - first.left(), first.height())  # a regra e 3 exemplos (17/12)
    texts = {image.pixelColor(x, y).name() for x in range(first.left(), first.left() + 300) for y in range(first.top(), first.top() + 30)}
    assert theme.COLORS[False]["hint"] in texts  # o texto, no cinza da dica (dono 17/12: era o muted)
    # dono 16/12 14h10: os 2 blocos lado a lado, cada um numa metade da caixa (o escolhido a esquerda, como o Rust), nunca
    # um embaixo do outro
    assert (first.top(), first.size(), second.left() - first.right() - 1, first.width()) == (second.top(), second.size(), theme.HINT_GAP, (viewport.width() - theme.HINT_GAP) // 2)
    window.match_buttons[1].click()
    assert hint.blocks()[0][0].startswith("Contains:") and hint.blocks()[1][0].startswith("Exact:")
    window.terms_edit.setPlainText("x")
    assert not hint.isVisible()
    window.terms_edit.clear()
    assert hint.isVisible()


def test_terms_summary_ends_with_the_mode_of_its_search(qtbot, window: MainWindow) -> None:
    # pedido 98 b (dono 16/12): "... (Exato)" ou "... (Contem)", o modo da pesquisa que deu o resultado (nao o marcado
    # agora); com Tabela atual, depois do "(so em TABELA)"
    def run() -> str:
        window.run_terms()
        qtbot.waitUntil(lambda: window._job is None and window._busy == 0 and window.terms_result is not None, timeout=30000)
        return window.terms_summary.text()

    window.terms_edit.setPlainText("Ana\nbru")
    assert run() == "Found (1 of 2 terms): 1 row in 1 table (Exact)"
    window.match_buttons[1].click()
    assert window.terms_summary.text().endswith("(Exact)")
    assert run() == "Found (2 of 2 terms): 2 rows in 1 table (Contains)"
    window.terms_scope_actions["table"].setChecked(True)
    assert run() == "Found (0 of 2 terms): 0 rows in 0 tables (only in empty_table) (Contains)"


def test_settings_preferences_save_the_defaults_and_apply_them(qtbot, window: MainWindow) -> None:
    # Configuracoes > Preferencias...: aba Geral = o menu Configuracoes; aba Pesquisa Avancada grava os padroes
    from ui.dialogs import Preferences

    window.tabs.setCurrentWidget(window.terms_page)
    window.show_preferences()
    box = window.findChild(Preferences)
    assert [box.tabs.tabText(i) for i in range(2)] == ["General", "Advanced Search"] and box.tabs.currentIndex() == 1
    box.terms.scope["table"].setChecked(True)
    box.terms.blank.setChecked(False)
    box.show_null.setChecked(True)
    box.accept()
    settings = QSettings()
    assert settings.value("terms_scope") == "table" and settings.value("terms_ignore_blank", type=bool) is False
    assert window.terms_scope_actions["table"].isChecked() and window.terms_ignore["ignore_blank"] is False
    assert window.show_null_action.isChecked() and settings.value("show_null", type=bool)
    assert window.terms_defaults()["scope"] == "table"
    assert window.terms_model.null_text == "NULL"  # Exibir NULL chega a grade da Pesquisa Avancada (29/11)


def test_open_starts_in_the_default_folder_of_the_preferences(qtbot, window: MainWindow, tmp_path, monkeypatch) -> None:
    # 1.5.1: Abrir nao comeca mais na ultima pasta usada (uma exportacao a mudava): comeca em Downloads, e
    # Preferencias > Geral troca a pasta
    from ui.dialogs import Preferences

    asked = []
    monkeypatch.setattr(QFileDialog, "getOpenFileName", lambda *a: asked.append(a[2]) or ("", ""))
    monkeypatch.setattr(QFileDialog, "getExistingDirectory", lambda *a: str(tmp_path))
    QSettings().setValue("last_dir", str(tmp_path))
    window.choose_database()
    assert asked[0] != str(tmp_path)
    window.show_preferences()
    box = window.findChild(Preferences)
    assert box.default_dir.text() == asked[0]  # o campo mostra a pasta em uso
    box.choose_dir.click()
    box.accept()
    window.choose_database()
    assert asked[1] == str(tmp_path) == QSettings().value("default_dir")


def test_buttons_of_a_row_have_one_height_and_do_not_touch_the_boxes(qtbot, window: MainWindow) -> None:
    # 13 f): numa linha, todos os botoes da mesma altura (o Pesquisar termos e o Executar eram maiores); nenhum encosta
    # na caixa de cima ou de baixo
    from PyQt6.QtWidgets import QToolButton

    window.resize(1280, 800)
    for page in (window.data_page, window.terms_page, window.sql_page):
        window.tabs.setCurrentWidget(page)
        QApplication.processEvents()
        buttons = [b for b in page.findChildren(QAbstractButton) if b.isVisible() and b.text()]
        assert buttons, page
        rows: dict[int, set[int]] = {}
        for button in buttons:
            center = button.mapTo(page, button.rect().center()).y()
            rows.setdefault(center // 6, set()).add(button.height())
        assert all(len(heights) == 1 for heights in rows.values()), rows
    window.tabs.setCurrentWidget(window.terms_page)
    QApplication.processEvents()

    def top(widget) -> int:
        return widget.mapTo(window.terms_page, widget.rect().topLeft()).y()

    assert top(window.terms_run_button) > top(window.terms_edit) + window.terms_edit.height()
    window.tabs.setCurrentWidget(window.sql_page)
    QApplication.processEvents()
    run = next(b for b in window.sql_page.findChildren(QToolButton) if b.isVisible())
    edit_bottom = window.sql_edit.mapTo(window.sql_page, window.sql_edit.rect().bottomLeft()).y()
    assert (run.mapTo(window.sql_page, run.rect().topLeft()).y() > edit_bottom, window.sql_edit.height()) == (True, 100)  # 19 x 1: 100 px nas 4


def test_copy_the_whole_log_in_spanish_says_log(window: MainWindow) -> None:
    # 13 g): "Copiar todo el log" (a aba se chama Log nos 3 idiomas)
    window.set_language("es")
    assert window.copy_log_action.text().replace("&", "") == "Copiar todo el log"
    assert window.log_action.text().replace("&", "") == "Log"


def test_menu_items_are_disabled_like_their_buttons(qtbot, window: MainWindow) -> None:
    # Linhas do menu = lista Linhas da aba Dados; Pesquisar em = Tabela atual | Todas as tabelas
    window.rows_actions[3].trigger()
    assert window.limit_combo.currentData() == 1000
    window.limit_combo.setCurrentIndex(1)  # 100 (a 1a e 50: 1.5.4)
    assert window.rows_actions[1].isChecked() and window.rows_actions[4].text() == "Fit to window"
    assert window.scope_actions["table"].isChecked()
    # sem consulta SQL, marcas, busca em todas as tabelas ou termos: os submenus e itens ficam desabilitados
    disabled = [a.text().replace("&", "") for a in window.export_menu.actions() if not a.isEnabled()]
    assert disabled == ["Marked rows", "SQL result", "All-tables search result (Excel)...", "Advanced Search report"]
    window.scope_actions["all"].trigger()
    window.search_edit.setText("ana")
    qtbot.waitUntil(lambda: window.found_list.count() == 1 and window._busy == 0, timeout=30000)
    assert window.export_search_action.isEnabled()
    window.log("line one")
    window.copy_log_action.trigger()
    assert QApplication.clipboard().text().endswith("line one")
    window.release_database()  # sem banco: so Abrir, Abrir o caminho digitado, Reabrir e Sair
    assert not window.export_button.isEnabled() and not any(a.isEnabled() for a in window.export_menu.actions() if not a.isSeparator())
    assert window.open_typed_action.isEnabled() and not window.save_action.isEnabled()
    window.path_edit.setText(' "" ')  # so aspas: o campo esta vazio, como para o Enter (1.5.2)
    assert not window.open_typed_action.isEnabled()


def test_theme_is_saved(qtbot, window: MainWindow, monkeypatch) -> None:
    # a plataforma offscreen ignora setColorScheme: confere o esquema pedido ao Qt
    applied = []
    monkeypatch.setattr(QGuiApplication.styleHints(), "setColorScheme", applied.append, raising=False)
    window.theme_actions["dark"].trigger()
    assert QSettings().value("theme") == "dark"
    assert applied == [Qt.ColorScheme.Dark]

    again = MainWindow()  # nova execucao le o tema gravado
    qtbot.addWidget(again)
    assert again.theme_actions["dark"].isChecked()
    window.theme_actions["system"].trigger()
    assert QSettings().value("theme") == "system"


def test_sorted_column_gets_room_for_the_arrow_in_grids_that_sort_without_reloading(window: MainWindow) -> None:
    # item 16 (dono 05/12): colunas justas. Dono 10/12: o lugar da seta e o respiro da direita de todo titulo (14 px, a
    # seta a 3 px da linha), ja na largura: ordenar nao muda nenhuma (Schema, SQL e Pesquisa Avancada sem recarregar)
    view = window.schema_table
    window._fit_columns(view)
    header, widths = view.horizontalHeader(), [view.columnWidth(c) for c in range(3)]
    assert widths[0] >= header.fontMetrics().horizontalAdvance(view.model().headerData(0, Qt.Orientation.Horizontal)) + 11 + 14 + 1
    other = view.columnWidth(1)
    header.setSortIndicator(0, Qt.SortOrder.AscendingOrder)
    assert [view.columnWidth(c) for c in range(3)] == widths and "subcontrol-position: center right; right: 3px;" in theme.SHEET
    assert view.columnWidth(1) == other  # nenhuma muda (antes a ordenada crescia com o lugar do Qt)


def test_grids_fill_their_place_and_the_line_and_status_box_take_the_least_room(window: MainWindow) -> None:
    # dono 10/12: a regra da linha inteira (C7) saiu: a grade ocupa o lugar todo (a ultima linha pode ficar cortada), nada
    # sobra embaixo da linha da tabela, que fica a TIGHT da grade com as setas de 34 x 24 px; a barra e a caixa do Rust
    view, stack, bar = window.data_table, window.data_stack, window.statusBar()
    assert view.horizontalScrollBarPolicy().name == "ScrollBarAlwaysOn" and "QScrollBar:horizontal {{ height: 5px;" in theme.SHEET
    for height in (window.height(), 571, 490, 380):  # a 1a: ja ao abrir a 1a tabela, sem redimensionar (item 8, 07/12)
        window.resize(window.width(), height)
        line = [b.geometry() for b in window.page_buttons]
        assert view.geometry() == stack.rect() and line[0].top() - stack.geometry().bottom() - 1 == theme.TIGHT == 4, height
        assert {(b.width(), b.height()) for b in line} == {theme.PAGE_BUTTON} == {(34, 24)} and line[0].bottom() == window.data_page.rect().bottom(), height
    assert not bar.isSizeGripEnabled() and not any(hasattr(g, "box") for g in (view, window.schema_table, window.sql_table, window.terms_table))
    theme.apply(False)  # a moldura (a TIGHT do topo da barra, os itens dentro dela) e o texto apagado vem do tema
    assert bar.contentsMargins() == QMargins(*theme.STATUS_INSIDE) and bar.grab().toImage().pixelColor(bar.width() // 2, theme.TIGHT).name() == "#d5d9e0"
    assert {w.palette().windowText().color().name() for w in (window.status_label, window.reader_label)} == {theme.COLORS[False]["muted"]}


def test_sides_are_16_px_as_the_other_three(window: MainWindow, qtbot) -> None:
    # dono 10/12: theme.SIDE dos lados nas 4 (caminho, filtro e tabelas; Exportar..., abas e grade, que encostava na borda;
    # a caixa da barra de status, era STATUS_EDGE, com a seta onde estava), com a folha do app como ao abrir
    theme.apply(True)
    qtbot.wait(50)
    left = {w.mapTo(window, w.rect().topLeft()).x() for w in (window.path_edit, window.table_filter, window.table_list)}
    right = {window.width() - 1 - w.mapTo(window, w.rect().topRight()).x() for w in (window.export_button, window.tabs, window.data_table)}
    bar, inside = window.statusBar().grab().toImage(), window.log_toggle.mapTo(window.statusBar(), window.log_toggle.rect().topLeft()).x()
    edges = [bar.pixelColor(x, bar.height() // 2).name() == theme.COLORS[True]["border"] for x in (theme.SIDE - 1, theme.SIDE, bar.width() - 1 - theme.SIDE, bar.width() - theme.SIDE)]
    assert (left, right, inside - theme.SIDE, edges) == ({16}, {theme.SIDE}, 7, [False, True, True, False])


def test_mark_box_is_13_px_in_the_middle_of_its_cell_as_rust_and_go(window: MainWindow, qtbot) -> None:
    # dono 10/12: a caixa de marcar quadrada de 13 px no meio da coluna, borda fina na cor de controle (a do estilo do
    # Windows era redonda, maior e encostada na linha da esquerda); o clique na celula marca e desmarca
    theme.apply(True)
    _select_table(qtbot, window, "people")
    view, index = window.data_table, window.data_proxy.index(1, window.table_model.mark_column())
    cell, image = view.visualRect(index), view.viewport().grab().toImage()
    edges = [x - cell.left() for x in range(cell.left(), cell.right() + 1) if image.pixelColor(x, cell.center().y()).name() == theme.COLORS[True]["control_border"]]
    qtbot.mouseClick(view.viewport(), Qt.MouseButton.LeftButton, pos=cell.center())
    assert edges == [(cell.width() - 13) // 2, (cell.width() - 13) // 2 + 12] and index.data(Qt.ItemDataRole.CheckStateRole) == Qt.CheckState.Checked


def test_no_font_engine_of_its_own_on_any_system() -> None:
    # dono 17/12: nenhum motor de letra trocado por sistema operacional (o FreeType no Windows, de 10/12, esticava a letra e
    # saiu): o main.py so escolhe a plataforma no Linux (X11 ou Wayland), nunca o fontengine
    main = Path(__file__).parents[1].joinpath("src/main.py").read_text("utf-8")
    # todo o fonte (revisao PR 36: so main.py e theme.py deixavam passar outro modulo), o mecanismo e a dica de letra do Qt
    src = Path(__file__).parents[1].joinpath("src")  # pelo caminho: o nome so juntava os 3 __init__.py num (PR 36)
    sources = {str(p.relative_to(src)): p.read_text("utf-8") for p in src.rglob("*.py")}
    assert not [n for n, s in sources.items() if "fontengine" in s or "QT_QPA_FONTDIR" in s or "setHintingPreference" in s]  # os nomes
    assert main.count('os.environ["QT_QPA_PLATFORM"]') == 1 and "setdefault(\"QT_QPA_PLATFORM\"" not in main


def test_theme_uses_the_fixed_colors_of_the_four_versions(qapp, qtbot) -> None:
    # 1.5.2 (dono 05/12): as cores nao vem mais do Windows (o destaque saia no tom do sistema, quase ciano, e o fundo
    # no cinza dele). Destaque cheio no azul escuro com letra clara; traco fino (aba, foco) no azul claro; lista de
    # tabelas e grades com a mesma base, listra e linha tenue
    from PyQt6.QtGui import QPalette

    from ui.preferences import apply_theme

    role = QPalette.ColorRole
    for name, window, base, stripe, fill, fill_text, mark, line, control in (  # control: borda de botao/caixa, contraste 3
            ("dark", "#1b1f24", "#1b1f24", "#262b32", "#2f5d8f", "#e6e9ed", "#5aa0f0", "#2c323a", "#677080"),
            ("light", "#f6f7f9", "#ffffff", "#f2f4f7", "#1a5fb4", "#ffffff", "#1a5fb4", "#d8dce2", "#8690a0")):
        apply_theme(name)
        palette = QApplication.palette()
        assert [palette.color(r).name() for r in (role.Window, role.Base, role.AlternateBase, role.Highlight,
                                                  role.HighlightedText)] == [window, base, stripe, fill, fill_text]
        sheet = qapp.styleSheet()
        assert f"tab {{ background: transparent; color: {palette.color(role.Text).name()};" in sheet and "font-weight" not in sheet  # abas: dono 10/12
        assert f"gridline-color: {line};" in sheet
        assert f"border-bottom: 1px solid {line}; border-right: 1px solid {line};" in sheet
        assert f"QTableView::item:selected {{ background: {fill}; color: {fill_text}; }}" in sheet  # C5: celula cheia
        assert f"checked {{ background: {fill}; color: {fill_text}; border-color: {fill}; }}" in sheet
        assert f"hover {{ border-color: {mark}; }}" in sheet and sheet.count(f"border: 1px solid {control};") == 4  # botao, caixa, a lista Linhas (17/12: a do Rust) e a moldura dos encontrados (17/12)
    qtbot.addWidget(win := MainWindow())  # dono 10/12: com a folha o menu, a lista, as grades e a barra iam a 9 pt
    win.show()
    assert {w.font().pointSizeF() for w in (win.menuBar(), win.table_list, win.data_table, win.statusBar())} == {theme.FONTS["font"]}
    row = win.table_list.visualItemRect(QTreeWidgetItem(win.table_list, ["ATIVOS", "150"])).height()  # lista = grade, 10/12
    assert row == win.data_table.verticalHeader().defaultSectionSize()

def test_theme_change_restyles_the_table_list_and_the_alerts(qtbot, window: MainWindow, monkeypatch) -> None:
    # trocar escuro <-> claro muda tudo (a lista de tabelas ficava escura no claro: a folha de estilo guardava a
    # paleta antiga); o erro destacado troca para a cor legivel no tema novo
    from PyQt6.QtGui import QColor, QPalette

    def scheme(dark: bool) -> QPalette:
        palette = QPalette(QApplication.palette())
        for role, color in ((QPalette.ColorRole.Window, "#202020" if dark else "#f3f3f3"),
                            (QPalette.ColorRole.Base, "#2d2d2d" if dark else "#ffffff")):
            palette.setColor(role, QColor(color))
        return palette

    original = QApplication.palette()
    restyled = []
    real = window.table_list.setStyleSheet
    monkeypatch.setattr(window.table_list, "setStyleSheet", lambda sheet: restyled.append(sheet) or real(sheet))
    try:
        QApplication.setPalette(scheme(dark=True))
        window._set_message(window.status_label, "Error: boom", error=True)
        qtbot.waitUntil(lambda: "#ff8a80" in window.status_label.styleSheet(), timeout=3000)
        restyled.clear()
        QApplication.setPalette(scheme(dark=False))
        qtbot.waitUntil(lambda: "#b3261e" in window.status_label.styleSheet(), timeout=3000)
        assert restyled[-1] == mw_tables_style()
    finally:
        QApplication.setPalette(original)


def test_theme_change_restyles_the_main_buttons(qtbot, window: MainWindow, monkeypatch) -> None:
    # onda 4: sem QTimer(0); a folha do botao em destaque (a marca de emphasize) volta quando a janela recebe a paleta
    # nova, ja com a cor nova
    from PyQt6.QtGui import QColor, QPalette

    from ui.dialogs import MAIN_BUTTON_STYLE

    button = window.terms_run_button
    window.terms_edit.setPlainText("Ana")  # Pesquisar habilitado: a cor de destaque (desabilitado e cinza)
    sheets = []
    real = button.setStyleSheet
    monkeypatch.setattr(button, "setStyleSheet", lambda sheet: sheets.append(sheet) or real(sheet))
    original = QApplication.palette()
    green = QPalette(original)
    green.setColor(QPalette.ColorRole.Highlight, QColor("#00aa00"))
    try:
        QApplication.setPalette(green)
        qtbot.waitUntil(lambda: sheets[-2:] == ["", MAIN_BUTTON_STYLE], timeout=3000)
        image = button.grab().toImage()
        assert image.pixelColor(6, image.height() // 2).name() == "#00aa00"
    finally:
        QApplication.setPalette(original)


def test_same_size_buttons_follow_a_font_change(qtbot, window: MainWindow) -> None:
    # onda 4: sem setFixedSize, a largura dos 9 botoes vem da fonte de agora (troca de fonte ou de tela acompanha);
    # todos continuam do mesmo tamanho e com os 29 px do mockup
    window.resize(1280, 800)
    window.tabs.setCurrentWidget(window.terms_page)
    QApplication.processEvents()
    buttons = [window.open_button, window.export_button, window.terms_clear_button, window.terms_run_button,
               window.terms_prefs_button, window.terms_export_button, window.terms_copy_rows_button,
               window.terms_save_button, window.not_found_copy]
    before = window.open_button.width()
    original = QApplication.font()
    font = QApplication.font()
    font.setPointSizeF(font.pointSizeF() * 1.5)
    try:
        QApplication.setFont(font)
        qtbot.waitUntil(lambda: min(b.width() for b in buttons) > before, timeout=3000)
        assert len({(b.width(), b.height()) for b in buttons}) == 1 and window.open_button.height() == 29
    finally:
        QApplication.setFont(original)


def mw_tables_style() -> str:
    from ui.main_window import TABLES_STYLE

    return TABLES_STYLE


def test_selected_cell_text_uses_the_highlighted_text_color(window: MainWindow) -> None:
    # windows11 escrevia a celula selecionada com a cor de texto (preto sobre azul escuro no tema claro): as grades
    # usam a cor de texto destacado da paleta na celula selecionada, legivel nos dois temas
    from PyQt6.QtGui import QColor, QPalette
    from PyQt6.QtWidgets import QStyle, QStyleOptionViewItem

    for view in (window.data_table, window.schema_table, window.sql_table):
        delegate = view.itemDelegate()
        option = QStyleOptionViewItem()
        option.palette = QPalette(QApplication.palette())
        option.palette.setColor(QPalette.ColorRole.Text, QColor("#000000"))
        option.palette.setColor(QPalette.ColorRole.HighlightedText, QColor("#ffffff"))
        option.state |= QStyle.StateFlag.State_Selected
        delegate.initStyleOption(option, window.table_model.index(0, 0))
        for group in (QPalette.ColorGroup.Active, QPalette.ColorGroup.Inactive):
            assert option.palette.color(group, QPalette.ColorRole.Text).name() == "#ffffff"
        option.state &= ~QStyle.StateFlag.State_Selected  # sem selecao: a cor de texto normal
        option.palette.setColor(QPalette.ColorRole.Text, QColor("#000000"))
        delegate.initStyleOption(option, window.table_model.index(0, 0))
        assert option.palette.color(QPalette.ColorRole.Text).name() == "#000000"


def test_search_all_tables_and_open_one(qtbot, window: MainWindow) -> None:
    # controle de duas opcoes junto ao campo; padrao: esta tabela
    scope_texts = ("Current table", "All tables")
    buttons = [b for b in window.findChildren(QAbstractButton) if b.isVisible() and b.text() in scope_texts]
    assert sorted(b.text() for b in buttons) == ["All tables", "Current table"] and all(b.isCheckable() for b in buttons)
    assert window.scope_actions["table"].isChecked() and window.data_stack.currentWidget() is window.data_table

    window.scope_actions["all"].trigger()
    window.search_edit.setText("ANA")  # 300 ms depois: lista das tabelas com linhas encontradas no lugar da grade
    qtbot.waitUntil(lambda: window.found_list.count() == 1, timeout=30000)
    assert window.data_stack.currentWidget() is window.found_list
    assert window.found_list.item(0).text() == "people (1)"
    assert window.info_label.text() == '1 table with rows matching "ANA"'

    # escolher uma abre a tabela na aba Data com a mesma pesquisa; o escopo volta para esta tabela
    window.found_list.itemClicked.emit(window.found_list.item(0))
    qtbot.waitUntil(lambda: window.loaded_table is not None and window.loaded_table[0] == "people"
                    and window._busy == 0, timeout=30000)
    assert window.scope_actions["table"].isChecked() and window.data_stack.currentWidget() is window.data_table
    assert _column(window, 1) == ["Ana"]
    assert window.info_label.text() == "people: row 1 of 1 found"

    # sem resultado: lista vazia; escopo padrao em Configuracoes, gravado e ja valendo na tela
    window.default_scope_actions["all"].trigger()
    assert QSettings().value("search_scope") == "all" and window.scope_actions["all"].isChecked()
    window.search_edit.setText("zzz")
    qtbot.waitUntil(lambda: window.info_label.text() == '0 tables with rows matching "zzz"', timeout=30000)
    assert window.found_list.count() == 0
    again = MainWindow()
    qtbot.addWidget(again)
    assert again.scope_actions["all"].isChecked() and again.default_scope_actions["all"].isChecked()


def test_data_search_starts_in_all_tables(qtbot, tmp_path: Path) -> None:
    # BRIEF 18 a: sem nada gravado, a busca da aba Dados comeca em Todas as tabelas: o texto que so existe em outras
    # tabelas aparece com a 1a tabela aberta, sem mexer em nada (com Tabela atual o dono nao achava nada)
    import duckdb

    QSettings().remove("search_scope")  # o padrao de fabrica
    db_file = tmp_path / "plant.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        conn.execute("CREATE TABLE accu AS SELECT 'MEDICION ENERGIA' AS pntnam")
        conn.execute("CREATE TABLE soeqid AS SELECT * FROM (VALUES ('GENERADOR CGS 1'), ('GENERADOR CGS 1 B'))"
                     " t(pntnam)")
        conn.execute("CREATE TABLE sostat AS SELECT * FROM (VALUES (50, 'GENERADOR CGS 1'), (50, 'GENERADOR CGS 1'),"
                     " (50, 'OTRO')) t(rtuno, pntnam)")
    win = MainWindow()
    qtbot.addWidget(win)
    win.open_database(db_file)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    assert win.loaded_table[0] == "accu" and win.scope_actions["all"].isChecked()
    assert win.default_scope_actions["all"].isChecked()
    win.search_edit.setText("GENERADOR CGS 1")
    qtbot.waitUntil(lambda: win.found_list.count() == 2 and win._busy == 0, timeout=30000)
    assert [win.found_list.item(row).text() for row in range(2)] == ["soeqid (2)", "sostat (2)"]


def test_search_all_tables_never_shows_an_old_result_and_reports_failure(qtbot, window: MainWindow, tmp_path: Path):
    # igual nas 4 versoes: apagar o termo descarta a busca que ainda roda (o resultado dela chegaria antes dos 300 ms)
    window.scope_actions["all"].trigger()
    window.search_edit.setText("ANA")
    window.search_timer.timeout.emit()  # a busca de "ANA" sai agora
    window.search_edit.clear()
    qtbot.waitUntil(lambda: window._busy == 0, timeout=30000)
    assert window.found_list.count() == 0

    # falha (view que da erro ao ler): o erro vai para a barra e o "Searching" sai
    import duckdb

    bad = tmp_path / "bad.duckdb"
    with duckdb.connect(str(bad)) as conn:
        conn.execute("CREATE TABLE a (s VARCHAR)")
        conn.execute("CREATE VIEW z AS SELECT CAST(error('broken view') AS VARCHAR) AS s")
    window.open_database(bad)
    qtbot.waitUntil(lambda: window.current_db_path == bad and window.loaded_table is not None
                    and window._busy == 0, timeout=30000)
    window.scope_actions["all"].trigger()
    window.search_edit.setText("foo")
    qtbot.waitUntil(lambda: "broken view" in window.status_label.text() and window._busy == 0, timeout=30000)
    assert window.status_label.text() == "Error: broken view"
    assert window.info_label.text() == "a: showing 0 of 0 rows" and not window.progress.isVisible()


def test_opening_a_found_table_clears_its_value_filters(qtbot, window: MainWindow) -> None:
    # igual nas 4 versoes: a lista diz "people (1)" e a grade mostra 1, mesmo com o filtro id = 2 (Bruno) antes
    _select_table(qtbot, window, "people")
    _reloaded(qtbot, window, lambda: window.add_filter("id", 2))
    window.scope_actions["all"].trigger()
    window.search_edit.setText("ANA")
    qtbot.waitUntil(lambda: window.found_list.count() == 1, timeout=30000)
    window.found_list.itemClicked.emit(window.found_list.item(0))
    qtbot.waitUntil(lambda: window.loaded_search == "ANA" and window._busy == 0, timeout=30000)

    assert window.filters == [] and _chips(window) == [] and window.filters_bar.isHidden()
    assert window.matched_rows == 1 and _column(window, 1) == ["Ana"]


def test_back_arrow_in_the_search_returns_to_the_all_tables_list(qtbot, window: MainWindow) -> None:
    # pedido 100 (dono 16/12): a tabela aberta da lista de Todas as tabelas ganha a seta curva de voltar dentro da busca, a
    # esquerda do X e do tamanho dele; clique (ou Tab e Enter): Todas as tabelas, o mesmo termo e a lista de antes. Outro
    # termo, outro escopo, F5 ou Fechar a tiram
    from PyQt6.QtTest import QTest
    from PyQt6.QtWidgets import QToolButton

    back = window.back_button

    def open_from_list() -> None:
        window.scope_actions["all"].trigger()
        window.search_edit.setText("ANA")
        qtbot.waitUntil(lambda: window.found_list.count() == 1 and window._busy == 0, timeout=30000)
        assert not back.isVisible()
        window.found_list.itemClicked.emit(window.found_list.item(0))
        qtbot.waitUntil(lambda: window.loaded_table[0] == "people" and window._busy == 0, timeout=30000)
        assert back.isVisible() and window.scope_actions["table"].isChecked() and window.search_edit.text() == "ANA"

    open_from_list()
    clear = next(b for b in window.search_edit.findChildren(QToolButton) if b is not back)
    assert (back.geometry().right() < clear.x(), back.size(), back.toolTip()) == (True, clear.size(), "Back to the list of all tables")
    window.search_edit.setFocus()
    QTest.keyClick(window.search_edit, Qt.Key.Key_Tab)
    assert QApplication.focusWidget() is back
    QTest.keyClick(back, Qt.Key.Key_Return)
    qtbot.waitUntil(lambda: window.found_list.count() == 1 and window._busy == 0, timeout=30000)
    assert (window.scope_actions["all"].isChecked(), window.data_stack.currentWidget(), window.search_edit.text(), back.isVisible()) == (True, window.found_list, "ANA", False)
    window.found_list.itemClicked.emit(window.found_list.item(0))
    qtbot.waitUntil(lambda: window.loaded_table[0] == "people" and window._busy == 0 and back.isVisible(), timeout=30000)
    back.click()
    qtbot.waitUntil(lambda: window.data_stack.currentWidget() is window.found_list and window.found_list.count() == 1, timeout=30000)
    for leave in (lambda: window.search_edit.setText("ANAX"), window.scope_actions["all"].trigger, window.reload_action.trigger,
                  window.close_db_action.trigger):
        open_from_list()
        leave()
        qtbot.waitUntil(lambda: not back.isVisible() and window._busy == 0 and window._opening is None, timeout=30000)


def test_show_null_setting(qtbot, window: MainWindow) -> None:
    # Configuracoes > Exibir NULL: desligado por padrao (sem a chave gravada = celula vazia, como antes); ligado
    # mostra o texto NULL so na grade; gravado
    _select_table(qtbot, window, "people")
    settings_menu = _menu(window, "&Settings")
    assert window.show_null_action in settings_menu.actions() and not window.show_null_action.isChecked()
    assert _column(window, 2) == ["9.5", "", "7.25"]

    window.show_null_action.trigger()
    assert _column(window, 2) == ["9.5", "NULL", "7.25"]
    assert QSettings().value("show_null") in (True, "true")
    window.data_table.setCurrentIndex(window.data_proxy.index(1, 2))
    window.copy_selection()
    assert QApplication.clipboard().text() == ""  # copiar continua com o valor real
    again = MainWindow()  # proxima abertura: ligado
    qtbot.addWidget(again)
    assert again.show_null_action.isChecked() and again.table_model.null_text == "NULL"
    window.show_null_action.trigger()
    assert _column(window, 2) == ["9.5", "", "7.25"]


def test_sql_tab_runs_query_and_copies(qtbot, window: MainWindow) -> None:
    opened = window.status_label.text()  # dono 14/12: a barra fica no arquivo aberto depois do SQL, como Go e Zig
    window.sql_edit.setPlainText("SELECT id, name AS n, name AS n FROM people ORDER BY id DESC")
    window.run_sql()
    qtbot.waitUntil(lambda: window.sql_model.rowCount() == 3, timeout=30000)

    assert window.sql_model.columns == ["id", "n", "n_2"]
    assert window.sql_info.text() == "3 rows, 3 columns" and window.status_label.text() == opened  # 1.5.3: como Rust e Zig
    window.sql_edit.setPlainText("SELECT * FROM range(150)")  # no limite (100): "100+ rows", como nas outras 3 (revisao 14/12)
    window.run_sql()
    qtbot.waitUntil(lambda: window._busy == 0 and window.sql_info.text() == "100+ rows, 1 column", timeout=30000)
    window.sql_edit.setPlainText("SELECT id, name AS n, name AS n FROM people ORDER BY id DESC")
    window.run_sql()
    qtbot.waitUntil(lambda: window._busy == 0 and window.sql_info.text() == "3 rows, 3 columns", timeout=30000)
    window.sql_table.setCurrentIndex(window.sql_proxy.index(0, 1))
    window.copy_action.trigger()
    assert QApplication.clipboard().text() == "carla"
    assert window.sql_query.startswith("SELECT id") and all(a.isEnabled() for a in window.export_sql_actions)

    window.sql_edit.setPlainText("SELECT * FROM missing_table")
    window.run_sql()
    qtbot.waitUntil(lambda: window.status_label.text().startswith("SQL query error"), timeout=30000)
    # a mesma mensagem nunca aparece duas vezes na barra de status: so a esquerda; a direita, o estado da tabela
    shown = [w.text() for w in window.statusBar().findChildren(QLabel) if "SQL query error" in w.text()]
    assert len(shown) == 1 and window.sql_info.text().startswith("SQL query error")  # e na linha do botao

    # erro do motor: uma linha na barra (sem "Parser Error:"), o texto inteiro (LINE 1, ^) no log e na dica
    window.sql_edit.setPlainText("selec 1")
    window.run_sql()
    qtbot.waitUntil(lambda: 'near "selec"' in window.status_label.text(), timeout=30000)
    assert window.status_label.text() == 'SQL query error: syntax error at or near "selec"'
    assert "LINE 1: selec 1" in window.status_label.toolTip() and "LINE 1: selec 1" in window.log_view.toPlainText()
    assert [w.text() for w in window.statusBar().findChildren(QLabel)].count(window.status_label.text()) == 1
    # 1.5.2: o tipo do motor com palavra em maiusculas ou minusculas tambem sai (como no Tauri)
    from ui.log_panel import status_line

    assert status_line("Export failed: IO Error: disk full") == "Export failed: disk full"
    assert status_line("Error: Out of Range Error: too big\nmore") == "Error: too big"


def test_sql_templates_menu_inserts_without_erasing_and_never_runs(qtbot, window: MainWindow) -> None:
    # 1.5.0: Modelos... a esquerda do Executar, com a largura dos botoes do app; os 7 modelos com a tabela aberta e a
    # 1a coluna dela; caixa vazia: o modelo entra; com texto: vai para o fim sem apagar e o Ctrl+Z desfaz
    window.tabs.setCurrentWidget(window.sql_page)
    QApplication.processEvents()
    run = next(b for b in window.sql_page.findChildren(QAbstractButton) if b.text() == "Run")
    assert window.templates_button.text() == "Templates..." and window.templates_button.x() < run.x()
    assert window.templates_action.isEnabled()
    assert window.templates_button.size() == run.size() and run.width() == window.open_button.width()
    view = next(a.menu() for a in window.menuBar().actions() if a.text() == "&View")
    templates = next(a for a in view.actions() if a.text() == "Templates...")  # Exibir > Modelos..., como o usuario
    templates.trigger()
    actions = window.templates_menu.actions()
    table, column = window.loaded_table[0], window.loaded_schema[0]["column_name"]
    assert [a.text() for a in actions][:2] == ["Preview rows", "Filter by text"] and len(actions) == 7
    requests = window._sql_request
    actions[0].trigger()
    assert window.sql_edit.toPlainText() == f'SELECT * FROM "{table}" LIMIT 100;' and window.sql_edit.hasFocus()
    actions[5].trigger()
    assert window.sql_edit.toPlainText() == (f'SELECT * FROM "{table}" LIMIT 100;\n\n'
                                             f'SELECT DISTINCT "{column}" FROM "{table}" ORDER BY "{column}" LIMIT 100;')
    window.sql_edit.undo()
    assert window.sql_edit.toPlainText() == f'SELECT * FROM "{table}" LIMIT 100;'
    # o SQL que ja estava sem ponto e virgula ganha um: os dois comandos rodam (1.5.1; dava erro de sintaxe)
    window.sql_edit.setPlainText("SELECT 1 \n")
    actions[0].trigger()
    assert window.sql_edit.toPlainText() == f'SELECT 1;\n\nSELECT * FROM "{table}" LIMIT 100;'
    # depois de um comentario "--" no fim, o ponto e virgula vai na linha de baixo (na mesma linha o comentario o engoliria)
    window.sql_edit.setPlainText("SELECT 1; -- a;")
    actions[0].trigger()
    assert window.sql_edit.toPlainText() == f'SELECT 1; -- a;\n;\n\nSELECT * FROM "{table}" LIMIT 100;'
    window.sql_edit.setPlainText(f'SELECT * FROM "{table}" LIMIT 100;')
    assert window._sql_request == requests and window.sql_model.rowCount() == 0  # nunca executa sozinho
    window.set_language("pt_BR")
    templates.trigger()
    assert window.templates_button.text() == "Modelos..."
    assert window.templates_menu.actions()[6].text() == "Contar vazios ou nulos"


def test_sql_error_clears_the_grid_and_success_clears_the_error(qtbot, window: MainWindow) -> None:
    opened = window.status_label.text()  # dono 14/12: a barra fica no arquivo aberto depois do SQL, como Go e Zig
    # igual nas 4 versoes: o erro limpa a grade velha; a consulta seguinte que da certo tira o erro da linha do botao
    # e da barra de baixo (com o Log recolhido o erro nao lido ficava na barra)
    window.sql_edit.setPlainText("SELECT name FROM people")
    window.run_sql()
    qtbot.waitUntil(lambda: window.sql_model.rowCount() == 3 and window._busy == 0, timeout=30000)
    assert window.log_dock.isHidden()

    window.sql_edit.setPlainText("SELEC 1")
    window.run_sql()
    qtbot.waitUntil(lambda: window._busy == 0 and window.sql_info.text().startswith("SQL query error"), timeout=30000)
    assert window.sql_model.rowCount() == 0 and window.sql_query is None
    assert not any(a.isEnabled() for a in window.export_sql_actions)
    assert window.status_label.text() == window.sql_info.text() and "color" in window.status_label.styleSheet()
    assert window.log_unread.text() == "(1)"

    window.sql_edit.setPlainText("SELECT 1 AS um")
    window.run_sql()
    qtbot.waitUntil(lambda: window._busy == 0 and window.sql_model.rowCount() == 1, timeout=30000)
    assert (window.sql_info.text(), window.status_label.text()) == ("1 row, 1 column", opened)  # o erro saiu da barra
    assert window.sql_info.styleSheet() == window.status_label.styleSheet() == ""
    assert window.log_unread.isHidden() and re.search(r"  SQL: 1 row, 1 column in [\d,]+ ms$", window.log_view.toPlainText())
    window.log("next action")  # o erro resolvido nao volta para a barra
    assert window.status_label.text() == opened

    # erro SQL ja visto no Log: a consulta que da certo depois nao desconta outro erro ainda nao lido
    window.sql_edit.setPlainText("SELEC 2")
    window.run_sql()
    qtbot.waitUntil(lambda: window._busy == 0 and window.sql_info.text().startswith("SQL query error"), timeout=30000)
    window.set_log_visible(True)
    window.set_log_visible(False)
    window._set_message(window.status_label, "Error: other", error=True)
    window.sql_edit.setPlainText("SELECT 2")
    window.run_sql()
    qtbot.waitUntil(lambda: window._busy == 0 and window.sql_info.text() == "1 row, 1 column", timeout=30000)
    assert window.log_unread.text() == "(1)" and window.status_label.text() == "Error: other"
    # Opus 14/12: um erro de outra acao ja visto no Log tambem sai da barra com o SQL que da certo, como Go e Rust
    window.set_log_visible(True)
    window.set_log_visible(False)
    window.sql_edit.setPlainText("SELECT 3")
    window.run_sql()
    qtbot.waitUntil(lambda: window._busy == 0 and window.log_view.toPlainText().count("1 row, 1 column") == 3, timeout=30000)
    assert window.status_label.text() == opened and window.status_label.styleSheet() == ""


def test_sql_tab_refuses_a_command_that_is_not_a_read(qtbot, window: MainWindow) -> None:
    # so leitura nas 4 versoes: a recusa aparece como esta (sem o prefixo de erro do banco) e a grade velha sai
    window.sql_edit.setPlainText("SELECT name FROM people")
    window.run_sql()
    qtbot.waitUntil(lambda: window.sql_model.rowCount() == 3 and window._busy == 0, timeout=30000)
    window.sql_edit.setPlainText("CREATE TABLE made AS SELECT 1 AS a")
    window.run_sql()
    refused = "The SQL tab only reads the database: this command is not allowed"
    qtbot.waitUntil(lambda: window._busy == 0 and window.sql_info.text() == refused, timeout=30000)
    assert window.status_label.text() == refused and window.sql_model.rowCount() == 0 and window.sql_query is None
    assert "made" not in window.manager.list_tables()
    window.sql_edit.setPlainText("SELECT * FROM made")
    window.run_sql()
    qtbot.waitUntil(lambda: window._busy == 0 and "made" in window.sql_info.text(), timeout=30000)
    assert window.sql_info.text().startswith("SQL query error:")  # a tabela nao foi criada


def test_refused_command_leaves_the_bar_after_a_good_query_as_any_sql_error(qtbot, window: MainWindow) -> None:
    # revisao 1.4.1 (achado no Tauri; padrao item 16): o comando recusado so com a frase do catalogo e, como qualquer
    # erro de SQL, nao lido na barra de baixo ate uma consulta dar certo; ai sai e nao volta
    refused = "The SQL tab only reads the database: this command is not allowed"
    opened = window.status_label.text()
    window.sql_edit.setPlainText("DELETE FROM people")
    window.run_sql()
    qtbot.waitUntil(lambda: window._busy == 0 and window.sql_info.text() == refused, timeout=30000)
    assert window.status_label.text() == refused and "color" in window.status_label.styleSheet()
    assert window.log_unread.text() == "(1)"
    window.sql_edit.setPlainText("SELECT 1 AS um")
    window.run_sql()
    qtbot.waitUntil(lambda: window._busy == 0 and window.sql_model.rowCount() == 1, timeout=30000)
    assert (window.sql_info.text(), window.status_label.text()) == ("1 row, 1 column", opened)  # dono 14/12: o arquivo
    assert window.status_label.styleSheet() == "" and window.log_unread.isHidden()
    window.log("next action")  # a recusa resolvida nao volta para a barra
    assert window.status_label.text() == opened and window.status_label.styleSheet() == ""


def test_save_and_export_actions_write_files_next_to_source(qtbot, window: MainWindow, people_db: Path, monkeypatch) -> None:
    asked, picked = [], []

    def fake_save(_parent, title, suggested, types, chosen):
        asked.append((title, Path(suggested), types, chosen))
        if picked:  # Salvar: o nome sugerido como veio e o tipo escolhido na caixa
            return suggested, picked[0]
        return str(people_db.parent / f"out{Path(suggested).suffix}"), ""

    monkeypatch.setattr(QFileDialog, "getSaveFileName", fake_save)
    _select_table(qtbot, window, "people")
    assert not any(a.isEnabled() for a in window.export_sql_actions)  # sem consulta SQL ainda
    window.sql_edit.setPlainText("SELECT name FROM people")
    window.run_sql()
    qtbot.waitUntil(lambda: window.sql_model.rowCount() == 3 and window._busy == 0, timeout=30000)

    def done() -> str:
        qtbot.waitUntil(lambda: window.status_label.text().startswith("Export") and window._job is None, timeout=60000)
        assert window.status_label.text().startswith("Exported"), window.status_label.text()
        text = window.status_label.text()
        window.status_label.setText("")
        return text.split(" to ")[0]

    # Arquivo > Salvar (item 28): o banco inteiro em SQLite, DuckDB ou Excel; o tipo do aberto (DuckDB) ja marcado e
    # o proprio arquivo aberto nunca sugerido
    types = ["SQLite database (*.sqlite)", "DuckDB database (*.duckdb)", "Excel workbook (*.xlsx)"]
    assert window.save_action.shortcut().toString() == "Ctrl+S" and window.save_as_action.shortcut().toString() == "Ctrl+Shift+S"
    # o primeiro Salvar como... (nenhuma pasta usada ainda) abre na pasta do original, nao na pasta de trabalho
    picked[:] = [types[1]]
    window.save_as_action.trigger()
    done()
    assert asked == [("Save as SQLite, DuckDB or Excel (.mdb and .accdb files cannot be written)",
                      people_db.parent / "people (copy).duckdb", ";;".join(types), types[1])]
    asked.clear()
    for kind in types:
        picked[:] = [kind]
        window.save_action.trigger()
        done()
    assert asked == [("Save as SQLite, DuckDB or Excel (.mdb and .accdb files cannot be written)",
                      people_db.parent / "people (copy).duckdb", ";;".join(types), types[1])] * 3
    assert sorted(p.name for p in people_db.parent.glob("people (copy).*")) == [
        "people (copy).duckdb", "people (copy).sqlite", "people (copy).xlsx"]
    # Salvar sobre o proprio arquivo aberto: recusado
    monkeypatch.setattr(QFileDialog, "getSaveFileName", lambda *_a: (str(people_db), ""))
    window.save_action.trigger()
    qtbot.waitUntil(lambda: window.status_label.text().startswith("Export failed") and window._job is None, timeout=60000)
    assert window.status_label.text() == "Export failed: The output file is the open database; choose another name"
    window.set_log_visible(True)  # erro lido: a barra volta a mostrar a ultima acao
    window.set_log_visible(False)
    monkeypatch.setattr(QFileDialog, "getSaveFileName", fake_save)

    # Exportar: tabela atual, resultado do SQL e o banco inteiro (dono 31/12: igual nas 5, alem do Salvar)
    asked.clear()
    picked.clear()
    actions = window.export_table_actions + window.export_sql_actions + window.export_database_actions
    formats = ["CSV...", "Excel (.xlsx)...", "SQLite (.sqlite)...", "DuckDB (.duckdb)..."]
    assert [a.text().replace("&", "") for a in actions] == [*formats, *formats, *formats[1:]]
    ends = []
    for action in actions:
        action.trigger()
        ends.append(done())
    assert ends == ["Exported 3 rows"] * 8 + ["Exported 2 tables"] * 3
    assert "converted_files" not in QSettings().allKeys()  # so uma copia: nada lembrado como o Salvar de um Access

    # pasta sugerida = pasta do banco aberto; resultado SQL = query.csv (nas 4); o banco: o nome do arquivo, sem ser ele
    assert [a[1].parent for a in asked] == [people_db.parent] * 11
    assert [a[1].name for a in asked] == [
        "people.csv", "people.xlsx", "people.sqlite", "people (copy).duckdb", "query.csv", "query.xlsx", "query.sqlite",
        "query.duckdb", "people.xlsx", "people.sqlite", "people (copy).duckdb"]
    assert sorted(p.name for p in people_db.parent.glob("out.*")) == ["out.csv", "out.duckdb", "out.sqlite", "out.xlsx"]
    assert QSettings().value("last_dir") == str(people_db.parent)
    # cada exportacao fecha e apaga o seu dialogo "Export": nenhum fica acumulado na janela
    qtbot.waitUntil(lambda: not window.findChildren(QProgressDialog), timeout=5000)


def test_a_text_cut_in_excel_is_a_warning(qtbot, tmp_path: Path, monkeypatch) -> None:
    import duckdb

    db_file = tmp_path / "long.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        conn.execute("CREATE TABLE t AS SELECT repeat('a', 40000) AS txt")
    win = MainWindow()
    qtbot.addWidget(win)
    win.open_database(db_file)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    monkeypatch.setattr(QFileDialog, "getSaveFileName", lambda *_a: (str(tmp_path / "t.xlsx"), ""))
    win.export_table_actions[1].trigger()
    qtbot.waitUntil(lambda: win._job is None and win.status_label.text().startswith("Exported"), timeout=30000)
    assert win.status_label.text().endswith("t.xlsx (1 text cut at 32,767 characters, the limit of an Excel cell)")
    assert win.status_label.property("alert") == "warning"


def test_schema_all_tables_csv_and_search_result_exports(qtbot, window: MainWindow, people_db: Path, monkeypatch) -> None:
    # Exportar: esquema da tabela (<tabela>_schema), do banco (<banco>_schema), todas as tabelas em CSV (pasta, uma
    # pergunta para os que ja existem) e o resultado da busca em todas as tabelas (<banco>_busca.xlsx)
    import openpyxl

    out_dir = people_db.parent
    asked = []
    monkeypatch.setattr(QFileDialog, "getSaveFileName",
                        lambda *a: asked.append((a[1], Path(a[2]).name)) or (str(out_dir / Path(a[2]).name), ""))
    _select_table(qtbot, window, "people")

    def exported(action) -> None:
        action.trigger()
        qtbot.waitUntil(lambda: window._job is None and window._busy == 0, timeout=30000)

    exported(window.export_table_schema_actions[0])
    exported(window.export_db_schema_actions[1])
    assert asked == [("Current table schema", "people_schema.csv"), ("Database schema", "people_schema.xlsx")]
    assert (out_dir / "people_schema.csv").read_text(encoding="utf-8-sig").splitlines()[:2] == [
        "Column,Type,Nullable", "id,INTEGER,No"]
    book = openpyxl.load_workbook(out_dir / "people_schema.xlsx", read_only=True)
    assert next(book.active.iter_rows(values_only=True)) == ("Table", "Column", "Type", "Nullable")
    book.close()

    folder = out_dir / "all"
    folder.mkdir()
    (folder / "people.csv").write_text("old", encoding="utf-8")
    monkeypatch.setattr(QFileDialog, "getExistingDirectory", lambda *a: str(folder))
    counts = []
    monkeypatch.setattr(window, "ask_overwrite_many", lambda count: counts.append(count) or True)
    exported(window.export_all_csv_action)
    assert counts == [1] and sorted(p.name for p in folder.iterdir()) == ["empty_table.csv", "people.csv"]
    assert (folder / "people.csv").read_text(encoding="utf-8-sig").startswith("id,name,score")

    window.scope_actions["all"].trigger()
    window.search_edit.setText("ana")
    qtbot.waitUntil(lambda: window.found_list.count() == 1 and window._busy == 0, timeout=30000)
    exported(window.export_search_action)
    assert asked[-1] == ("All-tables search result (Excel)", "people_busca.xlsx")
    book = openpyxl.load_workbook(out_dir / "people_busca.xlsx", read_only=True)
    assert book.sheetnames == ["people"]
    assert list(book["people"].iter_rows(values_only=True)) == [("id", "name", "score"), (1, "Ana", 9.5)]
    book.close()


def test_overwrite_many_question_has_the_right_plural(qtbot, window: MainWindow) -> None:
    from PyQt6.QtCore import QTimer
    from PyQt6.QtWidgets import QMessageBox

    seen = []

    def answer() -> None:
        box = QApplication.activeModalWidget()
        seen.append(box.text())
        box.button(QMessageBox.StandardButton.No).click()

    for count in (1, 3):
        QTimer.singleShot(0, answer)
        assert window.ask_overwrite_many(count) is False
    assert seen == ["1 file already exists in this folder. Replace it?", "3 files already exist in this folder. Replace them?"]


@pytest.mark.parametrize(("language", "title", "running"), [("en", "Save", "Saving to people.sqlite"),
                                                            ("es", "Guardar", "Guardando en people.sqlite"),
                                                            ("pt_BR", "Salvar", "Salvando em people.sqlite")])
def test_save_progress_says_saving_not_exporting(qtbot, window: MainWindow, tmp_path: Path, monkeypatch,
                                                 language: str, title: str, running: str) -> None:
    # decisao 10 (01/12, igual nas 4): o progresso de Arquivo > Salvar tem o titulo "Salvar" e "Salvando em
    # {arquivo}", tambem a cada tabela (era "Exportar" / "Exportando para")
    from shared import i18n

    labels = []
    real = QProgressDialog.setLabelText
    monkeypatch.setattr(QProgressDialog, "setLabelText", lambda self, text: labels.append(text) or real(self, text))
    target = tmp_path / "saved" / "people.sqlite"
    target.parent.mkdir()
    monkeypatch.setattr(QFileDialog, "getSaveFileName", lambda *_a: (str(target), ""))
    i18n.set_language(language)
    try:
        assert window.save_database()
        dialog = window.findChild(QProgressDialog)
        assert (dialog.windowTitle(), dialog.labelText()) == (title, running)
        qtbot.waitUntil(lambda: window._job is None, timeout=60000)
        assert target.is_file() and labels and all(text.startswith(f"{running}: ") for text in labels), labels
    finally:
        i18n.set_language("en")


@pytest.mark.skipif(sys.platform != "win32", reason="so o Windows impede trocar um arquivo aberto")
def test_export_over_a_file_open_in_another_program_says_it_without_the_system_text(qtbot, window: MainWindow,
                                                                                    tmp_path: Path, monkeypatch) -> None:
    # decisao 8 (01/12, igual nas 4): destino aberto em outro programa (aqui o proprio teste com ele aberto) mostra na
    # barra a frase do catalogo, sem "[WinError 5] ..."; o texto do sistema vai inteiro para o Log
    target = tmp_path / "people.xlsx"
    target.write_bytes(b"old")
    monkeypatch.setattr(QFileDialog, "getSaveFileName", lambda *_a: (str(target), ""))
    with open(target, "rb"):
        window.export_table_as(".xlsx")
        qtbot.waitUntil(lambda: window._job is None, timeout=60000)
    sentence = "Cannot write the file: it is open in another program or the folder is read-only"
    assert window.status_label.text() == f"Export failed: {sentence}"
    assert window.status_label.property("alert") == "error" and target.read_bytes() == b"old"
    log = window.log_view.toPlainText()
    assert f"Export failed: {sentence}\n" in log and "WinError" in log.split(sentence, 1)[1]


def test_favorite_tables_go_to_the_top_in_alphabetical_order(qtbot, tmp_path: Path) -> None:
    # item 34: clique direito / Exibir (Ctrl+D); "★ " no nome; favoritas no topo, alfabeticas; filtro vale; pelo nome,
    # so na memoria (outro arquivo e F5 mantem; nome ausente nao aparece)
    import duckdb

    first, second = tmp_path / "a.duckdb", tmp_path / "b.duckdb"
    with duckdb.connect(str(first)) as conn:
        for name in ("t_c", "t_a", "t_d", "t_b"):
            conn.execute(f"CREATE TABLE {name} (x INTEGER)")
    with duckdb.connect(str(second)) as conn:
        for name in ("t_b", "other"):
            conn.execute(f"CREATE TABLE {name} (x INTEGER)")
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(first)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)

    def shown() -> list[str]:
        return [win.table_list.topLevelItem(i).text(0) for i in range(win.table_list.topLevelItemCount())]

    assert shown() == ["t_a", "t_b", "t_c", "t_d"] and win.loaded_table[0] == "t_a"
    request = win._table_request
    menu = win.tables_menu("t_d")  # clique direito numa tabela
    assert [a.text() for a in menu.actions()] == ["Add to favorites"]
    menu.actions()[0].trigger()
    win.toggle_favorite("t_b")
    assert shown() == ["★ t_b", "★ t_d", "t_a", "t_c"] and win.table_names() == ["t_b", "t_d", "t_a", "t_c"]
    # a tabela atual continua a atual, sem recarregar a grade
    assert win._table_of(win.table_list.currentItem()) == "t_a" and win._table_request == request
    assert not win.table_load_timer.isActive()
    assert [a.text() for a in win.tables_menu("t_b").actions()] == ["Remove from favorites"]
    assert win.favorite_action.shortcut().toString() == "Ctrl+D"
    win.favorite_action.trigger()  # Exibir > Favoritar ou desfavoritar tabela: a tabela atual
    assert shown() == ["★ t_a", "★ t_b", "★ t_d", "t_c"]
    win.table_filter.setText("d")  # o filtro olha o nome (sem a estrela) e vale para as favoritas
    win._filter_tables_now()
    assert [win.table_list.topLevelItem(i).isHidden() for i in range(4)] == [True, True, False, True]

    win.open_database(second)  # outro arquivo: as favoritas pelo nome; t_a e t_d nao existem nele
    qtbot.waitUntil(lambda: win.current_db_path == second and win.loaded_table is not None and win._busy == 0, timeout=30000)
    assert shown() == ["★ t_b", "other"] and win.loaded_table[0] == "t_b"  # a primeira da lista abre
    win.reload_action.trigger()  # F5 mantem
    qtbot.waitUntil(lambda: win._busy == 0 and win.loaded_table is not None, timeout=30000)
    assert shown() == ["★ t_b", "other"]
    win.release_database()
    win.open_database(first)
    qtbot.waitUntil(lambda: win.current_db_path == first and win.loaded_table is not None and win._busy == 0, timeout=30000)
    assert shown() == ["★ t_a", "★ t_b", "★ t_d", "t_c"]
    assert not [key for key in QSettings().allKeys() if "fav" in key.lower()]  # nada nas configuracoes


def test_data_tab_pages_with_previous_and_next(qtbot, tmp_path: Path) -> None:
    # 13 h): paginas do tamanho de Linhas; ◀ ▶ desabilitados na ponta; ultima pagina incompleta; busca e filtro em
    # todas as paginas; trocar a busca volta a pagina 1; as marcadas no topo de toda pagina
    import duckdb

    db_file = tmp_path / "big.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        conn.execute("CREATE TABLE big AS SELECT i AS id, CASE WHEN i % 2 = 0 THEN 'even' ELSE 'odd' END AS kind"
                     " FROM range(2550) r(i) ORDER BY i")
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(db_file)
    assert win.progress.isVisible()  # abrir o arquivo mostra a espera na hora; tabela e pagina so depois de 1 s
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    previous, following = win.page_buttons
    assert [previous.text(), following.text()] == ["◀", "▶"] and previous.toolTip() == "Previous page"
    _reloaded(qtbot, win, lambda: win.limit_combo.setCurrentIndex(win.limit_combo.findData(1000)))  # 1000 linhas por pagina

    def state() -> tuple[str, str, int, bool, bool]:
        return (win.info_label.text(), win.data_proxy.index(0, 0).data(), win.data_proxy.rowCount(),
                previous.isEnabled(), following.isEnabled())

    assert state() == ("big: rows 1 to 1,000 of 2,550", "0", 1000, False, True)
    # dono 07/12: a outra pagina fica com as larguras da que esta na tela, e a troca rapida nao pisca "Carregando" nem
    # a barra de progresso (so depois de 1 s)
    win.data_table.setColumnWidth(1, 77)
    following.click()
    assert win.info_label.text() == "big: rows 1 to 1,000 of 2,550" and win.progress.isHidden()
    qtbot.waitUntil(lambda: win.loaded_offset == 1000 and win._busy == 0, timeout=30000)
    assert win.data_table.columnWidth(1) == 77
    assert not win.fit_widths  # uma pagina pedida e outra tabela escolhida antes da resposta: a outra tabela se ajusta
    win._reset_view("other")
    assert win.fit_widths
    win._reset_view("big")
    assert state() == ("big: rows 1,001 to 2,000 of 2,550", "1000", 1000, True, True)
    _reloaded(qtbot, win, following.click)
    assert state() == ("big: rows 2,001 to 2,550 of 2,550", "2000", 550, True, False)  # a ultima, incompleta
    win.data_table.setCurrentIndex(win.data_proxy.index(549, 0))  # id 2549
    win.mark_action.trigger()
    _reloaded(qtbot, win, previous.click)
    assert state() == ("big: rows 1,001 to 2,000 of 2,550, 1 marked", "2549", 1001, True, True)  # marcada no topo
    assert win.data_proxy.index(1, 0).data() == "1000"

    win.search_edit.setText("odd")  # busca nova: pagina 1, em todas as paginas
    _reloaded(qtbot, win, win.search_timer.timeout.emit)
    assert state() == ("big: rows 1 to 1,000 of 1,275 found, 1 marked", "2549", 1001, False, True)
    _reloaded(qtbot, win, following.click)
    assert state() == ("big: rows 1,001 to 1,275 of 1,275 found, 1 marked", "2549", 275, True, False)
    _reloaded(qtbot, win, lambda: win.limit_combo.setCurrentIndex(win.limit_combo.findData(100)))  # trocar Linhas tambem volta a pagina 1
    assert state()[0] == "big: rows 1 to 100 of 1,275 found, 1 marked" and not previous.isEnabled()
    win.loading_name, win.fit_widths = "big", False  # fechar o banco no meio da carga: nada do banco fechado sobra
    win._clear_database()
    assert (win.loading_name, win.fit_widths) == ("", True)


def test_scope_change_keeps_the_page_and_the_line_always_names_the_rows_shown(qtbot, tmp_path: Path) -> None:
    # revisao 1.4.1 (achado no Tauri: "linhas 1 a 100" sobre as linhas 101-200): na pagina 2 com a busca vazia, Esta
    # tabela | Todas as tabelas (e o escopo padrao) nao muda nada na tela; com termo, a linha e as linhas sempre batem
    import re

    import duckdb

    db_file = tmp_path / "paged.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        conn.execute("CREATE TABLE big AS SELECT i + 1 AS id, CASE WHEN i < 250 THEN 'low' ELSE 'high' END AS kind"
                     " FROM range(1050) r(i) ORDER BY i")
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(db_file)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    following = win.page_buttons[1]
    _reloaded(qtbot, win, following.click)

    def shown() -> tuple[str, str]:
        return win.info_label.text(), win.data_proxy.index(0, 0).data()

    assert shown() == ("big: rows 101 to 200 of 1,050", "101")
    # 1.5.2 (dono 05/12): o numero da linha continua na pagina seguinte (101, 102...; recomecava em 1), como a linha
    # de baixo diz; as outras grades (Esquema, SQL) contam do 1
    vertical = Qt.Orientation.Vertical
    assert [win.data_proxy.headerData(r, vertical) for r in (0, 1, 99)] == ["101", "102", "200"]
    assert win.schema_proxy.headerData(0, vertical) == "1"
    request = win._table_request
    for action in (win.scope_actions["all"], win.scope_actions["table"], win.default_scope_actions["all"],
                   win.default_scope_actions["table"]):
        action.trigger()
        qtbot.wait(10)
        assert shown() == ("big: rows 101 to 200 of 1,050", "101")
        assert win.data_stack.currentWidget() is win.data_table
    assert win._table_request == request and following.isEnabled()  # nada recarregado: a pagina ficou

    def agree() -> None:
        qtbot.waitUntil(lambda: win._busy == 0 and win.data_stack.currentWidget() is win.data_table
                        and bool(re.search(r"rows ([\d,]+) to", win.info_label.text())), timeout=30000)
        first = re.search(r"rows ([\d,]+) to", win.info_label.text())[1].replace(",", "")
        assert win.data_proxy.index(0, 0).data() == first

    win.search_edit.setText("low")  # com termo: pagina 2 das encontradas, Todas as tabelas (a lista) e de volta
    _reloaded(qtbot, win, win.search_timer.timeout.emit)
    _reloaded(qtbot, win, following.click)
    assert shown() == ("big: rows 101 to 200 of 250 found", "101")
    win.scope_actions["all"].trigger()
    qtbot.waitUntil(lambda: win.found_list.count() == 1 and win._busy == 0, timeout=30000)
    assert win.found_list.item(0).text() == "big (250)"
    win.scope_actions["table"].trigger()
    agree()
    _reloaded(qtbot, win, following.click)
    agree()


def test_marked_rows_stay_on_top_during_other_searches(qtbot, tmp_path: Path, monkeypatch) -> None:
    # item 31, o exemplo do dono: busca kkk, marca 1 de 3; busca jjj (a de kkk no topo), marca 1; busca hhh, marca 1:
    # 3 marcadas no topo, na ordem da tabela
    import csv

    import duckdb

    db_file = tmp_path / "marks.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        conn.execute("CREATE TABLE t AS SELECT i AS id, ['kkk', 'jjj', 'hhh', 'zzz'][i % 4 + 1] AS word"
                     " FROM range(12) r(i) ORDER BY i")
        conn.execute("CREATE TABLE u (x INTEGER)")
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(db_file)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    _select_table(qtbot, win, "t")
    mark = win.table_model.mark_column()
    header = win.data_table.horizontalHeader()
    # caixa de marcar primeiro, estreita, sem titulo, com a dica; as colunas da tabela na ordem
    assert [header.logicalIndex(v) for v in range(3)] == [mark, 0, 1] and win.data_table.columnWidth(mark) < 40
    assert win.table_model.headerData(mark, Qt.Orientation.Horizontal) is None
    assert win.table_model.headerData(mark, Qt.Orientation.Horizontal, Qt.ItemDataRole.ToolTipRole) == "Mark rows"
    assert win.mark_action.shortcut().toString() == "Space"
    assert win.mark_action.shortcutContext() == Qt.ShortcutContext.WidgetWithChildrenShortcut
    assert not win.unmark_all_action.isEnabled() and win.only_marked_box.isHidden()

    def search(text: str) -> list[str]:
        win.search_edit.setText(text)
        _reloaded(qtbot, win, win.search_timer.timeout.emit)
        return _column(win, 0)

    def checked() -> list[bool]:
        proxy = win.data_proxy
        return [proxy.index(r, mark).data(Qt.ItemDataRole.CheckStateRole) == Qt.CheckState.Checked
                for r in range(proxy.rowCount())]

    assert search("kkk") == ["0", "4", "8"]
    assert win.data_proxy.setData(win.data_proxy.index(1, mark), Qt.CheckState.Checked.value,
                                  Qt.ItemDataRole.CheckStateRole)  # clique na caixa
    assert checked() == [False, True, False]
    assert win.info_label.text() == "t: rows 1 to 3 of 3 found, 1 marked" and not win.only_marked_box.isHidden()
    assert search("jjj") == ["4", "1", "5", "9"]
    win.data_table.setCurrentIndex(win.data_proxy.index(2, 0))
    win.mark_action.trigger()  # Espaco / Editar / menu da celula
    assert search("hhh") == ["4", "5", "2", "6", "10"]
    win.data_table.setCurrentIndex(win.data_proxy.index(3, 1))
    win.mark_action.trigger()
    assert search("hhh") == ["4", "5", "6", "2", "10"] and checked() == [True, True, True, False, False]
    assert win.info_label.text() == "t: rows 1 to 3 of 3 found, 3 marked"

    # So as marcadas (caixa ao lado da linha = Exibir > So as linhas marcadas)
    _reloaded(qtbot, win, win.only_marked_box.click)
    assert _column(win, 0) == ["4", "5", "6"] and win.only_marked_action.isChecked()
    assert win.info_label.text() == "t: rows 1 to 3 of 3, 3 marked"

    # copiar a linha nao leva a caixa; exportar: as marcadas, todas as colunas, ordem da tabela, <tabela>_marcadas
    win.data_table.selectRow(0)
    win.copy_row_action.trigger()
    assert QApplication.clipboard().text() == "4\tkkk"
    out = tmp_path / "out.csv"
    asked = []
    monkeypatch.setattr(QFileDialog, "getSaveFileName", lambda *a: asked.append(Path(a[2]).name) or (str(out), ""))
    win.export_marked_actions[0].trigger()
    qtbot.waitUntil(lambda: win._job is None and out.exists(), timeout=30000)
    with open(out, encoding="utf-8-sig", newline="") as handle:
        assert list(csv.reader(handle)) == [["id", "word"], ["4", "kkk"], ["5", "jjj"], ["6", "hhh"]]
    assert asked == ["t_marcadas.csv"]

    # marcas por tabela; "So as marcadas" vale so na tabela em que foi ligado; a coluna oculta "word" (posicao 1)
    # nao esconde a caixa de marcar de "u" (tambem na posicao 1)
    win.set_hidden_columns({"word"})
    _select_table(qtbot, win, "u")
    assert win.marks["t"] and not win.marks.get("u") and win.only_marked_box.isHidden()
    assert not win.only_marked_action.isChecked() and not win.data_table.isColumnHidden(win.table_model.mark_column())
    _select_table(qtbot, win, "t")
    _reloaded(qtbot, win, win.only_marked_box.click)
    # a coluna 1 era a caixa de marcar de "u" (estreita, fixa): em "t" volta a ser uma coluna comum, no lugar dela
    from PyQt6.QtWidgets import QHeaderView

    assert [header.logicalIndex(v) for v in range(3)] == [2, 0, 1]
    assert [header.sectionResizeMode(c) for c in range(3)] == [QHeaderView.ResizeMode.Interactive] * 2 + [
        QHeaderView.ResizeMode.Fixed]
    _reloaded(qtbot, win, win.unmark_all_action.trigger)
    assert _column(win, 0) == ["2", "6", "10"] and not win.only_marked_action.isChecked()
    assert win.only_marked_box.isHidden() and not win.export_marked_actions[0].isEnabled()

    # reabrir (F5) limpa as marcas
    win.data_table.setCurrentIndex(win.data_proxy.index(0, 0))
    win.mark_action.trigger()
    assert win.marks["t"]
    win.reload_action.trigger()
    qtbot.waitUntil(lambda: win._busy == 0 and win.loaded_table is not None, timeout=30000)
    assert win.marks.get("t", set()) == set() and win.table_model.marks == set()


def test_terms_tab_lists_hits_in_list_order_copies_and_reports(qtbot, tmp_path: Path, monkeypatch) -> None:
    # item 32: lista colada, Valor inteiro, Todas as tabelas; tabelas com acerto, grade, nao encontrados, copiar,
    # relatorio
    import duckdb
    import openpyxl

    db_file = tmp_path / "pts.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        conn.execute("CREATE TABLE pts (RTUNO INTEGER, PNTNO INTEGER, SUBNAM VARCHAR, PNTNAM VARCHAR)")
        conn.execute("INSERT INTO pts VALUES (50, 238, 'U9A', ' GENERADOR CGS '), (50, 242, 'U9A', 'turbina cgi'),"
                     " (51, 7, 'U18A', 'Generador cgs x'), (52, 8, 'u9a', NULL)")
        conn.execute("CREATE TABLE other AS SELECT * FROM (VALUES ('turbina CGI'), ('nada')) v(txt)")
        conn.execute("CREATE TABLE blank (txt VARCHAR)")
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(db_file)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    # Executar do SQL (botao e menu): desligado com a caixa vazia, como no Tauri (auditoria 1.5.1: o botao ficava ligado)
    assert (win.sql_run_button.isEnabled(), win.run_sql_action.isEnabled()) == (False, False)
    win.sql_edit.setPlainText("SELECT 1")
    assert (win.sql_run_button.isEnabled(), win.run_sql_action.isEnabled()) == (True, True)
    win.sql_edit.setPlainText("  \n")
    assert (win.sql_run_button.isEnabled(), win.run_sql_action.isEnabled()) == (False, False)
    assert win.tabs.tabText(3) == "Advanced Search"
    win.terms_tab_action.trigger()
    assert win.tabs.currentWidget() is win.terms_page
    # dono 10/12: Ctrl+Enter (e Ctrl+Return) so na caixa do SQL; Pesquisar termos sem atalho; no caminho ele nao faz o Enter
    assert [k.toString() for k in win.run_sql_action.shortcuts()] == ["Ctrl+Enter", "Ctrl+Return"] and not win.run_terms_action.shortcuts() and win.run_sql_action.shortcutContext() == Qt.ShortcutContext.WidgetWithChildrenShortcut
    with qtbot.assertNotEmitted(win.path_edit.returnPressed):
        qtbot.keyClick(win.path_edit, Qt.Key.Key_Return, Qt.KeyboardModifier.ControlModifier)
    assert not win.run_sql_action.isEnabled() and not win.run_terms_action.isEnabled()  # caixa vazia
    win.terms_edit.setPlainText("PNTNAM\nu9a\n\n turbina cgi \nU9A\n")
    assert win.terms_count.text() == "5 input lines · Exact · All tables"  # as linhas da caixa, a em branco e a repetida incluidas (BRIEF 22)
    assert win.run_terms_action.isEnabled() and win.terms_run_button.isEnabled()
    assert win.match_actions["whole"].isChecked() and win.match_actions["whole"].toolTip().startswith("Exact:")
    win.terms_scope_actions["all"].trigger()
    win.run_terms_action.trigger()
    qtbot.waitUntil(lambda: win._job is None and win._busy == 0 and win.terms_model.rowCount() > 0, timeout=30000)

    # cada linha achada conta uma vez (a 242 achada por u9a e por turbina cgi: uma linha so)
    assert [win.terms_found.item(i).text() for i in range(win.terms_found.count())] == ["other (1)", "pts (3)"]
    assert win.terms_summary.text() == "Found (2 of 3 terms): 4 rows in 2 tables (Exact)"
    assert win.not_found_title.text() == "Not found (1)" and win.not_found_edit.toPlainText() == "PNTNAM"
    assert win.not_found_edit.focusPolicy() == Qt.FocusPolicy.StrongFocus  # com dados: selecionavel e copiavel (dono 13/12)
    assert win.terms_found.currentRow() == 0 and win.terms_model.columns == ["txt"]  # a primeira escolhida
    # UI Automation seleciona o item sem torna-lo o atual: a grade segue a selecao
    from PyQt6.QtCore import QItemSelectionModel

    win.terms_found.selectionModel().select(win.terms_found.model().index(1, 0), QItemSelectionModel.SelectionFlag.ClearAndSelect)
    assert win.progress.isHidden() and win.terms_model.columns == ["txt"]  # a grade fica; a espera so depois de 1 s
    win.busy_timer.timeout.emit()
    assert win.terms_info.text() == "Loading pts" and win.progress.isVisible()
    qtbot.waitUntil(lambda: win._busy == 0 and win.terms_model.columns[:1] == ["RTUNO"], timeout=30000)
    proxy = win.terms_proxy
    # so as colunas da tabela (sem Termo: BRIEF 19 d), cada linha uma vez, na ordem do 1o termo que a achou
    assert win.terms_model.columns == ["RTUNO", "PNTNO", "SUBNAM", "PNTNAM"]
    assert [proxy.index(r, 1).data() for r in range(proxy.rowCount())] == ["238", "242", "8"]
    assert win.terms_info.text() == "pts: showing 3 of 3 rows"

    # copiar: as linhas achadas com cabecalho, as colunas da tabela
    clipboard = QApplication.clipboard()
    clipboard.clear()
    win.copy_hits_action.trigger()  # na thread de trabalho (revisao 30/11): espera o texto chegar
    want = ("RTUNO\tPNTNO\tSUBNAM\tPNTNAM\n50\t238\tU9A\t GENERADOR CGS \n50\t242\tU9A\tturbina cgi\n"
            "52\t8\tu9a\t")
    qtbot.waitUntil(lambda: clipboard.text() == want, timeout=30000)
    assert clipboard.text() == want
    assert win.status_label.text() == "Copied 3 rows"  # o aviso ao copiar, como Go e Rust
    win.terms_table.selectRow(1)
    win.copy_row_action.trigger()
    assert clipboard.text() == "50\t242\tU9A\tturbina cgi" and win.status_label.text() == "Copied row"
    win.not_found_copy.click()
    assert clipboard.text() == "PNTNAM" and win.status_label.text() == "Copied 1 term"
    assert win.copy_hits_action in win.terms_table.actions()
    # 1.5.3: o relatorio no menu da celula e a copia com a largura dos submenus da grade (160 px, como as outras 3)
    assert win.terms_table.actions()[-1].menu() is win.terms_cell_menu
    assert win.terms_cell_menu.actions() == win.export_terms_actions and win.terms_cell_menu.minimumWidth() == 160

    # relatorio: Excel ("<banco> - Advanced Search", BRIEF 19 e) e CSV (pasta; os que ja existem: uma pergunta so)
    asked = []
    monkeypatch.setattr(QFileDialog, "getSaveFileName",
                        lambda *a: asked.append(Path(a[2]).name) or (str(tmp_path / "rep.xlsx"), ""))
    win.export_terms_actions[0].trigger()
    qtbot.waitUntil(lambda: win._job is None and (tmp_path / "rep.xlsx").exists(), timeout=30000)
    assert asked == ["pts - Advanced Search.xlsx"]
    book = openpyxl.load_workbook(tmp_path / "rep.xlsx", read_only=True)
    assert book.sheetnames == ["other", "pts"]  # uma aba por tabela, sem "Resultado Filtro" (BRIEF 19 d)
    assert next(book["pts"].values) == ("RTUNO", "PNTNO", "SUBNAM", "PNTNAM")
    book.close()
    # Salvar (BRIEF 22): o botao grava o mesmo relatorio direto em Excel, com o mesmo nome sugerido
    asked.clear()
    monkeypatch.setattr(QFileDialog, "getSaveFileName",
                        lambda *a: asked.append(Path(a[2]).name) or (str(tmp_path / "saved.xlsx"), ""))
    win.terms_save_button.click()
    qtbot.waitUntil(lambda: win._job is None and (tmp_path / "saved.xlsx").exists(), timeout=30000)
    assert asked == ["pts - Advanced Search.xlsx"]
    book = openpyxl.load_workbook(tmp_path / "saved.xlsx", read_only=True)
    assert book.sheetnames == ["other", "pts"] and next(book["pts"].values) == ("RTUNO", "PNTNO", "SUBNAM", "PNTNAM")
    assert sum(1 for _ in book["pts"].values) > 1  # as linhas achadas, nao so o cabecalho
    # exatamente as linhas achadas, na ordem da grade (revisao 1.4.1)
    assert [row[1] for row in book["pts"].values][1:] == [238, 242, 8]
    assert list(book["other"].values) == [("txt",), ("turbina CGI",)]
    book.close()
    folder = tmp_path / "csv"
    folder.mkdir()
    (folder / "pts.csv").write_text("old", encoding="utf-8")
    monkeypatch.setattr(QFileDialog, "getExistingDirectory", lambda *a: str(folder))
    answers = [False, True]
    monkeypatch.setattr(win, "ask_overwrite_many", lambda count: answers.pop(0) if count == 1 else None)
    win.export_terms_actions[1].trigger()
    assert sorted(p.name for p in folder.iterdir()) == ["pts.csv"]  # nao: nada gravado
    win.export_terms_actions[1].trigger()
    qtbot.waitUntil(lambda: win._job is None and len(list(folder.iterdir())) == 2, timeout=30000)
    assert (folder / "pts.csv").read_text(encoding="utf-8-sig").startswith("RTUNO,PNTNO")

    # Configuracoes > Comparacao dos termos: Contem (gravado, ja vale na aba); "cgs" acha 2 linhas em pts
    win.default_match_actions["contains"].trigger()
    assert win.match_actions["contains"].isChecked() and QSettings().value("terms_match") == "contains"
    win.terms_edit.setPlainText("cgs")
    win.run_terms_action.trigger()
    qtbot.waitUntil(lambda: win._job is None and win._busy == 0 and win.terms_result is not None, timeout=30000)
    assert win.terms_summary.text() == "Found (1 of 1 term): 2 rows in 1 table (Contains)"
    assert win.not_found_title.text() == "Not found (0)" and win.not_found_edit.toPlainText() == ""
    # outro arquivo: o resultado sai, a lista colada fica
    win.open_database(db_file)
    qtbot.waitUntil(lambda: win._busy == 0 and win.terms_result is None, timeout=30000)
    assert win.terms_found.count() == 0 and win.terms_edit.toPlainText() == "cgs"
    assert not win.export_terms_actions[0].isEnabled()


def test_terms_grid_and_copy_with_a_table_column_named_like_the_term_column(qtbot, tmp_path: Path) -> None:
    # revisao B2: a coluna "Term" da tabela e uma coluna como as outras (a grade nao tem coluna Termo: BRIEF 19 d)
    import duckdb

    db_file = tmp_path / "g.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        conn.execute('CREATE TABLE g ("Term" VARCHAR, other VARCHAR)')
        conn.execute("INSERT INTO g VALUES ('alpha', 'x'), ('beta', 'alpha')")
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(db_file)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    win.terms_tab_action.trigger()
    win.terms_edit.setPlainText("alpha")
    win.run_terms_action.trigger()
    qtbot.waitUntil(lambda: win._job is None and win._busy == 0 and win.terms_model.rowCount() == 2, timeout=30000)
    assert win.terms_model.columns == ["Term", "other"]
    proxy = win.terms_proxy
    assert [[proxy.index(r, c).data() for c in range(2)] for r in range(2)] == [["alpha", "x"], ["beta", "alpha"]]
    QApplication.clipboard().clear()
    win.copy_hits_action.trigger()  # na thread de trabalho: espera o texto chegar
    qtbot.waitUntil(lambda: QApplication.clipboard().text() == "Term\tother\nalpha\tx\nbeta\talpha", timeout=30000)
    assert QApplication.clipboard().text() == "Term\tother\nalpha\tx\nbeta\talpha"


def test_advanced_search_starts_in_all_tables_whatever_the_data_tab_scope(qtbot, tmp_path: Path) -> None:
    # BRIEF 17: o dono colou do Excel (CRLF) termos que estao em 2 tabelas, com a 1a tabela aberta e a aba Dados em
    # Tabela atual (o padrao), e Pesquisar termos sem mexer em nada nao achava nada (so a 1a tabela era pesquisada)
    import duckdb

    db_file = tmp_path / "plant.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        conn.execute("CREATE TABLE accu AS SELECT 'MEDICION ENERGIA' AS pntnam")
        conn.execute("CREATE TABLE soeqid AS SELECT * FROM (VALUES ('GENERADOR CGS 1'), ('TURBINA CGI 2')) t(pntnam)")
        conn.execute("CREATE TABLE sostat AS SELECT * FROM (VALUES (50, 'GENERADOR CGS 1'), (50, 'TURBINA CGI 2'),"
                     " (50, 'OTRO')) t(rtuno, pntnam)")
    win = MainWindow()
    qtbot.addWidget(win)
    win.default_scope_actions["table"].trigger()  # Configuracoes > Escopo padrao da busca: nao vale para ela
    win.open_database(db_file)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    assert win.loaded_table[0] == "accu" and win.scope_actions["table"].isChecked()
    assert win.terms_scope_actions["all"].isChecked()
    win.terms_edit.setPlainText("GENERADOR CGS 1\r\nTURBINA CGI 2\r\n")
    win.terms_run_button.click()
    qtbot.waitUntil(lambda: win._job is None and win._busy == 0 and win.terms_result is not None, timeout=30000)
    assert [(t, sum(c.values())) for t, c in win.terms_result["hits"]] == [("soeqid", 2), ("sostat", 2)]
    assert win.terms_summary.text() == "Found (2 of 2 terms): 4 rows in 2 tables (Exact)"
    # Tabela atual: o resumo diz onde pesquisou
    win.terms_scope_actions["table"].trigger()
    win.terms_run_button.click()
    qtbot.waitUntil(lambda: win._job is None and win._busy == 0 and win.terms_result is not None, timeout=30000)
    assert win.terms_summary.text() == "Found (0 of 2 terms): 0 rows in 0 tables (only in accu) (Exact)"


def test_export_of_a_subset_asks_whole_table_or_found_rows(qtbot, window: MainWindow, people_db: Path, monkeypatch) -> None:
    # igual nas 4 versoes: a grade mostra parte da tabela (pesquisa ou filtro por valor): "Tabela inteira" ou "So as N
    # linhas encontradas" (Cancelar nao grava)
    import csv

    out = people_db.parent / "found.csv"
    monkeypatch.setattr(QFileDialog, "getSaveFileName", lambda *_a: (str(out), ""))
    _select_table(qtbot, window, "people")
    answers, asked = [], []

    def ask(count: int):
        asked.append(count)
        # a tela muda enquanto a pergunta esta aberta (outro filtro): grava o que a grade contava ao perguntar
        window.filters.append(("id", 99))
        return answers.pop(0)

    monkeypatch.setattr(window, "ask_found_rows", ask)

    def exported() -> list[list[str]]:
        window.status_label.setText("")
        window.export_table_actions[0].trigger()
        qtbot.waitUntil(lambda: window.status_label.text().startswith("Export"), timeout=60000)
        with open(out, encoding="utf-8-sig", newline="") as handle:
            return list(csv.reader(handle))[1:]

    assert len(exported()) == 3 and asked == []  # a grade mostra a tabela toda: nao pergunta
    # so filtro por valor, sem pesquisa: pergunta tambem
    _reloaded(qtbot, window, lambda: window.add_filter("name", "Bruno"))
    answers[:] = [True]
    assert exported() == [["2", "Bruno", ""]] and asked == [1]
    window.filters.clear()
    answers[:] = [False]
    assert len(exported()) == 3 and asked == [1, 1]
    window.filters.clear()
    _reloaded(qtbot, window, window.reload_table)  # a grade volta para a tabela toda
    asked.clear()
    # so pesquisa
    _reloaded(qtbot, window, lambda: window.search_edit.setText("ana"))
    answers[:] = [True]
    assert exported() == [["1", "Ana", "9.5"]] and answers == [] and asked == [1]
    window.filters.clear()
    answers[:] = [False]
    assert len(exported()) == 3
    window.filters.clear()
    answers[:] = [None]  # Cancelar
    out.unlink()
    window.export_table_actions[0].trigger()
    assert not out.exists() and answers == []

    # o texto da pergunta no plural certo: 1 linha
    from PyQt6.QtCore import QTimer

    seen = []

    def answer() -> None:
        box = QApplication.activeModalWidget()
        seen.extend([box.text(), *(b.text() for b in box.buttons())])
        box.reject()

    monkeypatch.undo()
    QTimer.singleShot(0, answer)
    assert window.ask_found_rows(1) is None  # fechar a pergunta = Cancelar
    assert seen[0] == "Export the whole table or only the 1 row found?"
    assert sorted(seen[1:]) == sorted(["Whole table", "Only the 1 row found", "Cancel"])


def _texts(items) -> list[str]:
    return [item.text().replace("&", "") for item in items if item.text()]


def _menu_texts(menu) -> list[str]:
    # textos de um menu e dos submenus, na ordem; cada item aparece uma vez na arvore inteira
    texts = []
    for action in menu.actions():
        if action.menu():
            texts += [action.text().replace("&", "")] + _menu_texts(action.menu())
        elif not action.isSeparator():
            texts.append(action.text().replace("&", ""))
    return texts


def _repeated(texts: list[str]) -> list[str]:
    return sorted({text for text in texts if texts.count(text) > 1})


def test_column_headers_and_table_names_are_not_cut(qtbot, tmp_path: Path) -> None:
    import duckdb

    long_name = "CIM_PROGRESS_START_DATE_" + "x" * 25  # nome mais largo que o conteudo (1, 2, 3)
    table = "RANGER_TABLE_WITH_A_VERY_LONG_NAME_FOR_THE_PANEL_" + "Y" * 30
    # valor de 70 caracteres so na ultima das 99 linhas (alem das que o Qt mede sozinho) e um de 400 (> 1200 px)
    value70 = "SUPERV/CONTR UN PREPARACION DE PARTIDA ACCIONADO COMPLETA LADO B 12345"
    assert len(value70) == 70
    db_file = tmp_path / "wide.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        conn.execute(
            f'CREATE TABLE "{table}" AS SELECT 1 AS A, 2 AS CIM_PROGRESS_START_DATE, 3 AS "{long_name}",'
            f" '{'z' * 400}' AS T, CASE WHEN i = 98 THEN '{value70}' ELSE 'short' END AS PNTNAM"
            " FROM range(99) r(i) ORDER BY i"
        )
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(db_file)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)

    header = win.data_table.horizontalHeader()
    metrics = header.fontMetrics()
    widths = [win.data_table.columnWidth(c) for c in range(5)]
    for column, name in enumerate(win.table_model.columns[:3]):
        # largura da secao >= largura do nome da coluna (o valor 1 e curto: so o nome define a largura)
        assert win.data_table.columnWidth(column) >= metrics.horizontalAdvance(name), name
        # dono 07/12: o lugar da seta em toda coluna da aba Dados, o titulo nunca cortado (dono 10/12: 5 + nome + 14 + a linha)
        assert win.data_table.columnWidth(column) >= metrics.horizontalAdvance(name) + theme.HEADER_X + 14 + 1, name
        assert win.table_model.headerData(column, Qt.Orientation.Horizontal, Qt.ItemDataRole.ToolTipRole).startswith(name)
    for column in (1, -1):  # ordenar e voltar a ordem da tabela: nenhuma largura muda
        _reloaded(qtbot, win, lambda c=column: header.setSortIndicator(c, Qt.SortOrder.AscendingOrder))
        assert [win.data_table.columnWidth(c) for c in range(5)] == widths
    # valor de 70 caracteres inteiro (sem "..."): largura >= texto + margens da celula
    cell_metrics = win.data_table.fontMetrics()
    assert widths[4] >= cell_metrics.horizontalAdvance(value70) + 6
    assert widths[3] == 1200  # so acima de 1200 px corta (texto inteiro na dica)
    assert win.table_list.topLevelItem(0).toolTip(0) == table
    # nome de tabela nunca vira "...": o painel cabe o nome mais longo do DB4 inteiro; acima de 35% da janela,
    # rolagem horizontal na lista (o nome continua inteiro)
    assert win.table_list.textElideMode() == Qt.TextElideMode.ElideNone
    list_metrics = win.table_list.fontMetrics()
    for name in ("RANGER_SOSTAT", "RANGER_SOM_AIN_DAY"):
        assert win.tables_panel_width([name]) >= list_metrics.horizontalAdvance(name) + 40
    qtbot.waitUntil(lambda: win.tables_dock.width() >= round(win.width() * 0.35) - 8, timeout=3000)
    assert list_metrics.horizontalAdvance(table) > win.tables_dock.width()  # nome maior que o limite
    qtbot.waitUntil(lambda: win.table_list.horizontalScrollBar().maximum() > 0, timeout=3000)
    assert win.info_label.toolTip() == win.info_label.text().replace("\u200b", "")  # sem os pontos de quebra


def test_tables_panel_fits_the_name_and_the_rows_column(qtbot, tmp_path: Path, real_font) -> None:
    # PR 32: o painel somava 12 px de margens, mas tem SIDE + 6 (sidebar.py:67): faltavam 6 px
    import duckdb
    from ui.sidebar import tables_drag_width, tables_list_width as fit
    assert [tables_drag_width(w, win) for w, win in ((100, 944), (600, 944), (300, 400))] == [160, 472, 262]  # 14/12
    db_file = tmp_path / "many.duckdb"
    with duckdb.connect(str(db_file)) as conn:  # 60 tabelas: a lista tem barra de rolagem vertical
        for i in range(60):
            conn.execute(f"CREATE TABLE {'RANGER_SOM_AIN_DAY_HISTORY_OF_PLANT_' if i == 0 else 'T'}{i:02} (x INTEGER)")
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(db_file)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    tree = win.table_list
    qtbot.waitUntil(lambda: tree.topLevelItem(0).text(1) != "", timeout=10000)  # contagens chegaram
    needed = win.tables_panel_width(win.table_order)
    assert theme.SIDE + 262 + 2 < needed < round(win.width() * 0.35)  # nem o minimo nem o teto: vale a soma
    qtbot.waitUntil(lambda: abs(win.tables_dock.width() - needed) <= 1, timeout=3000)
    assert tree.verticalScrollBar().isVisible() and tree.horizontalScrollBar().maximum() == 0
    assert tree.header().sectionSize(1) >= max(tree.sizeHintForColumn(1), tree.header().sectionSizeHint(1))  # Linhas inteira
    win.resize(640, win.height())  # 1.5.3 (dono 14/12): janela menor, a lista volta para 262 px..35% (regra das 4)
    qtbot.waitUntil(lambda: win.tables_dock.width() == fit(needed - theme.SIDE - 2, win.width()) + theme.SIDE + 2, timeout=3000)


def test_the_grid_ends_at_its_last_column(qtbot, window: MainWindow) -> None:
    # dono 14/12, como Go, Rust e Zig: depois da ultima coluna so o fundo da lista (sem fundo nem linha de baixo do titulo,
    # listra ou linha), a area da grade igual; a linha que fecha a ultima coluna fica. Escuro: titulo e lista diferem
    _select_table(qtbot, window, "people")
    qtbot.waitUntil(lambda: window.data_proxy.rowCount() >= 2, timeout=10000)
    for dark in (True, False):  # A15: era so o escuro
        theme.apply(dark)
        QApplication.processEvents()
        view, colors, header, rows = window.data_table, theme.COLORS[dark], window.data_table.horizontalHeader(), window.data_table.verticalHeader()
        x = header.length() + 20
        assert x < view.viewport().width()
        title, body = header.grab().toImage(), view.viewport().grab().toImage()
        assert [title.pixelColor(x, y).name() for y in (header.height() // 2, header.height() - 1)] == [colors["list"]] * 2
        tops = [rows.sectionViewportPosition(row) for row in (0, 1)]
        assert [body.pixelColor(*at).name() for at in ((header.length() - 1, tops[0] + 2), (x, tops[0] + 2), (x, tops[1] + 2), (x, tops[1] + rows.sectionSize(1) - 1))] == [colors[k] for k in ("line", "list", "list", "list")]


def test_the_table_list_gives_the_rest_to_the_name_as_go_rust_and_zig(qtbot, window: MainWindow) -> None:
    # 1.5.3: Linhas na largura da contagem e o nome com o resto ate a borda (o Python tinha o nome justo e Linhas larga);
    # nome mais longo que o painel: a coluna na largura dele e rolagem horizontal, nunca cortado
    tree, header = window.table_list, window.table_list.header()
    QApplication.processEvents()
    rows = max(tree.sizeHintForColumn(1), header.sectionSizeHint(1))
    assert (header.sectionSize(1), header.sectionSize(0) + header.sectionSize(1), tree.horizontalScrollBar().maximum()) == (rows, tree.viewport().width(), 0)
    window._fill_tables(["RANGER_" * 12, *window.table_order], window.table_counts)  # o painel nao cresce: so na abertura
    QApplication.processEvents()
    qtbot.waitUntil(lambda: tree.horizontalScrollBar().maximum() > 0, timeout=2000)
    assert header.sectionSize(0) == tree.sizeHintForColumn(0) > tree.viewport().width()


def test_results_of_the_previous_database_are_dropped(qtbot, window: MainWindow, people_db: Path, monkeypatch) -> None:
    # auditoria item 3: consulta pendente do banco A nao pode aparecer depois de abrir o banco B
    import duckdb

    from backend.database_tasks import load_table_payload, open_database

    _select_table(qtbot, window, "people")
    window.sql_edit.setPlainText("SELECT * FROM people")
    window.run_sql()
    qtbot.waitUntil(lambda: window.sql_model.rowCount() == 3, timeout=30000)
    stale_table = (window._table_request, load_table_payload(window.manager, "people"))
    stale_open = (people_db, None, *open_database(people_db), "")  # abertura lenta de A que termina depois de B

    other = people_db.parent / "other.duckdb"
    with duckdb.connect(str(other)) as conn:
        conn.execute("CREATE TABLE b_only AS SELECT 1 AS x")
    monkeypatch.setattr(window.table_load_timer, "start", lambda *_a: None)  # B ainda nao carregou a tabela
    window.open_database(other)
    qtbot.waitUntil(lambda: window.current_db_path == other and window._busy == 0, timeout=30000)

    assert window.sql_model.rowCount() == 0 and window.sql_query is None  # resultado SQL de A some
    window._on_table_loaded(*stale_table)
    assert window.loaded_table is None and window.table_model.rowCount() == 0  # tabela de A descartada
    window._on_database_loaded(0, stale_open)
    assert window.current_db_path == other and window.windowTitle().startswith("other.duckdb")


def test_another_file_starts_without_search_and_with_the_default_scope(qtbot, window: MainWindow, tmp_path: Path):
    # igual nas 4 versoes: a pesquisa "Ana" de A nao roda em B e o filtro "empty" da lista nao esconde a tabela de B
    import duckdb

    other = tmp_path / "other.duckdb"
    with duckdb.connect(str(other)) as conn:
        conn.execute("CREATE TABLE People (name VARCHAR)")
    window.scope_actions["all"].trigger()
    window.search_edit.setText("Ana")
    window.table_filter.setText("empty")
    window.open_database(other)
    qtbot.waitUntil(lambda: window.current_db_path == other and window.loaded_table is not None
                    and window._busy == 0, timeout=30000)

    assert window.search_edit.text() == "" and window.table_filter.text() == ""
    assert window.scope_actions["table"].isChecked() and window.data_stack.currentWidget() is window.data_table
    assert not window.table_list.topLevelItem(0).isHidden() and window.loaded_search == ""


def test_nothing_duplicated(qtbot, points_window: MainWindow) -> None:
    # estado mais cheio da tela: tabela, filtro ativo (botao do filtro + Limpar filtros) e coluna oculta
    win = points_window
    _reloaded(qtbot, win, lambda: win.add_filter("sigla", "U18A"))
    win.set_hidden_columns({"id"})

    buttons = _texts(b for b in win.findChildren(QAbstractButton) if b.isVisible())
    assert _repeated(buttons) == []
    assert buttons.count("Export...") == 1 and buttons.count("Columns") == 1 and buttons.count("Clear filters") == 1
    assert "Open..." in buttons and "Browse..." not in buttons  # linha de cima: Abrir... / Exportar... (BRIEF 14)
    # nenhum item repetido dentro de um menu (os formatos CSV... / Excel (.xlsx)... se repetem em submenus diferentes)
    menus = [a.menu() for a in win.menuBar().actions()]
    while menus:
        menu = menus.pop()
        assert _repeated(_texts(a for a in menu.actions() if not a.isSeparator())) == [], menu.title()
        menus += [a.menu() for a in menu.actions() if a.menu()]
    assert _menu_texts(win.menuBar()).count("Export") == 1
    assert _repeated(_texts(win.data_table.actions())) == []
    assert _repeated(_texts(win.header_menu(0).actions())) == []
    # botao e menu usam a mesma acao (uma acao so, nao duas copias)
    assert win.columns_button.defaultAction() is win.columns_action
    assert win.clear_filters_button.defaultAction() is win.clear_filters_action
    assert win.columns_action in win.header_menu(0).actions()
    win.export_button.click()  # Exportar... abre o mesmo menu de Arquivo > Exportar
    assert win.export_menu.isVisible()
    win.export_menu.close()


# ------------------------------------------------------------ 1.2.0: colunas ocultas e filtro por valor


def _hidden(win: MainWindow) -> list[bool]:
    return [win.data_table.isColumnHidden(c) for c in range(len(win.table_model.columns))]  # sem a caixa de marcar


def _reloaded(qtbot, win: MainWindow, action) -> None:
    request = win._table_request
    action()
    qtbot.waitUntil(lambda: win._table_request > request and win._busy == 0, timeout=30000)


def test_columns_dialog_hides_several_at_once(qtbot, window: MainWindow) -> None:
    _select_table(qtbot, window, "people")
    assert window.columns_button.toolTip() == "Search and export use every column"

    window.columns_button.click()
    dialog = window.findChild(ColumnsDialog)
    assert dialog.windowTitle() == "Columns of people"  # "Colunas de <tabela>" nas 4 versoes
    assert [dialog.list.item(i).text() for i in range(3)] == ["id", "name", "score"]
    dialog.set_all(False)  # "Ocultar todas": vale na hora; a primeira fica (sempre ao menos uma visivel)
    assert _hidden(window) == [False, True, True]
    dialog.list.item(1).setCheckState(Qt.CheckState.Checked)
    dialog.list.item(0).setCheckState(Qt.CheckState.Unchecked)
    dialog.accept()  # Fechar

    assert _hidden(window) == [True, False, True]
    assert window.hidden_columns == {"id", "score"}
    assert window.info_label.text() == "people: rows 1 to 3 of 3"
    assert window.hidden_label.text() == "2 hidden columns" and not window.hidden_label.isHidden()  # barra de baixo
    # a pesquisa continua olhando todas as colunas (7.25 esta na coluna oculta) e exportar leva todas
    window.search_edit.setText("7.25")
    qtbot.waitUntil(lambda: window.data_proxy.rowCount() == 1, timeout=5000)
    assert window.info_label.text() == "people: row 1 of 1 found"
    assert window.manager.select_table("people") == ('SELECT * FROM "people"', [])  # exportar: todas as colunas
    _reloaded(qtbot, window, window.search_edit.clear)

    # recarregar a mesma tabela (limite) mantem; o dialogo abre com o estado atual; "Mostrar todas" volta
    _reloaded(qtbot, window, lambda: window.limit_combo.setCurrentIndex(window.limit_combo.findData(500)))
    assert _hidden(window) == [True, False, True]
    window.choose_columns()
    dialog = [d for d in window.findChildren(ColumnsDialog) if d.isVisible()][-1]
    assert dialog.hidden() == {"id", "score"}
    dialog.set_all(True)
    dialog.accept()
    assert _hidden(window) == [False, False, False]
    assert window.info_label.text() == "people: rows 1 to 3 of 3" and window.hidden_label.isHidden()


def test_columns_dialog_checks_all_selected_rows(qtbot) -> None:
    dialog = ColumnsDialog("t", ["a", "b", "c", "d"], {"d"})
    qtbot.addWidget(dialog)
    for row in (0, 1):
        dialog.list.item(row).setSelected(True)
    dialog.list.item(1).setCheckState(Qt.CheckState.Unchecked)  # desmarcar uma das selecionadas desmarca as duas

    assert dialog.hidden() == {"a", "b", "d"}
    dialog.list.clearSelection()
    dialog.list.item(3).setCheckState(Qt.CheckState.Checked)
    assert dialog.hidden() == {"a", "b"}

    # busca no topo: Mostrar todas so marca as encontradas
    dialog.search.setText("B")
    assert [dialog.list.item(r).isHidden() for r in range(4)] == [True, False, True, True]
    dialog.set_all(True)
    assert dialog.hidden() == {"a"}
    (accents := ColumnsDialog("t", ["TENSÃO_FASE", "CORRENTE"], set(), dialog)).search.setText("fase tensao")  # 1.5.3: a regra da lista de tabelas (palavras, sem acento), como as outras 3
    assert [accents.list.item(r).isHidden() for r in range(2)] == [False, True]


def test_columns_dialog_keeps_one_column_visible(qtbot) -> None:
    # igual nas 4 versoes: nenhum caminho deixa a grade sem colunas
    dialog = ColumnsDialog("t", ["only"], set())
    qtbot.addWidget(dialog)
    dialog.set_all(False)  # "Ocultar todas" numa tabela de uma coluna
    assert dialog.hidden() == set()
    # dono 17/12, como o Go: nome curto, a caixa no minimo (160 + o vao); nome longo, a do nome
    assert (dialog.cell, ColumnsDialog("t", ["X" * 60], set()).cell > COLUMN_CELL_MIN + COLUMN_CELL_GAP) == (COLUMN_CELL_MIN + COLUMN_CELL_GAP, True)

    dialog = ColumnsDialog("t", ["a", "b", "c"], set())
    qtbot.addWidget(dialog)
    dialog.set_all(False)
    assert dialog.hidden() == {"b", "c"}  # a primeira listada fica
    dialog.list.item(0).setCheckState(Qt.CheckState.Unchecked)  # desmarcar a ultima visivel nao vale
    assert dialog.hidden() == {"b", "c"}
    dialog.set_all(True)
    dialog.list.selectAll()
    dialog.list.item(2).setCheckState(Qt.CheckState.Unchecked)  # as tres selecionadas: a desmarcada fica
    assert dialog.hidden() == {"a", "b"}


def test_columns_dialog_grid_is_proportional(qtbot) -> None:
    assert [grid_columns(w, 170) for w in (100, 170, 700, 5000)] == [1, 1, 4, 6]
    parent = QWidget()
    qtbot.addWidget(parent)
    names = ["RTUNO", "PNTNO", "SUBNAM", "PNTNAM", "CTLOPS"] + [f"COL{i:03}" for i in range(118)]  # 123 colunas

    # tamanho padrao do app e maximizada; no Windows (Segoe UI 9) da 4 e 5 colunas, conferido nas capturas
    # !T: The offscreen test platform has a wider fallback font, so the count is checked against the formula
    shown = []
    for size in (QSize(1264, 761), QSize(1920, 1040)):
        parent.resize(size)
        dialog = ColumnsDialog("t", names, set(), parent)
        dialog.show()
        qtbot.waitExposed(dialog)
        assert 420 <= dialog.width() <= 900 and dialog.width() == min(900, round(size.width() * 0.65))
        assert dialog.height() <= round(size.height() * 0.7)
        assert dialog.columns_shown == grid_columns(dialog.available_width(), dialog.cell)
        assert dialog.available_width() <= dialog.list.viewport().width() - 4  # cabe com ou sem barra vertical
        shown.append(dialog.columns_shown)
        assert dialog.list.font().pointSizeF() == QApplication.font().pointSizeF()  # fonte base, nao encolhe
        assert dialog.list.horizontalScrollBarPolicy() == Qt.ScrollBarPolicy.ScrollBarAlwaysOff
        dialog.close()
    assert shown[0] <= shown[1]

    dialog = ColumnsDialog("t", names, set(), parent)
    dialog.show()
    dialog.resize(420, 400)  # redimensionar recalcula a grade
    qtbot.waitUntil(lambda: dialog.columns_shown <= 2, timeout=2000)
    dialog.close()


def _header_action(win: MainWindow, column: int, text: str, view=None):
    return next(a for a in win.header_menu(column, view).actions() if a.text() == text)


def test_header_menu_fits_hides_and_shows_columns(qtbot, window: MainWindow) -> None:
    _select_table(qtbot, window, "people")
    menu = window.header_menu(2)
    assert [a.text() for a in menu.actions() if not a.isSeparator()] == [
        "Size column to fit", "Size all columns to fit", "Hide this column", "Columns", "Show all columns",
        "id", "name", "score",
    ]
    assert all(a.isCheckable() and a.isChecked() for a in menu.actions()[-3:])  # marca = visivel
    assert not _header_action(window, -1, "Size column to fit").isEnabled()  # clique fora de uma coluna
    assert not _header_action(window, -1, "Hide this column").isEnabled()
    assert not _header_action(window, 2, "Show all columns").isEnabled()  # nenhuma oculta (igual nas 4)

    # ajustar uma e todas: largura volta ao texto mais longo; a ordenacao escolhida fica
    table = window.data_table
    fitted = [table.columnWidth(c) for c in range(2)]
    # a mais estreita que o cabecalho aceita (20 px no Windows; 38 no Linux, pela fonte/estilo: revisao 1.4.1), sempre
    # menor que a ajustada, senao ajustar nao provaria nada
    narrow = max(20, table.horizontalHeader().minimumSectionSize())
    # 1.5.2: com as colunas justas a de "id" pode ter a propria largura minima; a de "name" e a de "id" com a seta
    # (ordenada, logo abaixo) sao as que provam o ajuste
    assert narrow <= fitted[0] and narrow < fitted[1]
    window.data_table.sortByColumn(0, Qt.SortOrder.DescendingOrder)
    table.setColumnWidth(0, narrow)
    table.setColumnWidth(1, narrow)
    # dono 07/12: o lugar da seta em toda coluna, ajustar da a mesma largura com e sem ordem; 10/12: "id" + 5 + 14 + a linha
    with_arrow = table.horizontalHeader().fontMetrics().horizontalAdvance("id") + theme.HEADER_X + 14 + 1
    expected_id = max(with_arrow, narrow)
    assert expected_id == fitted[0] and (with_arrow > narrow if sys.platform == "win32" else expected_id >= with_arrow)
    _header_action(window, 0, "Size column to fit").trigger()
    assert [table.columnWidth(c) for c in range(2)] == [expected_id, narrow]
    _header_action(window, 0, "Size all columns to fit").trigger()
    assert [table.columnWidth(c) for c in range(2)] == [expected_id, fitted[1]]
    assert _column(window, 0) == ["10", "2", "1"]

    # a lista alterna; ocultar desta coluna; a ultima visivel nao pode sair
    _header_action(window, 0, "score").trigger()
    assert _hidden(window) == [False, False, True]
    assert window.hidden_label.text() == "1 hidden column"
    _header_action(window, 0, "Hide this column").trigger()
    assert _hidden(window) == [True, False, True]
    assert not _header_action(window, 1, "name").isEnabled()
    assert not _header_action(window, 1, "Hide this column").isEnabled()
    assert _header_action(window, 1, "Show all columns").isEnabled()
    _header_action(window, 1, "id").trigger()  # clicar numa oculta mostra de novo
    assert _hidden(window) == [False, False, True]
    _header_action(window, 0, "Show all columns").trigger()
    assert _hidden(window) == [False, False, False]

    window.set_hidden_columns({"name"})
    _select_table(qtbot, window, "empty_table")  # trocar de tabela mostra todas (nada vai para disco)
    assert window.hidden_columns == set() and _hidden(window) == [False, False]


def test_header_right_click_still_works_after_gc(window: MainWindow) -> None:
    # 1.3.0: a conexao do clique direito segurava o proprio cabecalho; depois de um gc.collect() o menu sumia ou o
    # app caia (access violation) no clique direito
    import gc

    from PyQt6.QtCore import QPoint
    from PyQt6.QtWidgets import QMenu

    gc.collect()
    for view in (window.data_table, window.schema_table, window.sql_table, window.terms_table):  # dono 14/12: toda grade
        view.horizontalHeader().customContextMenuRequested.emit(QPoint(5, 5))
        menus = [m for m in window.findChildren(QMenu) if m.isVisible()]
        assert len(menus) == (1 if view.model().sourceModel().columns else 0)  # grade sem colunas (SQL vazio): sem menu
        for menu in menus:
            assert window.columns_action.text() in [a.text() for a in menu.actions()]  # Colunas... em toda grade
            menu.close()


def test_sql_header_menu_hides_until_the_next_query(qtbot, window: MainWindow) -> None:
    window.sql_edit.setPlainText("SELECT id, name FROM people")
    window.run_sql()
    qtbot.waitUntil(lambda: window.sql_model.rowCount() == 3, timeout=30000)
    texts = [a.text() for a in window.header_menu(0, window.sql_table).actions() if not a.isSeparator()]
    assert texts == ["Size column to fit", "Size all columns to fit", "Hide this column", "Columns", "Show all columns",
                     "id", "name"]  # dono 14/12: o menu inteiro em toda grade (era sem "Colunas")

    window.schema_table.setColumnHidden(1, True)  # Schema: outra pagina, ordem ou filtro da mesma tabela o mantem (14/12)
    with qtbot.waitSignal(window.data_proxy.modelReset, timeout=30000):
        window.reload_table()
    assert window.schema_table.isColumnHidden(1)
    window.tabs.setCurrentWidget(window.sql_page)  # a barra de baixo conta as ocultas da grade na tela
    _header_action(window, 0, "id", window.sql_table).trigger()
    assert window.sql_table.isColumnHidden(0) and not window.sql_table.isColumnHidden(1)
    assert window.hidden_label.text() == "1 hidden column"
    window.run_sql()
    qtbot.waitUntil(lambda: not window.sql_table.isColumnHidden(0) and window.hidden_label.text() == "", timeout=30000)
    with qtbot.waitSignal(window.data_proxy.modelReset, timeout=30000):
        window.reload_action.trigger()  # F5 (o mesmo arquivo): o Schema fica com as ocultas, como a aba Dados (as 4)
    assert window.schema_table.isColumnHidden(1)
    window.language_actions["en"].trigger()  # o idioma que ja esta: nada se refaz
    assert window.schema_table.isColumnHidden(1)


def test_rows_limit_keeps_the_hidden_columns_and_widths_of_the_advanced_search_grid(qtbot, window: MainWindow) -> None:
    # CHANGELOG 1.5.3: cada grade fica com as ocultas e as larguras ate mostrar outra tabela; Linhas refazia a grade da
    # Pesquisa Avancada do zero (auditoria 15/12)
    window.terms_scope_actions["all"].setChecked(True)
    window.terms_edit.setPlainText("Ana")
    window.run_terms()
    qtbot.waitUntil(lambda: window.terms_model.rowCount() == 1 and not window.terms_loading, timeout=30000)
    view = window.terms_table
    view.setColumnWidth(0, 91)
    view.setColumnHidden(1, True)
    window.limit_combo.setCurrentIndex(window.limit_combo.currentIndex() + 1)
    assert window.terms_loading == "people"
    qtbot.waitUntil(lambda: not window.terms_loading, timeout=30000)
    assert (view.isColumnHidden(1), view.columnWidth(0)) == (True, 91)


def test_advanced_search_table_and_back_before_it_arrives_starts_over(qtbot, people_db: Path) -> None:
    # revisao 15/12 (A35): A, B e A de novo antes de B chegar: a grade de A volta com todas as colunas, como o Zig
    import duckdb
    from ui.main_window import MainWindow

    with duckdb.connect(str(people_db)) as conn:
        conn.execute("INSERT INTO empty_table VALUES (1, 'Ana')")  # o termo nas duas tabelas
    win = MainWindow()
    qtbot.addWidget(win)
    win.open_database(people_db)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    win.terms_scope_actions["all"].setChecked(True)
    win.terms_edit.setPlainText("Ana")
    win.run_terms()
    qtbot.waitUntil(lambda: bool(win.terms_shown) and not win.terms_loading, timeout=30000)
    first = win.terms_shown
    win.terms_table.setColumnHidden(1, True)
    win._show_term_table("people" if first == "empty_table" else "empty_table")
    win._show_term_table(first)
    qtbot.waitUntil(lambda: not win.terms_loading, timeout=30000)
    assert not win.terms_table.isColumnHidden(1)


def test_click_on_the_open_table_does_nothing(window: MainWindow) -> None:
    # dono 15/12 ("programacao basica"): clicar na tabela que ja esta aberta nao faz nada, nas 4
    from PyQt6.QtTest import QTest

    window.set_hidden_columns({"label"})
    before = window._table_request
    rect = window.table_list.visualItemRect(window.table_list.currentItem())
    QTest.mouseClick(window.table_list.viewport(), Qt.MouseButton.LeftButton, pos=rect.center())
    assert (window._table_request, window.table_load_timer.isActive(), window.hidden_columns) == (before, False, {"label"})


def test_click_on_a_table_that_failed_to_load_tries_it_again(qtbot, window: MainWindow, monkeypatch) -> None:
    # revisao 15/12: a tabela que falhou ao carregar tenta de novo no clique, como o Zig (a lista volta para a da tela)
    import ui.data_tab as data_tab
    from PyQt6.QtTest import QTest

    def click(name: str) -> None:
        rect = window.table_list.visualItemRect(window._table_item(name))
        QTest.mouseClick(window.table_list.viewport(), Qt.MouseButton.LeftButton, pos=rect.center())

    def locked(*_args, **_kwargs):
        raise RuntimeError("locked")

    # revisao 16/12: a tabela da grade fica com o filtro, as ocultas e a ordem que o clique na outra tirou, como o Zig
    shown = window.loaded_table[0]
    window.set_hidden_columns({"label"})
    window.filters.append(("label", "x"))
    window.data_sort = ("label", True)
    real, before = data_tab.load_table_payload, window._table_request
    monkeypatch.setattr(data_tab, "load_table_payload", locked)
    click("people")
    qtbot.waitUntil(lambda: window._table_request == before + 1 and window._busy == 0, timeout=30000)
    kept = (window.filters, window.hidden_columns, window.data_sort, window._table_of(window.table_list.currentItem()), window.fit_widths)
    assert kept == ([("label", "x")], {"label"}, ("label", True), shown, False)
    monkeypatch.setattr(data_tab, "load_table_payload", real)
    click("people")
    qtbot.waitUntil(lambda: window.loaded_table[0] == "people", timeout=5000)


def test_failed_reload_of_the_table_on_screen_goes_back_to_its_rows(qtbot, window: MainWindow, monkeypatch) -> None:
    # PR 35: a ordem e a pesquisa da mesma tabela que falham voltam para as das linhas da tela (a caixa tambem), as 4
    import ui.data_tab as data_tab

    def locked(*_args, **_kwargs):
        raise RuntimeError("locked")

    window.scope_actions["table"].setChecked(True)
    monkeypatch.setattr(data_tab, "load_table_payload", locked)
    before = window._table_request
    window.data_sort = ("label", True)
    window.search_edit.setText("zz")
    window._search_now()
    qtbot.waitUntil(lambda: window._table_request == before + 1 and window._busy == 0, timeout=30000)
    assert (window.data_sort, window.search_edit.text(), window.filters) == (None, "", [])


def test_failed_reload_under_the_all_tables_list_keeps_the_term(qtbot, window: MainWindow, monkeypatch) -> None:
    # revisao 16/12: em Todas as tabelas com termo a caixa e da lista; a recarga da tabela que falha nao a troca
    import ui.data_tab as data_tab

    monkeypatch.setattr(data_tab, "load_table_payload", lambda *_a, **_k: (_ for _ in ()).throw(RuntimeError("locked")))
    window.scope_actions["all"].setChecked(True)
    window.search_edit.blockSignals(True)
    window.search_edit.setText("zz")
    window.search_edit.blockSignals(False)
    before = window._table_request
    window.reload_table()
    qtbot.waitUntil(lambda: window._table_request == before + 1 and window._busy == 0, timeout=30000)
    assert window.search_edit.text() == "zz"


def test_a_table_of_the_all_tables_list_that_fails_to_open_brings_the_list_back(qtbot, people_db: Path, monkeypatch) -> None:
    # spec A46 R4-3, como Rust 22a5718 e Zig: a tabela da lista que falha ao abrir (a da tela, com o termo da lista, ou
    # outra): Todas as tabelas, a caixa e a lista de novo, sem a seta (ficava em Tabela atual sem a lista, e com a seta na
    # da tela), e o clique tenta de novo; a que abriu e depois falha numa recarga (a ordem) fica com a seta, as 4
    import duckdb
    import ui.data_tab as data_tab

    with duckdb.connect(str(people_db)) as conn:
        conn.execute("INSERT INTO empty_table VALUES (1, 'Ana')")  # o termo nas duas tabelas
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(people_db)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    real, fails = data_tab.load_table_payload, [lambda _sort: False]

    def load(*args):  # o 9o argumento e a ordem pedida
        if fails[0](args[8]):
            raise RuntimeError("locked")
        return real(*args)

    monkeypatch.setattr(data_tab, "load_table_payload", load)
    win.scope_actions["table"].trigger()
    win.search_edit.setText("Ana")
    _reloaded(qtbot, win, win._search_now)  # a tabela da tela com o termo da lista
    win.scope_actions["all"].trigger()
    qtbot.waitUntil(lambda: win.found_list.count() == 2 and win._busy == 0, timeout=30000)

    def state() -> tuple:
        shown = win.data_stack.currentWidget() is win.found_list
        return win.scope_actions["all"].isChecked(), win.search_edit.text(), shown, win.found_list.count(), win.back_button.isVisible()

    fails[0] = lambda _sort: True
    for row in range(2):  # a da tela e a outra
        _reloaded(qtbot, win, lambda r=row: win.found_list.itemClicked.emit(win.found_list.item(r)))
        assert state() == (True, "Ana", True, 2, False), row
    fails[0] = lambda sort: sort is not None
    _reloaded(qtbot, win, lambda: win.found_list.itemClicked.emit(win.found_list.item(1)))
    assert win.back_button.isVisible()
    header = win.data_table.horizontalHeader()
    _reloaded(qtbot, win, lambda: header.setSortIndicator(win.table_model.columns.index("name"), Qt.SortOrder.AscendingOrder))
    assert state() == (False, "Ana", False, 0, True)


def test_failed_reload_after_another_rows_brings_rows_back_to_the_rows_on_screen(qtbot, tmp_path: Path, monkeypatch) -> None:
    # revisao 16/12 (OC-2, as 4): outro Linhas cuja recarga falha volta Linhas (e Exibir > Linhas) ao das linhas da
    # tela; a proxima pagina anda o tamanho delas e nao pula linhas
    import duckdb
    import ui.data_tab as data_tab

    db_file = tmp_path / "big.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        conn.execute("CREATE TABLE big AS SELECT i AS id FROM range(250) r(i) ORDER BY i")
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(db_file)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    _reloaded(qtbot, win, win.page_buttons[1].click)
    real = data_tab.load_table_payload
    monkeypatch.setattr(data_tab, "load_table_payload", lambda *_a, **_k: (_ for _ in ()).throw(RuntimeError("locked")))
    _reloaded(qtbot, win, win.rows_actions[win.limit_combo.findData(500)].trigger)  # Exibir > Linhas > 500
    assert (win.limit_combo.currentData(), win.rows_actions[win.limit_combo.findData(100)].isChecked(), win.page_offset) == (100, True, 100)
    monkeypatch.setattr(data_tab, "load_table_payload", real)
    _reloaded(qtbot, win, win.page_buttons[1].click)
    assert win.info_label.text() == "big: rows 201 to 250 of 250"


def test_next_page_right_after_a_resize_in_fit_to_window_skips_no_row(qtbot, tmp_path: Path) -> None:
    # PR 35 (A, as 4): em Ajustar a janela, o ▶ logo depois de outra altura da grade (antes da recarga de 150 ms)
    # andava as linhas que cabem agora e pulava linhas; o passo e a pagina da tela, a partir da 1a linha dela
    import duckdb

    db_file = tmp_path / "big.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        conn.execute("CREATE TABLE big AS SELECT i AS id FROM range(250) r(i) ORDER BY i")
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(db_file)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    _reloaded(qtbot, win, lambda: win.limit_combo.setCurrentIndex(win.limit_combo.findData(0)))
    shown = win.data_rows
    win.resize(win.width(), win.height() + 4 * win.data_table.verticalHeader().defaultSectionSize())
    QApplication.processEvents()
    assert win.fit_timer.isActive() and win._page_rows(win.data_table) > shown
    win.fit_timer.stop()  # o clique chega antes da recarga
    _reloaded(qtbot, win, win.page_buttons[1].click)
    assert (win.loaded_offset, win.info_label.text().split(":")[1].split()[1]) == (shown, str(shown + 1))
    # o ◀ com a grade menor (antes da recarga): termina logo antes da 1a linha da tela, com as linhas que cabem agora
    win.resize(win.width(), win.height() - 8 * win.data_table.verticalHeader().defaultSectionSize())
    QApplication.processEvents()
    fits = win._page_rows(win.data_table)
    assert win.fit_timer.isActive() and fits < win.loaded_page
    win.fit_timer.stop()
    _reloaded(qtbot, win, win.page_buttons[0].click)
    assert (win.loaded_offset, win.loaded_offset + win.loaded_page) == (shown - fits, shown)


def test_f5_when_the_open_table_fails_a_click_on_it_tries_it_again(qtbot, window: MainWindow, monkeypatch) -> None:
    # revisao 16/12 (Opus, MiniMax): F5 com a tabela aberta que agora falha: as linhas do banco anterior saem e nenhuma
    # fica escolhida, entao o clique nela tenta de novo, como G, R e Z (ficava escolhida com as linhas velhas)
    import ui.data_tab as data_tab
    from PyQt6.QtTest import QTest

    def locked(*_args, **_kwargs):
        raise RuntimeError("locked")

    shown, real, before = window.loaded_table[0], data_tab.load_table_payload, window._table_request
    monkeypatch.setattr(data_tab, "load_table_payload", locked)
    window.open_database(window.current_db_path)
    qtbot.waitUntil(lambda: window._table_request > before + 1 and window._busy == 0 and window.loaded_table is None, timeout=30000)
    assert (window.table_list.currentItem(), window.table_model.rowCount()) == (None, 0)
    assert not window.columns_action.isEnabled() and not window.mark_action.isEnabled()  # PR 35: sem tabela na grade
    monkeypatch.setattr(data_tab, "load_table_payload", real)
    rect = window.table_list.visualItemRect(window._table_item(shown))
    QTest.mouseClick(window.table_list.viewport(), Qt.MouseButton.LeftButton, pos=rect.center())
    qtbot.waitUntil(lambda: window.loaded_table is not None and window.loaded_table[0] == shown, timeout=5000)


def test_advanced_search_table_that_fails_goes_back_to_the_one_on_screen(qtbot, people_db: Path, monkeypatch) -> None:
    # revisao 16/12: a tabela da Pesquisa Avancada que falha: a lista volta para a da grade (outro Linhas fica com a
    # grade dela) e o clique na que falhou tenta de novo, como a aba Dados e o Zig
    import duckdb
    from ui.main_window import MainWindow

    with duckdb.connect(str(people_db)) as conn:
        conn.execute("INSERT INTO empty_table VALUES (1, 'Ana')")  # o termo nas duas tabelas
    win = MainWindow()
    qtbot.addWidget(win)
    win.open_database(people_db)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    win.terms_scope_actions["all"].setChecked(True)
    win.terms_edit.setPlainText("Ana")
    win.run_terms()
    qtbot.waitUntil(lambda: bool(win.terms_shown) and not win.terms_loading, timeout=30000)
    first = win.terms_shown
    other = "people" if first == "empty_table" else "empty_table"
    item = {win.terms_found.item(i).data(Qt.ItemDataRole.UserRole): win.terms_found.item(i) for i in range(win.terms_found.count())}
    win.terms_table.setColumnHidden(1, True)
    real = win.manager.fetch_rows
    monkeypatch.setattr(win.manager, "fetch_rows", lambda *_args, **_kwargs: (_ for _ in ()).throw(RuntimeError("locked")))
    win.terms_found.setCurrentItem(item[other])
    qtbot.waitUntil(lambda: not win.terms_loading and win._busy == 0, timeout=30000)
    assert win._term_table() == first
    monkeypatch.setattr(win.manager, "fetch_rows", real)
    win._show_term_table(first)  # outro Linhas: a mesma grade
    qtbot.waitUntil(lambda: not win.terms_loading and win._busy == 0, timeout=30000)
    assert win.terms_table.isColumnHidden(1)
    win.terms_found.setCurrentItem(item[other])
    qtbot.waitUntil(lambda: win.terms_shown == other, timeout=30000)


def test_rows_fit_to_window_follows_the_grid_and_the_default_comes_from_preferences(qtbot, window: MainWindow) -> None:
    # dono 15/12 (1.5.4): Linhas 50 e Ajustar a janela (as linhas que cabem inteiras na grade, que seguem a altura
    # dela); o padrao vem de Preferencias > Geral, 100 sem nada gravado
    view = window.data_table
    assert window.default_rows() == 100 and window.limit_combo.currentData() == 100
    _reloaded(qtbot, window, lambda: window.limit_combo.setCurrentIndex(window.limit_combo.findData(0)))
    assert window.data_rows == max(1, view.viewport().height() // view.verticalHeader().defaultSectionSize())
    before = window.data_rows
    window.resize(window.width(), window.height() + 4 * view.verticalHeader().defaultSectionSize())
    qtbot.waitUntil(lambda: window.data_rows > before and window._busy == 0, timeout=5000)
    window.set_default_rows(50)
    assert (window.default_rows(), window.limit_combo.currentData(), window.data_rows) == (50, 50, 50)


def test_view_columns_only_on_the_data_tab(window: MainWindow) -> None:
    # dono 15/12: Exibir > Colunas... so na aba Dados, como o Go (as outras grades: clique direito no titulo)
    assert window.columns_action.isEnabled()
    for page in (window.schema_table, window.sql_page, window.terms_page):
        window.tabs.setCurrentWidget(page)
        assert not window.columns_action.isEnabled(), page
    window.tabs.setCurrentWidget(window.data_page)
    assert window.columns_action.isEnabled()


def test_f5_with_changed_columns_keeps_the_width_of_a_hidden_schema_column(window: MainWindow) -> None:
    # 1.5.3 (05f5fb9): a coluna oculta mede 0; o F5 com outras colunas no arquivo gravava 0 e, mostrada de novo, ela
    # ficava com 0 px (auditoria 15/12)
    from backend.database_tasks import load_table_payload

    view = window.schema_table
    view.setColumnWidth(1, 123)
    view.setColumnWidth(2, 77)
    view.setColumnHidden(2, True)
    payload = load_table_payload(window.manager, window.loaded_table[0])
    payload["schema"] = [*payload["schema"], {**payload["schema"][0], "column_name": "added"}]  # a tabela mudou
    window._on_table_loaded(window._table_request, (False, payload))
    assert view.isColumnHidden(2) and view.columnWidth(1) == 123 and view.model().rowCount() == len(payload["schema"])
    window._set_hidden(view, set())  # Mostrar todas
    assert view.columnWidth(2) == 77


def test_another_table_and_back_before_it_arrives_starts_the_schema_over(qtbot, window: MainWindow) -> None:
    # revisao 15/12 (A31): A, B e A de novo antes de B chegar: o Schema de A volta com todas as colunas, como G, R e Z.
    # PR 35: os dois pedidos saem de verdade (sem os 150 ms da lista), e a resposta de B, velha, nao troca A
    first = window.loaded_table[0]
    window._set_hidden(window.schema_table, {window.schema_table.model().sourceModel().columns[1]})
    window.on_table_selected("people" if first != "people" else "empty_table")
    window._start_table_worker()
    window.on_table_selected(first)
    window._start_table_worker()
    qtbot.waitUntil(lambda: window._busy == 0, timeout=30000)
    assert window.loaded_table[0] == first and window._hidden_of(window.schema_table) == set()


@pytest.fixture
def points_window(qtbot, tmp_path: Path) -> MainWindow:
    # 300 linhas, 100 carregadas: as 50 de sigla U18A ficam alem do limite "Rows"
    import duckdb

    db_file = tmp_path / "points.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        conn.execute(
            "CREATE TABLE points AS SELECT i AS id, CASE WHEN i < 250 THEN 'U9A' ELSE 'U18A' END AS sigla,"
            " CASE WHEN i % 2 = 0 THEN NULL ELSE 'it''s' END AS obs FROM range(300) t(i) ORDER BY i"
        )
        conn.execute("CREATE TABLE other (x INTEGER)")
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(db_file)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    _select_table(qtbot, win, "points")
    return win


def _chips(win: MainWindow) -> list[str]:
    # rotulo e botoes dos filtros (o Limpar filtros fica no fim da mesma linha)
    layout = win.filter_chips
    widgets = [layout.itemAt(i).widget() for i in range(layout.count())]
    assert widgets[-1] is win.clear_filters_button
    return [widget.text() for widget in widgets[:-1]]


def test_right_click_filter_runs_in_the_database(qtbot, points_window: MainWindow) -> None:
    win = points_window
    assert win.info_label.text() == "points: rows 1 to 100 of 300"
    menu = [a.text() for a in win.data_table.actions() if not a.isSeparator()]
    assert menu[:2] == ["&Filter by this value", "C&lear filters"] and "&Copy value" in menu
    assert not win.clear_filters_action.isEnabled() and win.filters_bar.isHidden()

    # U18A nao esta nas 100 linhas carregadas: o filtro vai na consulta e acha as 50
    _reloaded(qtbot, win, lambda: win.add_filter("sigla", "U18A"))
    assert win.info_label.text() == "points: rows 1 to 50 of 50 found"
    assert set(_column(win, 1)) == {"U18A"}
    assert _chips(win) == ["Filter:", "sigla = 'U18A'  ×"]

    # clique direito na celula: a celula atual (NULL) vira "obs IS NULL" e soma com o primeiro filtro
    win.data_table.setCurrentIndex(win.data_proxy.index(0, 2))
    _reloaded(qtbot, win, win.filter_value_action.trigger)
    assert win.filters == [("sigla", "U18A"), ("obs", None)]
    assert win.info_label.text() == "points: rows 1 to 25 of 25 found"
    assert _chips(win) == ["Filters:", "sigla = 'U18A'  ×", "obs IS NULL  ×"]
    assert win.clear_filters_action.isEnabled() and not win.filters_bar.isHidden()

    # a pesquisa de palavras combina com o filtro, nas linhas carregadas
    win.search_edit.setText("298")
    qtbot.waitUntil(lambda: win.data_proxy.rowCount() == 1, timeout=5000)
    assert win.info_label.text() == "points: row 1 of 1 found"
    _reloaded(qtbot, win, win.search_edit.clear)  # a pesquisa vai no banco: limpar recarrega a tabela

    # remover um a um (botao do filtro) e limpar
    _reloaded(qtbot, win, win.filter_chips.itemAt(1).widget().click)
    assert win.filters == [("obs", None)]
    assert win.info_label.text() == "points: rows 1 to 100 of 150 found"  # limite Rows vale
    _reloaded(qtbot, win, win.clear_filters_button.click)
    assert win.filters == [] and _chips(win) == []
    assert win.info_label.text() == "points: rows 1 to 100 of 300"


def test_filter_integer_and_quoted_text_from_cell(qtbot, points_window: MainWindow) -> None:
    win = points_window
    win.data_table.sortByColumn(0, Qt.SortOrder.DescendingOrder)  # a celula vem do proxy ordenado: id 99
    win.data_table.setCurrentIndex(win.data_proxy.index(0, 0))
    _reloaded(qtbot, win, win.filter_by_current_cell)
    assert win.filters == [("id", 99)] and _column(win, 0) == ["99"]
    assert _chips(win)[1] == "id = 99  ×"

    win.data_table.setCurrentIndex(win.data_proxy.index(0, 2))
    _reloaded(qtbot, win, win.filter_by_current_cell)
    assert win.filters[1] == ("obs", "it's") and win.data_proxy.rowCount() == 1
    assert _chips(win)[2] == "obs = 'it''s'  ×"
    win.filter_by_current_cell()  # o mesmo filtro de novo nao duplica
    assert len(win.filters) == 2


def test_table_switch_clears_filters(qtbot, points_window: MainWindow) -> None:
    win = points_window
    _reloaded(qtbot, win, lambda: win.add_filter("sigla", "U18A"))
    win.set_hidden_columns({"id"})
    _select_table(qtbot, win, "other")

    assert win.filters == [] and _chips(win) == [] and win.hidden_columns == set()
    assert win.info_label.text() == "other: showing 0 of 0 rows"


def test_data_header_sorts_the_whole_table_in_the_database(qtbot, window: MainWindow) -> None:
    # revisao 30/11 (paridade com o Zig): o cabecalho da aba Dados ordena no banco e volta a pagina 1; NULL no fim;
    # o 3o clique volta a ordem da tabela; outra tabela comeca sem ordem
    _select_table(qtbot, window, "people")
    qtbot.waitUntil(lambda: window._busy == 0 and len(window.table_model.rows) == 3, timeout=30000)
    header = window.data_table.horizontalHeader()
    name = window.table_model.columns.index("name")

    def names():
        return [row["name"] for row in window.table_model.rows]

    assert names() == ["Ana", "Bruno", "carla"]
    window.page_offset = 1
    header.setSortIndicator(name, Qt.SortOrder.DescendingOrder)
    qtbot.waitUntil(lambda: window._busy == 0 and names() == ["carla", "Bruno", "Ana"], timeout=30000)
    assert window.data_sort == ("name", True) and window.page_offset == 0
    score = window.table_model.columns.index("score")
    header.setSortIndicator(score, Qt.SortOrder.AscendingOrder)
    qtbot.waitUntil(lambda: window._busy == 0 and names() == ["carla", "Ana", "Bruno"], timeout=30000)  # NULL no fim
    header.setSortIndicator(-1, Qt.SortOrder.AscendingOrder)
    qtbot.waitUntil(lambda: window._busy == 0 and names() == ["Ana", "Bruno", "carla"], timeout=30000)
    assert window.data_sort is None
    header.setSortIndicator(name, Qt.SortOrder.AscendingOrder)
    qtbot.waitUntil(lambda: window._busy == 0 and window.data_sort == ("name", False), timeout=30000)
    _select_table(qtbot, window, "empty_table")
    assert window.data_sort is None and header.sortIndicatorSection() == -1
    with pytest.raises(ValueError):
        window.manager.query_table("people", sort=("nope", False))


def test_terms_are_parsed_once_per_text_and_preferences(qtbot, window: MainWindow) -> None:
    # revisao 30/11 (secao 6): as acoes perguntam os termos a cada troca; a caixa so e lida de novo quando muda
    window.terms_edit.setPlainText("a\nb")
    first = window._terms()
    assert window._terms() is first and first == (["a", "b"], 0)
    window.terms_edit.setPlainText("a\nb\nc")
    assert window._terms() == (["a", "b", "c"], 0)
    window.terms_ignore = {**window.terms_ignore, "ignore_blank": False}
    window.terms_edit.setPlainText("a\n\nb")
    assert window._terms() == (["a", "", "b"], 0)


def test_advanced_search_filter_on_filter_steps_back_edit_and_remove(real_font, qtbot, tmp_path: Path) -> None:
    import duckdb
    from PyQt6.QtCore import QEvent, QPoint
    from PyQt6.QtGui import QHelpEvent
    from PyQt6.QtTest import QTest

    from ui import theme

    db_file = tmp_path / "steps.duckdb"
    with duckdb.connect(str(db_file)) as conn:
        conn.execute("CREATE TABLE pts (RTUNO INT, PNTNO INT, SUBNAM VARCHAR, PNTNAM VARCHAR)")
        conn.executemany("INSERT INTO pts VALUES (?, ?, ?, ?)", [
            (50, 238, "U9A", " GENERADOR CGS "),
            (50, 242, "U9A", "turbina cgi"),
            (52, 8, "u9a", None),
        ])
        conn.execute("CREATE TABLE other (txt VARCHAR)")
        conn.execute("INSERT INTO other VALUES ('turbina CGI')")

    win = MainWindow()
    qtbot.addWidget(win)
    win.resize(1280, 800)
    win.show()
    win.open_database(db_file)
    qtbot.waitUntil(lambda: win._opening is None and win.manager is not None, timeout=30000)
    win.tabs.setCurrentWidget(win.terms_page)
    assert not win.terms_target_actions["results"].isEnabled() and not win.terms_back_button.isEnabled()

    # Etapa 1 (Nova pesquisa, Exato)
    win.terms_edit.setPlainText("U9A\nturbina cgi\nMISSING_1")
    win.terms_run_button.click()
    qtbot.waitUntil(lambda: win._job is None and win._busy == 0 and win.terms_model.rowCount() > 0, timeout=30000)
    assert [win.terms_found.item(i).text() for i in range(win.terms_found.count())] == ["other (1)", "pts (3)"]
    assert win.not_found_edit.toPlainText() == "MISSING_1"
    assert win.terms_target_actions["results"].isEnabled() and not win.terms_steps_bar.isVisible()

    # No resultado: a etapa 1 vira faixa compacta no topo interno da caixa e limpa a area de digitacao
    win.terms_target_buttons[1].click()
    QApplication.processEvents()
    assert win.terms_steps_bar.isVisible() and win.terms_edit.toPlainText() == ""
    assert win.terms_steps_bar.step_label(0, win.terms_steps[0]) == "1. U9A, turbina cgi (+1 term) · Exact"
    assert "MISSING_1" in win.terms_steps_bar.step_tooltip(0, win.terms_steps[0])
    # dica no hover e pintura nos dois temas sem falha
    QApplication.sendEvent(win.terms_steps_bar, QHelpEvent(QEvent.Type.ToolTip, QPoint(20, 12), QPoint(100, 100)))
    for dark in (False, True):
        theme.apply(dark)
        assert not win.terms_steps_bar.grab().isNull()
    theme.apply(False)

    # Etapa 2 (No resultado, Contem)
    win.match_actions["contains"].setChecked(True)
    win.terms_edit.setPlainText("cgi\nMISSING_2")
    win.terms_run_button.click()
    qtbot.waitUntil(lambda: win._job is None and win._busy == 0 and len(win.terms_steps) == 2, timeout=30000)
    assert [win.terms_found.item(i).text() for i in range(win.terms_found.count())] == ["other (1)", "pts (1)"]
    assert "Exact → Contains" in win.terms_summary.text()
    assert win.not_found_edit.toPlainText() == "MISSING_1\nMISSING_2"

    # Etapa 3 (No resultado, Exato): filtra so "50" -> fica so pts (1), linha PNTNO=242
    win.match_actions["whole"].setChecked(True)
    win.terms_edit.setPlainText("50\nMISSING_3")
    win.terms_run_button.click()
    qtbot.waitUntil(lambda: win._job is None and win._busy == 0 and len(win.terms_steps) == 3, timeout=30000)
    assert [win.terms_found.item(i).text() for i in range(win.terms_found.count())] == ["pts (1)"]
    assert win.not_found_edit.toPlainText() == "MISSING_1\nMISSING_2\nMISSING_3"

    # Clique no × da etapa do meio (indice 1): MISSING_2 sai na hora e reaplica [etapa 1, etapa 3] -> pts (2)
    close_center = win.terms_steps_bar._close_rect(1).center()
    QTest.mouseClick(win.terms_steps_bar, Qt.MouseButton.LeftButton, pos=close_center)
    qtbot.waitUntil(lambda: win._job is None and win._busy == 0 and len(win.terms_steps) == 2, timeout=30000)
    assert [win.terms_found.item(i).text() for i in range(win.terms_found.count())] == ["pts (2)"]
    assert win.not_found_edit.toPlainText() == "MISSING_1\nMISSING_3"

    # Voltar: desfaz a ultima etapa e devolve o resultado e os termos da etapa 1
    win.terms_back_button.click()
    qtbot.waitUntil(lambda: win._job is None and win._busy == 0 and len(win.terms_steps) == 1, timeout=30000)
    assert win.terms_target_actions["new"].isChecked()
    assert not win.terms_target_actions["results"].isChecked()  # as duas marcadas: a pesquisa nova virava filtro
    assert win.terms_edit.toPlainText() == "U9A\nturbina cgi\nMISSING_1"
    assert [win.terms_found.item(i).text() for i in range(win.terms_found.count())] == ["other (1)", "pts (3)"]
    assert win.not_found_edit.toPlainText() == "MISSING_1"

    # Clique no corpo da faixa para editar a etapa
    win.terms_target_buttons[1].click()
    QTest.mouseClick(win.terms_steps_bar, Qt.MouseButton.LeftButton, pos=QPoint(18, 12))
    QApplication.processEvents()
    assert win.terms_result is None and win.terms_edit.toPlainText() == "U9A\nturbina cgi\nMISSING_1"

    # F5 em "No resultado": a lista colada, que so estava na etapa 1, volta para a caixa
    win.terms_run_button.click()
    qtbot.waitUntil(lambda: win._job is None and win._busy == 0 and len(win.terms_steps) == 1, timeout=30000)
    win.terms_target_buttons[1].click()
    win.match_actions["contains"].setChecked(True)
    win.terms_back_button.click()  # com uma etapa so: os termos e a comparacao dela
    assert (win.terms_edit.toPlainText(), win.terms_options()["match"]) == ("U9A\nturbina cgi\nMISSING_1", "whole")
    win.terms_target_buttons[1].click()
    assert win.terms_edit.toPlainText() == ""
    win.load_database()
    qtbot.waitUntil(lambda: win._opening is None and not win.terms_steps, timeout=30000)
    assert win.terms_edit.toPlainText() == "U9A\nturbina cgi\nMISSING_1"
    assert not win.terms_target_actions["results"].isChecked()
    win.close()


def test_advanced_search_independent_marks_and_confirmations(real_font, qtbot, monkeypatch, window: MainWindow, tmp_path: Path) -> None:
    assert not window.terms_results.childrenCollapsible()

    # Marca na aba Dados nao vaza para a Pesquisa Avancada e vice-versa
    _select_table(qtbot, window, "people")
    qtbot.waitUntil(lambda: window._busy == 0 and window.table_model.rowCount() == 3, timeout=30000)
    window.data_table.selectRow(0)
    window.mark_action.trigger()
    assert len(window.marks.get("people", set())) == 1 and window.terms_marks == {}

    window.tabs.setCurrentWidget(window.terms_page)
    window.match_actions["contains"].setChecked(True)
    window.terms_edit.setPlainText("a")  # Ana e carla em people
    window.terms_run_button.click()
    qtbot.waitUntil(lambda: window._job is None and window._busy == 0 and window.terms_model.rowCount() == 2, timeout=30000)
    assert window.terms_marks == {"people": set()} and not window.terms_only_marked_box.isVisible()

    # Marca 1 linha na Pesquisa Avancada (Espaco / terms_mark_action)
    window.terms_table.selectRow(1)  # carla
    window.terms_mark_action.trigger()
    assert len(window.terms_marks["people"]) == 1 and len(window.marks["people"]) == 1
    assert "1 marked" in window.terms_info.text() and window.terms_only_marked_box.isVisible()

    # "So as marcadas" da Pesquisa Avancada filtra so a grade dela
    window.terms_only_marked_box.setChecked(True)
    qtbot.waitUntil(lambda: window._busy == 0 and window.terms_model.rowCount() == 1, timeout=30000)
    assert window.terms_proxy.index(0, 1).data() == "carla"
    window.terms_marks["people"].add(-1)  # uma marca fora da pagina
    window.terms_model.toggle_mark(0)  # desmarcada, a linha fica na grade ate a proxima consulta
    assert window.terms_info.text().startswith("people: showing 1 of 1 row")
    window.terms_model.toggle_mark(0)
    window.terms_marks["people"].discard(-1)
    window.terms_only_marked_box.setChecked(False)
    qtbot.waitUntil(lambda: window._busy == 0 and window.terms_model.rowCount() == 2, timeout=30000)

    # Confirmacao ao Copiar Dados com linhas marcadas: Cancelar nao copia; "So a linha marcada" copia so carla
    clipboard = QApplication.clipboard()
    clipboard.setText("keep")
    asked: list[tuple[str, str, int]] = []
    monkeypatch.setattr(window, "ask_terms_marked", lambda t, a, c: (asked.append((t, a, c)), None)[1])
    window.copy_term_hits()
    assert asked == [("action.copy", "terms.ask_copy", 1)] and clipboard.text() == "keep"

    monkeypatch.setattr(window, "ask_terms_marked", lambda _t, _a, _c: True)
    window.copy_term_hits()
    qtbot.waitUntil(lambda: "carla" in clipboard.text(), timeout=30000)
    assert clipboard.text() == "id\tname\tscore\n10\tcarla\t7.25"

    # Confirmacao ao Salvar / Exportar relatorio com linhas marcadas
    out_xlsx = tmp_path / "only_marked.xlsx"
    monkeypatch.setattr(window, "_ask_save_path", lambda *_a, **_k: out_xlsx)
    window.export_terms_as(".xlsx")
    qtbot.waitUntil(lambda: window._job is None and out_xlsx.exists(), timeout=30000)
    import openpyxl

    book = openpyxl.load_workbook(out_xlsx, read_only=True)
    assert list(book["people"].values) == [("id", "name", "score"), (10, "carla", 7.25)]
    book.close()

    # Desmarcar na Pesquisa Avancada nao mexe nas marcas da aba Dados
    assert window.terms_unmark_button.isVisible()
    window.terms_unmark_button.click()
    assert not window.terms_unmark_button.isVisible()
    assert window.terms_marks["people"] == set() and len(window.marks["people"]) == 1

