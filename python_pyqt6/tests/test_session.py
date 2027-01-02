# 1.3.0: Access convertido para SQLite (salvar/apagar ao fechar), painel Log, idiomas e textos so nos catalogos
import json
import re
import shutil
import subprocess
import sys
import threading
from pathlib import Path

import pytest
from PyQt6.QtCore import QPoint, QRect, QSettings, Qt, QTimer
from PyQt6.QtTest import QTest
from PyQt6.QtGui import QAction
from PyQt6.QtWidgets import QAbstractButton, QApplication, QDockWidget, QFileDialog, QLabel, QLineEdit, QMenu, QMessageBox, QTabWidget

from backend import access
from shared import i18n
from ui import main_window as mw
from ui.exit_flow import BACK, EXIT, SAVE
from ui.main_window import MainWindow
from ui.preferences import SCOPES, THEMES

SAMPLE = Path(__file__).with_name("data") / "sample.mdb"
SRC = Path(__file__).resolve().parents[1] / "src"
needs_mdbtools = pytest.mark.skipif(access.mdbtools_dir() is None, reason="sem .tools/mdbtools")
REAL_ASK = MainWindow.ask_exit  # a pergunta de verdade (o conftest troca por "Sair" em cada teste)


@pytest.mark.parametrize(("key", "expected"), [("esc", BACK), ("x", BACK), ("enter", EXIT)])  # dono 09/12: Enter = Sair
def test_exit_prompt_has_save_on_the_left_and_esc_or_x_go_back(qtbot, real_font, monkeypatch, key, expected) -> None:
    # item 27: "Salvar" a esquerda; "Voltar" e "Sair" a direita, lado a lado; sem "Lembrar nesta sessao"
    # real_font: com a fonte generica do offscreen os botoes nao cabem na caixa e a folga nao e medida
    monkeypatch.setattr(MainWindow, "ask_exit", REAL_ASK)
    win = MainWindow()
    qtbot.addWidget(win)
    seen = []

    def answer() -> None:
        box = QApplication.activeModalWidget()
        try:
            save, back, leave = (box.buttons[k] for k in (SAVE, BACK, EXIT))
            seen.append((box.windowTitle(), box.text.text(), [b.text() for b in (save, back, leave)],
                         leave.isDefault(), len(box.findChildren(QAbstractButton))))  # dono 09/12: Sair e o padrao
            # a folga fica entre Salvar e os dois da direita
            assert back.x() - save.geometry().right() > leave.x() - back.geometry().right() >= 0
            if key == "esc":
                QTest.keyClick(box, Qt.Key.Key_Escape)
            elif key == "x":
                box.close()  # o X da caixa
            else:
                QTest.keyClick(box, Qt.Key.Key_Return)
        finally:
            box.close()  # uma conferencia que falha aqui nao deixa a caixa aberta (o teste ficava parado nela)

    QTimer.singleShot(0, answer)
    assert win.ask_exit(Path("db.accdb")) == expected
    assert seen == [("Database not saved", "Save the converted SQLite of db before exiting?",  # dono 16/12 16h30 (era "Exit")
                     ["Save", "Back", "Exit"], True, 3)]


LONG_NAME = "2026-11-13 DB3 com nome longo"


@pytest.mark.parametrize(("language", "title", "text"), [
    ("en", "Database not saved", f"Save the converted SQLite of {LONG_NAME} before exiting?"),
    ("pt_BR", "Banco não salvo", f"Salvar o SQLite convertido de {LONG_NAME} antes de sair?"),
    ("es", "Base de datos no guardada", f"¿Guardar el SQLite convertido de {LONG_NAME} antes de salir?")])
def test_exit_prompt_says_database_not_saved_in_one_line_with_a_long_name(qtbot, real_font, language, title, text) -> None:
    # dono 16/12 16h30 (opcao 3, as 4): o titulo da janela e o texto da pergunta ao sair com o Access convertido nao salvo
    # (o nome sem a extensao), numa linha so na caixa de 580 px nos 3 idiomas com um nome longo, na letra do exe
    font = QApplication.font()
    font.setPointSizeF(10.5)
    QApplication.setFont(font)
    i18n.set_language(language)
    try:
        win = MainWindow()
        qtbot.addWidget(win)
        box = win.exit_box(Path(f"{LONG_NAME}.accdb"))
        qtbot.addWidget(box)
        box.show()
        QApplication.processEvents()
        label = box.text
        drawn = label.fontMetrics().boundingRect(QRect(0, 0, label.width(), 10**5), Qt.TextFlag.TextWordWrap.value, label.text())
        max_lines = 1 if sys.platform == "win32" else 2
        assert (box.windowTitle(), label.text(), drawn.height() <= max_lines * label.fontMetrics().height(), box.width()) == (title, text, True, 580)
    finally:
        i18n.set_language("en")


def test_exit_during_an_export_asks_first_and_exit_cancels_it(qtbot, people_db: Path, monkeypatch) -> None:
    # antes de tudo: "Voltar" mantem a exportacao; "Sair" cancela (nada gravado pela metade) e fecha
    from backend.export import Cancelled

    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(people_db)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    out = people_db.parent / "slow.csv"

    def slow(_report, cancel):
        cancel.wait(60)
        raise Cancelled()

    win._start_export(out, slow, "rows")
    box = win.export_running_box(out.name)
    assert (box.windowTitle(), box.text.text()) == ("Export in progress", "Exiting cancels the export of slow.csv.")
    assert [b.text() for b in box.buttons.values()] == ["Back", "Exit"] and box.buttons[BACK].isDefault()
    # exportando: a janela nao aceita mais nada, mas sair continua valendo (Ctrl+Q tambem com o menu desabilitado)
    assert not win.menuBar().isEnabled() and not win.centralWidget().isEnabled() and win.isEnabled()
    assert win.quit_action in win.actions()
    answers = [BACK, EXIT]
    monkeypatch.setattr(win, "ask_export_running", lambda name: answers.pop(0))
    win.close()
    assert win.isVisible() and win._job is not None and answers == [EXIT]
    win.close()
    assert not win.isVisible() and answers == [] and not out.exists()


