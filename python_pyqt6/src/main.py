#!/usr/bin/env python3

# Entry point da aplicacao PyQt6 - cria janela e inicia event loop
# !T: sys.argv allows CLI args, QApplication manages event loop and system resources

import os
import sys
from pathlib import Path

from PyQt6.QtCore import QCoreApplication, Qt
from PyQt6.QtWidgets import QApplication

from backend.database_tasks import database_path_from_env
from shared import i18n
from shared.display import Notice, linux_choice
from shared.i18n import tr
from ui.dialogs import DisplayWarning
from ui.main_window import MainWindow
from ui.preferences import app_settings, apply_theme, load_qt_texts
from ui.theme import FONTS, WINDOWS_PLATFORM

# !T: sys.argv permite passar argumentos via linha de comando
# !T: QApplication gerencia event loop, temas, recursos do sistema


def show_display_warning(window: MainWindow, notice: Notice) -> DisplayWarning:
    box = DisplayWarning(notice, window)
    box.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose)
    window.log(notice.text(), "warning")
    box.open()
    return box


def main():
    # Define metadados da aplicacao (antes do QApplication: o idioma gravado decide o texto do aviso de tela)
    QCoreApplication.setApplicationName("MDB2SQL")
    QCoreApplication.setOrganizationName("MDB2SQL")
    QCoreApplication.setOrganizationDomain("mdb2sql.local")
    # Configuracoes > Idioma (padrao portugues, dono 07/12)
    language = i18n.set_language(str(app_settings().value("language", i18n.DEFAULT)))

    # Linux: X11 primeiro, Wayland so como reserva (com aviso); sem nenhum dos dois, erro no stderr
    display_warning, ours = None, False
    if sys.platform.startswith("linux"):
        platform, display_warning = linux_choice(os.environ)
        if platform == "":
            print(display_warning.text(), file=sys.stderr)
            sys.exit(1)
        if platform:
            os.environ["QT_QPA_PLATFORM"], ours = platform, True
    elif sys.platform == "win32":  # dono 10/12: o FreeType do Qt, a letra em cinza do WebView2 (o DirectWrite so faz ClearType)
        os.environ.setdefault("QT_QPA_PLATFORM", WINDOWS_PLATFORM)

    # Cria aplicacao Qt - cada app PyQt6 precisa exatamente 1 QApplication
    app = QApplication(sys.argv)
    font = app.font()
    font.setPointSizeF(FONTS["font"])
    app.setFont(font)
    # Tema claro/escuro segue o sistema pelo estilo nativo (windows11, macOS, Fusion)
    # !T: The Windows 10 style ("windowsvista") has no dark mode; Fusion follows the system scheme
    if app.style().objectName() == "windowsvista":
        app.setStyle("Fusion")
    # Configuracoes > Tema gravado na execucao anterior (sistema, claro ou escuro)
    apply_theme(str(app_settings().value("theme", "system")))
    # Tema "sistema": o Windows trocou entre claro e escuro com o programa aberto, as cores do app trocam junto
    app.styleHints().colorSchemeChanged.connect(lambda _: apply_theme(str(app_settings().value("theme", "system"))))
    # os textos do proprio Qt (menu de contexto dos campos) no idioma escolhido; trocam junto com Configuracoes > Idioma
    load_qt_texts(language)

    # Cria e mostra janela principal
    window = MainWindow()
    window.show()
    if ours and app.platformName() != "xcb":
        # o Qt caiu no Wayland (reserva): aviso a cada abertura enquanto o X11 nao servir; texto copiavel e no Log
        show_display_warning(window, display_warning or Notice([tr("display.using_wayland")], "", None))

    # Abre o banco passado na linha de comando; sem argumento usa MDB2SQL_DB_PATH ou o default (so ao iniciar; F5 sem
    # banco aberto mostra a caixa de escolher arquivo)
    # !T: app.arguments() has the Qt-specific options already removed
    arguments = app.arguments()[1:]
    if arguments:
        window.open_database(Path(arguments[0]))
    elif database_path_from_env().is_file():
        window.open_database(database_path_from_env())

    # Inicia event loop - app fica rodando ate fechar janela
    # !T: sys.exit() ensures proper cleanup on shutdown
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
