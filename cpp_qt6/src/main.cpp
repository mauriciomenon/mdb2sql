// mdb2sql (C++/Qt6 Widgets): mdb2sql_cpp_qt6 [--claro|--escuro] [arquivo.sqlite]
#include "ui/JanelaPrincipal.h"
#include "ui/Tema.h"

#include <QApplication>
#include <QIcon>
#include <QStringList>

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
    mdb2sql::tema::Modo modo = mdb2sql::tema::Modo::Sistema;
    for (const QString& argumento : app.arguments().mid(1)) {
        if (argumento == QStringLiteral("--escuro")) {
            modo = mdb2sql::tema::Modo::Escuro;
        } else if (argumento == QStringLiteral("--claro")) {
            modo = mdb2sql::tema::Modo::Claro;
        } else {
            arquivo = argumento;
        }
    }
    const bool escuro = mdb2sql::tema::aplicar(app, modo);

    mdb2sql::JanelaPrincipal janela(escuro);
    janela.show();
    if (!arquivo.isEmpty()) {
        janela.abrirBanco(arquivo);
    }
    return QApplication::exec();
}