def test_a_finished_job_gives_the_window_back(qtbot, people_db: Path) -> None:
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(people_db)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    done = []
    win._start_export(people_db.parent / "x.csv", lambda _report, _cancel: 3, "rows", lambda: done.append(1))
    qtbot.waitUntil(lambda: win._job is None, timeout=30000)
    assert done == [1] and win.menuBar().isEnabled() and win.centralWidget().isEnabled()
    assert win.status_label.text().startswith("Exported 3 rows to ")


@pytest.fixture
def access_window(qtbot, tmp_path: Path, monkeypatch) -> MainWindow:
    monkeypatch.setenv("MDB2SQL_ACCESS_READER", "mdbtools")  # o caminho sem nada instalado
    copy = tmp_path / "sample.mdb"
    shutil.copy2(SAMPLE, copy)
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(copy)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=60000)
    return win


def _converted_files(win: MainWindow) -> list[Path]:
    return sorted(win.session.path.rglob("*.sqlite"))


@needs_mdbtools
def test_access_opens_through_one_sqlite_conversion(access_window: MainWindow) -> None:
    win = access_window
    assert win.status_label.text() == "Loaded: sample.mdb (2 tables)"
    assert win.reader_label.text() == "Opened via mdbtools, converted to SQLite"
    assert win.table_names() == ["empty table", "points"]
    assert [p.name for p in _converted_files(win)] == ["sample.sqlite"]


@needs_mdbtools
def test_without_a_temp_folder_the_conversion_goes_next_to_the_file_and_leaves_nothing(qtbot, tmp_path: Path,
                                                                                       monkeypatch) -> None:
    # item 29: pasta temporaria do usuario, senao a do sistema e so por ultimo a pasta do arquivo aberto
    from backend import temp_store

    monkeypatch.setenv("MDB2SQL_ACCESS_READER", "mdbtools")
    blocked = tmp_path / "no temp"
    blocked.write_text("x", encoding="utf-8")
    monkeypatch.setattr(temp_store, "temp_folders", lambda: [blocked])
    folder = tmp_path / "source"
    folder.mkdir()
    copy = folder / "sample.mdb"
    shutil.copy2(SAMPLE, copy)
    # sobra de uma sessao que caiu nessa pasta: sai ao abrir o arquivo, com a linha do Log
    stale = folder / temp_store.NAME / "dead"
    stale.mkdir(parents=True)
    (stale / "old.sqlite").write_bytes(b"x")
    crashed = ("import os, sys; from PyQt6.QtCore import QLockFile; lock = QLockFile(sys.argv[1]);"
               "assert lock.tryLock(0); os._exit(0)")  # trava gravada, processo morto sem soltar
    subprocess.run([sys.executable, "-c", crashed, str(stale.with_suffix(".lock"))], check=True)
    win = MainWindow()
    qtbot.addWidget(win)
    assert win.session is None
    win.open_database(copy)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=60000)

    assert win.session.path.parent == folder / temp_store.NAME and not stale.exists()
    assert [p.name for p in _converted_files(win)] == ["sample.sqlite"]
    assert "Removed 1 converted file left by a previous session" in win.log_view.toPlainText()
    win.close()
    assert [p.name for p in folder.iterdir()] == ["sample.mdb"]  # nada fica na pasta do original


def test_settings_file_from_the_environment_replaces_the_registry(qtbot, tmp_path: Path, monkeypatch) -> None:
    # MDB2SQL_SETTINGS=<arquivo.ini>: capturas e testes do exe nunca tocam nas configuracoes do usuario
    ini = tmp_path / "isolated.ini"
    monkeypatch.setenv("MDB2SQL_SETTINGS", str(ini))
    win = MainWindow()
    qtbot.addWidget(win)
    win.set_default_scope("all")
    win.settings.sync()
    assert "search_scope=all" in ini.read_text(encoding="utf-8")
    assert QSettings().value("search_scope") != "all" and mw.app_settings().value("search_scope") == "all"


def _reopen(qtbot, win: MainWindow, source: Path) -> None:
    win.open_database(source)
    qtbot.waitUntil(lambda: win.manager is not None and win.loaded_table is not None and win._busy == 0, timeout=120000)


def _save(qtbot, win: MainWindow, monkeypatch, target: Path, picked: str = "", save_as: bool = False) -> list:
    """Arquivo > Salvar com a caixa respondendo `target` (e o tipo `picked`); devolve o que a caixa recebeu."""
    asked = []
    monkeypatch.setattr(QFileDialog, "getSaveFileName", lambda *a: asked.append(a[1:]) or (str(target), picked))
    (win.save_as_action if save_as else win.save_action).trigger()
    qtbot.waitUntil(lambda: win._job is None and win._busy == 0, timeout=120000)
    return asked


