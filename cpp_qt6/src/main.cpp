// mdb2sql (C++/Qt6 Widgets): mdb2sql_cpp_qt6 [--claro|--escuro] [arquivo.sqlite]
#include "ui/JanelaPrincipal.h"
#include "ui/Tema.h"

#include <QApplication>
#include <QIcon>
#include <QStringList>

#include <chrono>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cstdlib>
#endif

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("mdb2sql"));
    QApplication::setApplicationVersion(QStringLiteral(MDB2SQL_VERSAO));
    QIcon iconeApp(QStringLiteral(":/recursos/mdb2sql.ico"));
    if (iconeApp.availableSizes().isEmpty()) {
        iconeApp = QIcon(QStringLiteral(":/recursos/mdb2sql.png"));
    }
    QApplication::setWindowIcon(iconeApp);

    QString arquivo;
    mdb2sql::tema::Modo modo = mdb2sql::lerPreferencias().modo; // an argument is only for this run
    for (const QString& argumento : app.arguments().mid(1)) {
        if (argumento == QStringLiteral("--escuro")) {
            modo = mdb2sql::tema::Modo::Escuro;
        } else if (argumento == QStringLiteral("--claro")) {
            modo = mdb2sql::tema::Modo::Claro;
        } else {
            arquivo = argumento;
        }
    }
    mdb2sql::tema::aplicar(app, modo);

    mdb2sql::JanelaPrincipal janela(modo);
    janela.show();
    if (!arquivo.isEmpty()) {
        janela.abrirBanco(arquivo);
    }
    const int codigo = QApplication::exec();
    // Qt gives no way to interrupt SQLite: a long query must not keep a closed program alive.
    // The files are open read-only, and an export that did not end leaves only its temporary file.
    constexpr std::chrono::seconds kPrazoEncerrar{2};
    if (!janela.encerrarTrabalho(kPrazoEncerrar)) {
#ifdef Q_OS_WIN
        TerminateProcess(GetCurrentProcess(), static_cast<UINT>(codigo));
#else
        std::_Exit(codigo);
#endif
    }
    return codigo;
}
