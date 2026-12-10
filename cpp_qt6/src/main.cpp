// mdb2sql, C++/Qt6 Widgets proof of concept: mdb2sql_cpp_qt6 [--escuro] [arquivo.sqlite]
#include "ui/JanelaPrincipal.h"
#include "ui/Tema.h"

#include <QApplication>
#include <QStringList>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("mdb2sql"));

    QString arquivo;
    bool escuro = false;
    for (const QString& argumento : app.arguments().mid(1)) {
        if (argumento == QStringLiteral("--escuro")) {
            escuro = true;
        } else {
            arquivo = argumento;
        }
    }
    mdb2sql::tema::aplicar(app, escuro);

    mdb2sql::JanelaPrincipal janela;
    janela.show();
    if (!arquivo.isEmpty()) {
        janela.abrirBanco(arquivo);
    }
    return QApplication::exec();
}