@needs_mdbtools
def test_close_open_another_and_reopen_do_not_ask_and_log_the_discarded_conversion(qtbot, access_window: MainWindow,
                                                                                    people_db: Path, monkeypatch):
    # item 27: so sair do programa pergunta; o convertido nao salvo e apagado e o Log diz qual
    win = access_window
    source = win.current_db_path
    monkeypatch.setattr(win, "ask_exit", lambda path: pytest.fail("asked"))
    discarded = "SQLite converted from sample.mdb discarded"

    win.close_db_action.trigger()  # Fechar
    assert win.manager is None and win.stack.currentWidget() is win.empty_label and _converted_files(win) == []
    assert win.log_view.toPlainText().count(discarded) == 1

    _reopen(qtbot, win, source)
    win.reload_action.trigger()  # Reabrir (F5): a conversao nova troca a anterior
    qtbot.waitUntil(lambda: win.log_view.toPlainText().count(discarded) == 2 and win._busy == 0, timeout=120000)
    assert win.manager is not None and len(_converted_files(win)) == 1

    monkeypatch.setattr(QFileDialog, "getOpenFileName", lambda *a: (str(people_db), ""))
    win.choose_database()  # abrir outro
    qtbot.waitUntil(lambda: win.current_db_path == people_db and win._busy == 0, timeout=30000)
    assert win.log_view.toPlainText().count(discarded) == 3 and _converted_files(win) == []


@needs_mdbtools
def test_exit_asks_only_for_an_unsaved_conversion_and_save_closes_after_writing(qtbot, access_window: MainWindow,
                                                                                tmp_path: Path, monkeypatch) -> None:
    win = access_window
    source = win.current_db_path
    target = tmp_path / "kept" / "sample.sqlite"
    target.parent.mkdir()
    answers = [BACK, SAVE, BACK, SAVE]
    asked = []
    monkeypatch.setattr(win, "ask_exit", lambda path: asked.append(path) or answers.pop(0))
    dialog = [("", ""), (str(target), "")]  # a caixa de salvar: cancelada, depois o arquivo
    monkeypatch.setattr(QFileDialog, "getSaveFileName", lambda *a: dialog.pop(0))

    win.close()  # Voltar: nada muda
    assert win.isVisible() and win.manager is not None and len(_converted_files(win)) == 1
    win.close()  # Salvar com a caixa cancelada: a pergunta volta (Voltar)
    assert win.isVisible() and answers == [SAVE] and asked == [source] * 3
    win.close()  # Salvar: grava e so entao fecha
    qtbot.waitUntil(lambda: not win.isVisible(), timeout=120000)
    assert asked == [source] * 4 and target.is_file() and not win.session.path.exists()
    assert win.saved_conversion(source) == target  # o mesmo Access, sem mudanca, abre o salvo


@needs_mdbtools
def test_exit_of_an_unsaved_conversion_deletes_the_temporary_file(qtbot, access_window: MainWindow, monkeypatch):
    win = access_window
    asked = []
    monkeypatch.setattr(win, "ask_exit", lambda path: asked.append(path) or EXIT)
    win.close()
    assert not win.isVisible() and len(asked) == 1 and not win.session.path.exists()  # nada orfao no temporario


@needs_mdbtools
def test_save_offers_sqlite_duckdb_and_excel_and_remembers_the_access_conversion(qtbot, access_window: MainWindow,
                                                                                 tmp_path: Path, monkeypatch) -> None:
    # item 28: a caixa abre na pasta do original com o nome dele e o tipo do aberto (Access -> SQLite) ja marcado
    import os

    win = access_window
    source = win.current_db_path
    monkeypatch.setattr(win, "ask_exit", lambda path: pytest.fail("asked"))
    types = "SQLite database (*.sqlite);;DuckDB database (*.duckdb);;Excel workbook (*.xlsx)"
    title = "Save as SQLite, DuckDB or Excel (.mdb and .accdb files cannot be written)"

    # Excel: a pergunta ao sair some, mas a conversao nao fica lembrada
    book = tmp_path / "sample.xlsx"
    asked = _save(qtbot, win, monkeypatch, book)
    assert asked == [(title, str(source.with_suffix(".sqlite")), types, "SQLite database (*.sqlite)")]
    assert book.is_file() and win.converted_saved and win.saved_conversion(source) is None
    assert win.status_label.text() == f"Exported 2 tables to {book}"

    # DuckDB escolhido no tipo, com o nome sugerido como veio: grava .duckdb; fica lembrado
    _reopen(qtbot, win, source)
    assert not win.converted_saved
    duck = tmp_path / "sample.duckdb"
    _save(qtbot, win, monkeypatch, source.with_suffix(".sqlite"), "DuckDB database (*.duckdb)")
    assert duck.is_file() and not source.with_suffix(".sqlite").exists() and win.saved_conversion(source) == duck
    # o temporario nunca e o destino: recusado com a mensagem de exportar sobre o aberto
    _save(qtbot, win, monkeypatch, win.manager.converted)
    assert win.status_label.text() == "Export failed: The output file is the open database; choose another name"

    # o mesmo Access, sem mudanca, abre o DuckDB salvo (sem converter); Salvar nunca sugere o arquivo aberto
    _reopen(qtbot, win, source)
    assert win.manager.converted is None and win.manager.reader == "DuckDB" and _converted_files(win) == []
    assert win.windowTitle().startswith("sample.mdb - ")
    # 13 b): o formato real do arquivo salvo, lido do arquivo (aqui DuckDB; abaixo SQLite)
    assert f"sample.mdb: opened the DuckDB saved from it ({duck})" in win.log_view.toPlainText()
    assert "opened the SQLite saved" not in win.log_view.toPlainText()
    lite = tmp_path / "other" / "sample.sqlite"
    lite.parent.mkdir()
    assert _save(qtbot, win, monkeypatch, lite)[0][1:] == (str(source.with_suffix(".sqlite")), types,
                                                         "SQLite database (*.sqlite)")
    assert win.saved_conversion(source) == lite
    # Salvar como...: comeca na ultima pasta em que o usuario salvou
    assert _save(qtbot, win, monkeypatch, lite, save_as=True)[0][1] == str(lite.parent / "sample.sqlite")
    _reopen(qtbot, win, source)
    assert f"sample.mdb: opened the SQLite saved from it ({lite})" in win.log_view.toPlainText()
    again = MainWindow()  # proxima execucao: lembrado nas configuracoes
    qtbot.addWidget(again)
    assert again.saved_conversion(source) == lite
    # BRIEF 19 b: o salvo por uma conversao de versao antiga (tipos errados) nao vale: converte de novo
    entries = json.loads(again.settings.value("converted_files"))
    old = {key: {k: v for k, v in entry.items() if k != "converter"} for key, entry in entries.items()}
    again.settings.setValue("converted_files", json.dumps(old))
    assert again.saved_conversion(source) is None
    again.settings.setValue("converted_files", json.dumps(entries))
    win.close()
    assert not win.isVisible()  # nada a salvar: nao pergunta

    # o arquivo salvo mudou: converte de novo; o Access mudou: tambem
    os.utime(lite, ns=(lite.stat().st_atime_ns, lite.stat().st_mtime_ns + 10**9))
    assert again.saved_conversion(source) is None
    os.utime(source, ns=(source.stat().st_atime_ns, source.stat().st_mtime_ns + 10**9))
    assert again.saved_conversion(source) is None


