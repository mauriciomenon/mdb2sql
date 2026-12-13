import os
import sys
from pathlib import Path

import duckdb
import pytest
from PyQt6.QtCore import QSettings
from PyQt6.QtGui import QFont, QFontDatabase

from backend import temp_store
from shared import i18n

# !T: Qt tests need no display (CI); set before any QApplication exists
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")


@pytest.fixture(autouse=True)
def isolated_settings(tmp_path_factory, monkeypatch):
    # QSettings em arquivo .ini temporario: os testes nao tocam no registro do usuario
    QSettings.setDefaultFormat(QSettings.Format.IniFormat)
    QSettings.setPath(QSettings.Format.IniFormat, QSettings.Scope.UserScope, str(tmp_path_factory.mktemp("settings")))
    # os testes da aba Dados partem de Tabela atual; o padrao de fabrica (Todas as tabelas) tem teste proprio
    QSettings().setValue("search_scope", "table")
    monkeypatch.delenv("MDB2SQL_ACCESS_READER", raising=False)
    # pastas temporarias das sessoes (SQLite convertidos) dentro do tmp do teste; textos em ingles (padrao)
    sessions = tmp_path_factory.mktemp("sessions")
    monkeypatch.setattr(temp_store, "temp_folders", lambda: [sessions])
    monkeypatch.delenv("MDB2SQL_SETTINGS", raising=False)
    i18n.set_language("en")
    # as perguntas ao sair sao modais (exec): nos testes respondem "Sair", salvo quando o teste troca
    from ui.exit_flow import EXIT
    from ui.main_window import MainWindow

    monkeypatch.setattr(MainWindow, "ask_exit", lambda _self, _source: EXIT)
    monkeypatch.setattr(MainWindow, "ask_export_running", lambda _self, _name: EXIT)


@pytest.fixture(autouse=True)
def theme_untouched(qapp):
    # o tema (paleta e folha de estilo do app) aplicado por um teste nao passa para o seguinte
    palette, sheet, style = qapp.palette(), qapp.styleSheet(), qapp.style().name()
    yield
    if qapp.styleSheet() != sheet:
        qapp.setStyleSheet(sheet)
    if qapp.palette() != palette:
        qapp.setPalette(palette)
    # o estilo tambem: com a folha de estilo ligada o teste nao le o nome do estilo de antes e nao consegue devolve-lo
    # (o windows11 de um teste de geometria passava para os seguintes: menu de 31 px em vez de 30)
    if qapp.style().name() != style:
        qapp.setStyle(style)


@pytest.fixture
def real_font(qapp):
    """No Windows o modo offscreen nao acha as fontes do sistema e mede com uma fonte generica (botoes de 446 px, a
    pergunta de exportar presa nos 800 px da tela virtual): carrega a Segoe UI, a do app no Windows. No Linux o
    offscreen ja usa as fontes do fontconfig."""
    before = qapp.font()
    segoe = Path(r"C:\Windows\Fonts\segoeui.ttf")
    if sys.platform == "win32" and segoe.exists():
        QFontDatabase.addApplicationFont(str(segoe))
        qapp.setFont(QFont("Segoe UI", 9))
    yield
    qapp.setFont(before)


@pytest.fixture
def people_db(tmp_path: Path) -> Path:
    db_file = tmp_path / "people.duckdb"
    conn = duckdb.connect(str(db_file))
    conn.execute("CREATE TABLE people (id INTEGER NOT NULL, name VARCHAR, score DOUBLE)")
    conn.execute("INSERT INTO people VALUES (1, 'Ana', 9.5), (2, 'Bruno', NULL), (10, 'carla', 7.25)")
    conn.execute("CREATE TABLE empty_table (code INTEGER, label VARCHAR)")
    conn.close()
    return db_file


@pytest.fixture
def window(qtbot, people_db: Path):
    from ui.main_window import MainWindow

    win = MainWindow()
    qtbot.addWidget(win)
    win.show()
    win.open_database(people_db)
    qtbot.waitUntil(lambda: win.loaded_table is not None and win._busy == 0, timeout=30000)
    return win