@needs_mdbtools
def test_saved_key_is_the_one_read_when_the_access_file_opened(qtbot, access_window: MainWindow, tmp_path: Path,
                                                               monkeypatch) -> None:
    # o Access mudou enquanto estava aberto: o SQLite salvo tem o conteudo antigo e nao e reaproveitado
    import os

    win = access_window
    source = win.current_db_path
    target = tmp_path / "kept.sqlite"
    os.utime(source, ns=(source.stat().st_atime_ns, source.stat().st_mtime_ns + 10**9))
    _save(qtbot, win, monkeypatch, target)
    assert target.is_file() and win.saved_conversion(source) is None


@needs_mdbtools
def test_close_during_a_reopen_keeps_no_database(qtbot, access_window: MainWindow) -> None:
    # F5 ainda convertendo e Fechar: o banco aberto fecha e a conversao em andamento e descartada quando termina
    win = access_window
    win.load_database()
    win.release_database()
    qtbot.waitUntil(lambda: win._busy == 0, timeout=120000)
    assert win.manager is None and _converted_files(win) == [] and win.loaded_schema == []


def test_open_wait_has_progress_a_discreet_cancel_and_esc_asks_with_no_as_default(qtbot, people_db: Path, monkeypatch) -> None:
    # decisao 5: texto + barra na barra de baixo, tela livre; Cancelar discreto so durante a espera, que cancela
    # direto; Esc pergunta e Enter, Esc e o X respondem Nao (a abertura continua); Sim cancela
    from ui import database

    go = threading.Event()
    real = database.open_database

    def slow(path, report, work_dir):  # uma conversao que anda tabela a tabela ate o teste soltar
        while not go.wait(0.01):
            report(1, 4, "points")
        return real(path, None, work_dir)

    monkeypatch.setattr(database, "open_database", slow)
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    assert win.open_cancel.isHidden() and not win.open_esc.isEnabled()
    seen = []

    def answer(how: str) -> None:
        box = QApplication.activeModalWidget()
        if box is None:  # o Esc nao abriu a pergunta
            seen.append(None)
            return
        try:
            yes, no = (box.button(b) for b in (QMessageBox.StandardButton.Yes, QMessageBox.StandardButton.No))
            seen.append((box.windowTitle(), box.text(), yes.text(), no.text(), no.isDefault()))
            keys = {"enter": Qt.Key.Key_Return, "esc": Qt.Key.Key_Escape}
            if how in keys:
                QTest.keyClick(box, keys[how])
            elif how == "yes":
                yes.click()
        finally:
            box.close()  # o X da caixa; e uma conferencia que falha aqui nao deixa a caixa aberta

    def start() -> None:
        win.open_database(people_db)
        qtbot.waitUntil(lambda: win.progress.maximum() == 4, timeout=30000)

    def esc(how: str) -> None:
        win.activateWindow()  # sem tela (offscreen) a janela nao volta a ser a ativa sozinha depois de uma caixa
        qtbot.waitUntil(win.isActiveWindow, timeout=5000)
        QTimer.singleShot(0, lambda: answer(how))
        QTest.keyClick(win, Qt.Key.Key_Escape)

    start()
    assert win.open_cancel.isVisible() and win.open_cancel.autoRaise() and win.open_cancel.text() == "Cancel"
    assert (win.progress.value(), win.status_label.text()) == (1, "Converting people.duckdb: table 2 of 4 (points)")
    assert win.menuBar().isEnabled() and win.centralWidget().isEnabled() and not win.open_button.isEnabled()
    assert win.path_edit.text() == str(people_db)  # o caminho ja no campo durante a abertura, como nas outras (1.5.1)
    for how in ("enter", "esc", "x"):
        esc(how)
        assert win._opening is not None and win.open_cancel.isVisible()
    assert seen == [("Open database", "Cancel opening people.duckdb?", "Yes", "No", True)] * 3
    # pendencia 391: Esc com um menu aberto so fecha o menu, sem a pergunta, e a abertura continua (uma pergunta que
    # aparecesse e fechada pelo timer e anotada, para o teste falhar em vez de travar)
    menu = win.menuBar().actions()[0].menu()
    menu.popup(win.mapToGlobal(QPoint(40, 40)))
    qtbot.waitUntil(menu.isVisible, timeout=5000)
    QTimer.singleShot(500, lambda: (box := QApplication.activeModalWidget()) and (seen.append("menu"), box.close()))
    QTest.keyClick(menu, Qt.Key.Key_Escape)
    qtbot.wait(700)
    assert (menu.isVisible(), seen[-1], win._opening is not None) == (False, seen[0], True)
    esc("yes")
    cancelled = "Opening cancelled: people.duckdb"
    assert win._opening is None and win.open_cancel.isHidden() and not win.open_esc.isEnabled()
    assert win.status_label.text() == cancelled and win.log_view.toPlainText().endswith(cancelled)
    assert win.open_button.isEnabled() and win.progress.maximum() == 0
    qtbot.waitUntil(lambda: win._busy == 0, timeout=30000)
    assert win.manager is None and win.status_label.text() == cancelled  # o que a abertura devolveu foi descartado
    # o Cancelar da barra cancela direto, sem pergunta
    start()
    win.open_cancel.click()
    assert win._opening is None and win.status_label.text() == cancelled and len(seen) == 4
    qtbot.waitUntil(lambda: win._busy == 0, timeout=30000)
    # a abertura que termina com a pergunta na tela fecha a pergunta, e o arquivo abre
    start()
    win.activateWindow()
    qtbot.waitUntil(win.isActiveWindow, timeout=5000)
    QTimer.singleShot(0, lambda: (seen.append(QApplication.activeModalWidget() is not None), go.set()))
    QTest.keyClick(win, Qt.Key.Key_Escape)
    assert seen[-1] is True  # a pergunta estava na tela quando a abertura terminou
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    # (a barra segue com o aviso do cancelamento ate o Log ser aberto: aviso nao lido vale mais que a ultima acao)
    assert "Loaded: people.duckdb (2 tables)" in win.log_view.toPlainText() and win.open_cancel.isHidden()
    assert QApplication.activeModalWidget() is None and win._cancel_box is None and win.manager is not None
    go.clear()  # outro arquivo cancelado: o banco de antes continua aberto, com a tabela na tela
    win.terms_edit.setPlainText("Ana")
    win.marks[win.loaded_table[0]].add("k")  # uma marca (direto no estado: a tabela na tela e vazia): Exportar > Marcadas
    win._update_export_actions()
    jobs = (win.save_as_action, win.export_table_actions[0], win.terms_run_button, win.export_marked_actions[0])
    assert all(job.isEnabled() for job in jobs)
    win._open_chosen(Path(shutil.copy(people_db, people_db.with_name("other.duckdb"))))
    qtbot.waitUntil(lambda: win.progress.maximum() == 4, timeout=30000)
    # enquanto o outro abre, Salvar, Exportar e Pesquisar termos esperam: o banco de antes fecharia no meio (PR 28)
    assert [job.isEnabled() for job in jobs] == [False] * 4 and win.templates_action.isEnabled()
    assert win.unmark_all_action.isEnabled()  # marcar e desmarcar nao leem o banco: seguem valendo
    win.open_cancel.click()
    assert all(job.isEnabled() for job in jobs)
    qtbot.waitUntil(lambda: win._busy == 0, timeout=30000)
    assert win.current_db_path == people_db and win.loaded_table is not None and win.stack.currentWidget() is win.tabs
    # sair com uma abertura em andamento: ela para sem perguntar (como no Go, e como a pesquisa de termos); a pergunta
    # de sair e o Salvar dela valem para o banco aberto, que a abertura trocaria no meio (1.5.1)
    win._open_chosen(people_db.with_name("other.duckdb"))
    qtbot.waitUntil(lambda: win.progress.maximum() == 4, timeout=30000)
    asked = []
    monkeypatch.setattr(win, "unsaved_conversion", lambda: True)
    monkeypatch.setattr(win, "ask_exit", lambda path: asked.append((path, win._opening)) or BACK)
    win.close()
    assert asked == [(people_db, None)] and win.isVisible()
    qtbot.waitUntil(lambda: win._busy == 0, timeout=30000)


def test_log_panel_keeps_the_messages_and_copies(qtbot, people_db: Path, monkeypatch) -> None:
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(people_db)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)

    view_menu = next(a.menu() for a in win.menuBar().actions() if a.text() == "&View")
    assert win.log_action in view_menu.actions() and win.log_dock.isHidden()
    win.log_action.trigger()
    assert win.log_dock.isVisible()
    lines = win.log_view.toPlainText().splitlines()
    assert re.fullmatch(r"\d\d:\d\d:\d\d  Opening: people\.duckdb", lines[0])
    assert lines[1].endswith("Loaded: people.duckdb (2 tables)")
    assert win.log_view.isReadOnly()  # selecionavel; Ctrl+C do proprio campo

    whole = win.log_view.toPlainText()
    win.log_copy_button.click()  # Copiar tudo; o aviso "Copied the log" entra na barra e no Log
    assert QApplication.clipboard().text() == whole and win.log_view.toPlainText().endswith("Copied the log")

    # barra de status: clique direito > Copiar (texto inteiro) e o mesmo Log
    menu = win.status_menu(win.status_label)
    assert [a.text() for a in menu.actions()] == ["&Copy", "&Log"]
    menu.actions()[0].trigger()
    assert QApplication.clipboard().text() == "Copied the log" and win.status_label.text() == "Copied the status text"
    shown = []  # 1.5.3: o menu abre acima do clique, como Rust e Zig (a linha de status e a ultima da janela)
    monkeypatch.setattr(type(menu), "popup", lambda m, at: shown.append(at + QPoint(0, m.sizeHint().height())))
    win.status_label.customContextMenuRequested.emit(p := QPoint(win.width(), 5))  # na borda direita: fica 4 px dentro
    assert shown == [QPoint(win.mapToGlobal(QPoint(win.width() - 4, 0)).x() - menu.sizeHint().width(), win.status_label.mapToGlobal(p).y())]
    # PR 32: palavra longa sem espaco na linha de baixo da aba Dados quebra em qualquer letra; Copiar sai sem U+200B
    win.info_label.setText(text := "a_" * 80 + ": rows 1 to 3 of 3")
    assert win.info_label.heightForWidth(100) > 6 * win.info_label.fontMetrics().height()  # sem quebra: 3 ou 4 linhas
    win.status_menu(win.info_label).actions()[0].trigger()
    assert QApplication.clipboard().text() == text
    win.info_label.setSelection(0, len(win.info_label.text()))  # tudo copiavel (10/12): so seleciona se o rotulo deixa
    QApplication.clipboard().clear()  # o Copiar do menu ja tinha posto o texto
    QTest.keyClick(win.info_label, Qt.Key.Key_C, Qt.KeyboardModifier.ControlModifier)
    assert QApplication.clipboard().text() == text  # Ctrl+C da selecao, sem U+200B


def test_log_panel_collapsed_shows_the_most_important_line(qtbot) -> None:
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    # recolhido por padrao; Exibir > Log e as setas (barra de status e cabecalho do painel); sem Ctrl+L (dono 10/12)
    assert win.log_dock.isHidden() and win.log_action.shortcut().isEmpty() and win.tables_action.shortcut().isEmpty()
    assert win.log_toggle.arrowType() == Qt.ArrowType.UpArrow and win.log_unread.isHidden()
    # uma fonte so (BRIEF 18 e): o Log e a caixa do SQL na fonte do app (Segoe UI 14 px); minimo de 3 linhas
    for box in (win.log_view, win.sql_edit, win.terms_edit, win.data_table, win.terms_table):
        assert box.font() == QApplication.font(), box.accessibleName()
    assert win.log_view.minimumHeight() >= 3 * win.log_view.fontMetrics().lineSpacing()

    # erro > aviso > ultima acao: com o painel recolhido, o erro fica na barra (destacado) mesmo depois de outra acao
    win._set_message(win.status_label, "SQL error: boom", error=True)
    win._set_message(win.status_label, "Export cancelled: x.csv not written", warning=True)
    for n in range(40):  # historico maior que o painel: ao abrir, o fim (a linha mais nova) fica visivel
        win.log(f"line {n}")
    win._set_message(win.status_label, "Loaded: a.duckdb (1 table)")
    assert win.status_label.text() == "SQL error: boom" and "color" in win.status_label.styleSheet()
    assert win.log_unread.text() == "(2)" and not win.log_unread.isHidden()
    # o contador fica a direita, a mensagem a esquerda (barra de baixo igual ao Go)
    assert win.log_unread.x() > win.status_label.x()

    # clique na mensagem reexibe o log e zera os nao lidos; a seta do cabecalho (1.5.3: a esquerda, como as outras 3) recolhe
    qtbot.mouseClick(win.status_label, Qt.MouseButton.LeftButton)
    assert not win.log_dock.isHidden() and win.log_unread.isHidden()
    assert (win.log_toggle.arrowType(), (h := win.log_dock.titleBarWidget().layout()).indexOf(win.log_collapse), h.indexOf(win.log_copy_button), h.indexOf(win.log_clear_button)) == (Qt.ArrowType.DownArrow, 0, h.count() - 2, h.count() - 1)
    assert "SQL error: boom" in win.log_view.toPlainText()
    bar = win.log_view.verticalScrollBar()
    qtbot.waitUntil(lambda: bar.maximum() > 0 and bar.value() == bar.maximum(), timeout=5000)
    assert win.log_dock.maximumHeight() <= max(round(win.height() * 0.25), win.log_view.minimumHeight() + 32)
    win.log_collapse.click()
    assert win.log_dock.isHidden()
    win.log_toggle.click()
    assert not win.log_dock.isHidden()
    # os dois botoes do Log com a mesma largura, a do texto maior de cada idioma, ate a borda da caixa do texto
    widths = {}
    for language in ("pt_BR", "es", "en"):
        win.set_language(language)
        copy, clear = win.log_copy_button, win.log_clear_button
        widths[language] = copy.width()
        assert copy.size() == clear.size() and copy.width() == max(copy.sizeHint().width(), clear.sizeHint().width())
    assert widths["en"] < widths["pt_BR"]
    win.log_clear_button.click()
    log_items = (win.copy_log_action, win.log_copy_button, win.log_clear_button)
    assert win.log_view.toPlainText() == "" and not any(item.isEnabled() for item in log_items)
    win.log("x")
    assert all(item.isEnabled() for item in log_items)
    again = MainWindow()  # proxima abertura: recolhido, mesmo tendo ficado aberto (BRIEF 18 d, igual nas 4)
    qtbot.addWidget(again)
    again.show()
    assert again.log_dock.isHidden() and not again.log_action.isChecked()


def test_the_language_already_on_screen_redoes_nothing(qtbot, monkeypatch) -> None:
    # A15 (actions.py: o idioma que ja esta nao refaz a tela; o Schema perderia as ocultas e larguras, como nas outras 3)
    win = MainWindow()
    qtbot.addWidget(win)
    calls: list[str] = []
    monkeypatch.setattr(win, "set_language", calls.append)
    other = next(code for code in i18n.LANGUAGES if code != i18n.language())
    win.language_actions[i18n.language()].trigger()
    win.language_actions[other].trigger()
    assert calls == [other]


def test_language_applies_at_once_and_is_saved(qtbot, people_db: Path) -> None:
    # igual nas 4 versoes: Configuracoes > Idioma troca os textos na hora (antes so ao reabrir), e fica gravado
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(people_db)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    settings_menu = win.settings_menu.actions()[1].menu()
    assert [a.text() for a in settings_menu.actions()] == ["English", "Português (Brasil)", "Español"]
    assert win.language_actions["en"].isChecked()

    try:
        win.language_actions["pt_BR"].trigger()
        assert QSettings().value("language") == "pt_BR"
        assert [a.text() for a in win.menuBar().actions()] == ["&Arquivo", "&Editar", "E&xibir", "&Configurações", "Aj&uda"]
        assert win.open_action.text() == "&Abrir..." and win.open_button.text() == "Abrir..."
        assert win.tabs.tabText(0) == "Dados" and win.tables_dock.windowTitle() == "Tabelas"
        assert win.table_list.headerItem().text(1) == "Linhas" and win.limit_label.text() == "&Linhas"
        # dono 16/12 (pedido 101): a dica diz o escopo e a tabela aberta
        hint = "Pesquisar em todas as tabelas" if win.scope_actions["all"].isChecked() else "Pesquisar na tabela atual empty_table"
        assert win.search_edit.placeholderText() == hint
        assert win.info_label.text() == "empty_table: mostrando 0 de 0 linhas"  # a barra da tabela tambem
        assert win.reader_label.text() == "Aberto via DuckDB"
        assert [win.schema_model.headerData(c, Qt.Orientation.Horizontal) for c in range(3)] == [
            "Coluna", "Tipo", "Aceita nulo"]
        assert [a.text() for a in win.header_menu(0).actions()][:2] == ["Ajustar coluna", "Ajustar todas as colunas"]
        assert [win.limit_combo.itemText(i) for i in range(5)] == ["50", "100", "500", "1000", "Ajustar à janela"]  # nas 4

        i18n.set_language(str(QSettings().value("language")))  # o que main() faz ao abrir: lembrado
        again = MainWindow()
        qtbot.addWidget(again)
        assert again.language_actions["pt_BR"].isChecked() and again.empty_label.text() == "Nenhum banco aberto"
        win.language_actions["es"].trigger()
        assert win.menuBar().actions()[0].text() == "&Archivo" and win.tabs.tabText(0) == "Datos"
        # o separador de milhar da contagem da lista e as larguras do Schema tambem acompanham
        win._fill_tables(["big", "empty_table", "people"], {"big": 1234, "empty_table": 0, "people": 3})
        win.language_actions["en"].trigger()
        assert win.table_list.topLevelItem(0).text(1) == "1,234"
        win.language_actions["pt_BR"].trigger()
        assert win.table_list.topLevelItem(0).text(1) == "1.234"
        header = win.schema_table.horizontalHeader()
        assert win.schema_table.columnWidth(2) >= header.fontMetrics().horizontalAdvance("Aceita nulo")
        win._fill_tables([], {})  # arquivo sem tabelas: "Nenhuma tabela" tambem troca
        win.language_actions["es"].trigger()
        assert win.info_label.text() == "Ninguna tabla"
    finally:
        win.set_language("en")  # os textos do Qt (qtbase) voltam ao ingles para os outros testes
    assert win.menuBar().actions()[0].text() == "&File" and win.info_label.text() == "No tables"


# nomes proprios e siglas que podem vir com maiuscula no meio da frase
PROPER = {"SQLite", "DuckDB", "Excel", "CSV", "UTF-8", "Access", "ODBC", "SQL", "NULL", "X11", "Wayland", "DISPLAY",
          "WAYLAND_DISPLAY", "GPL", "Ctrl+O", "Ctrl+F", "Ctrl+Enter", "Enter", "F5", "Windows", "Brasil",
          "MDB2SQL_ACCESS_READER", "Log", "X", "Microsoft",
          # nome da aba Pesquisa Avancada (13 d), como o dono escreveu
          "Search", "Pesquisa", "Avançada", "Búsqueda", "Avanzada"}
# "Copiar Dados" como o dono escreveu (29/11): Dados = o nome da aba, so neste botao (revisao 5.3)
PROPER_IN = {"terms.copy_rows": {"Dados", "Data", "Datos"},
             # pedido 102: as regras do ? citam o botao Preferencias... pelo nome (o exemplo com nome de pessoa saiu)
             **dict.fromkeys(("terms.help_rule2", "terms.help_rule4"), {"Preferências", "Preferences", "Preferencias"})}


def _title_case_words(key: str, text: str) -> list[str]:
    proper = PROPER | PROPER_IN.get(key, set())
    capitals = []
    for sentence in re.split(r"(?<=[.?!]) ", text.replace("&", "")):
        words = [w.rstrip(".") for w in re.findall(r"[\w+./-]+", sentence) if w.rstrip(".")]
        capitals += [w for w in words[1:] if w[0].isupper() and w not in proper and not w.isupper()]
    return capitals


def test_texts_have_no_title_case() -> None:
    # igual nas 4 versoes (redacao do Go): so a primeira palavra de cada frase com maiuscula ("Abrir banco", nao
    # "Abrir Banco")
    title_case = []
    for code in i18n.LANGUAGES:
        for key, text in i18n.catalog(code).items():
            if _title_case_words(key, text) and not key.startswith("language."):
                title_case.append((code, key, text))
    assert title_case == []
    # o nome da aba so vale com maiuscula no botao Copiar Dados; em outro texto ainda e erro
    assert _title_case_words("terms.copy_rows", "Copiar Dados") == []
    assert _title_case_words("export.table", "Exportar Dados") == ["Dados"]
    assert _title_case_words("export.table", "Export Data") == ["Data"]


def _placeholders(text: str) -> set[str]:
    return set(re.findall(r"{(\w+)}", text))


def test_catalogs_have_the_same_keys_and_placeholders() -> None:
    catalogs = {code: i18n.catalog(code) for code in i18n.LANGUAGES}
    keys = set(catalogs["en"])
    for code, catalog in catalogs.items():
        assert set(catalog) == keys, code
        for key, text in catalog.items():
            assert _placeholders(text) == _placeholders(catalogs["en"][key]), (code, key)
    # toda chave usada no codigo existe (as montadas com f-string conferidas pelos prefixos); estatica de proposito:
    # cobre caminhos que nenhum teste percorre (executando, tr() com chave ausente ja da KeyError)
    used, plural = set(), set()
    for path in (p for p in SRC.rglob("*.py") if p.name != "i18n.py"):
        used |= set(re.findall(r'tr\("([\w.]+)"', path.read_text(encoding="utf-8")))
        plural |= set(re.findall(r'counted\(\s*"([\w.]+)"', path.read_text(encoding="utf-8")))
    assert used - keys == set()
    # plural certo: "1 tabela" / "2 tabelas" (counted escolhe <chave>_one quando o numero e 1)
    # sem excecao: "status.sql_first" com 1 linha (e mais por vir) pedia uma chave que nao existia e a aba SQL virava erro
    # (1.5.3: a aba SQL conta com "sql.rows"; a chave antiga saiu do catalogo)
    assert plural and {f"{key}_one" for key in plural} | plural <= keys
    assert i18n.counted("sql.rows", 1) == "1 row"
    for prefix, names in (("theme.", THEMES), ("language.", i18n.LANGUAGES), ("filter.", ("sqlite", "duckdb",
                                                                                          "xlsx", "csv")),
                          ("export.done_", ("tables", "tables_one", "rows", "rows_one")),
                          ("", ("export.running_item", "save.running_item"))):  # 1.5.3: f"{running}_item" (exporting.py)
        assert {prefix + name for name in names} <= keys
    assert set(SCOPES.values()) <= keys
    assert json.loads((SRC / "resources" / "i18n" / "en.json").read_text(encoding="utf-8")) == catalogs["en"]


# textos que nao sao traduzidos: nomes de produto, codigo SQL e numeros
# (Sobre: versoes, autor, links; botoes internos do Qt, traduzidos pelo qtbase_<idioma>.qm)
NOT_TEXT = re.compile(r"(SQL|SELECT \* FROM \.\.\.|[\d,.]+|mdb2sql [\d.]+( - Python)?|GitHub|GitLab|"
                      r"MDB2SQL \(Python\)|Python .*|Qt [\d.]+|SQLite [\d.]+, DuckDB .*|dev|Mauricio Menon|(GitHub |GitLab )?https://\S+|"
                      r"GitHub https://\S+ / GitLab https://\S+|"
                      r"<a href=.*|Scroll Left|Scroll Right|Float|Close|◀|▶)")  # setas das paginas (13 h): sinais, nao texto


def test_no_ui_text_outside_the_catalogs(qtbot, people_db: Path, monkeypatch) -> None:
    # cada texto do catalogo ingles marcado com [[...]]: um texto de tela sem a marca veio de fora do catalogo
    marked = {key: f"[[{text}]]" for key, text in i18n.catalog("en").items()}
    marked["number.thousands"] = ","
    monkeypatch.setattr(i18n, "_catalog", marked)
    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(people_db)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    win.add_filter("label", "Ana")  # coluna da tabela aberta (empty_table): o filtro recarrega na hora, sem erro
    qtbot.waitUntil(lambda: win._busy == 0, timeout=30000)
    win.log_dock.show()
    win.show_about()
    win.choose_columns()

    texts: list[tuple[str, str]] = []
    for widget in QApplication.topLevelWidgets():
        if not widget.isVisible():
            continue
        texts.append(("title", widget.windowTitle().removeprefix("people.duckdb - ")))
        for child in [widget, *widget.findChildren(QLabel), *widget.findChildren(QAbstractButton),
                      *widget.findChildren(QLineEdit), *widget.findChildren(QDockWidget)]:
            texts.append(("tip", child.toolTip()))
            texts.append(("name", child.accessibleName()))
            if isinstance(child, (QLabel, QAbstractButton)):
                texts.append(("text", child.text()))
            if isinstance(child, QLineEdit):
                texts.append(("placeholder", child.placeholderText()))
            if isinstance(child, QDockWidget):
                texts.append(("dock", child.windowTitle()))
        for tabs in widget.findChildren(QTabWidget):
            texts += [("tab", tabs.tabText(i)) for i in range(tabs.count())]
        for action in widget.findChildren(QAction):
            texts += [("action", action.text()), ("action tip", action.toolTip())]
        for menu in widget.findChildren(QMenu):
            texts.append(("menu", menu.title()))
    texts += [("status menu", a.text()) for a in win.status_menu(win.info_label).actions()]
    texts += [("header menu", a.text()) for a in win.header_menu(0).actions()]

    outside = []
    for kind, text in texts:
        bare = text.replace("&", "")
        while (inner := re.sub(r"\[\[[^\[\]]*\]\]", "", bare)) != bare:  # marcas aninhadas: "[[[[Build]]:]]"
            bare = inner
        # o que sobra fora das marcas so pode ser dado (nome de tabela/coluna/arquivo, valor) ou nome de produto
        # (o menu do cabecalho lista as colunas da tabela aberta: code, label) ou o nome de tecla do item Pesquisar termos
        data = r"\tEnter$|people\.duckdb|people|empty_table|label = 'Ana'|code|label|×|[\s:;()\-]"
        leftover = re.sub(data, "", bare)
        if leftover and not NOT_TEXT.fullmatch(text.replace("&", "").strip()):
            outside.append((kind, text))
    assert outside == [], "\n".join(map(repr, outside))
