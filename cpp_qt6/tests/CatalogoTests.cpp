// QtTest of the read-only catalog against the generated audit database (never the owner's).
#include "infra/CatalogoSqlite.h"

#include <QByteArray>
#include <QString>
#include <QTest>

#include <algorithm>

class CatalogoTests : public QObject {
    Q_OBJECT

private:
    static QString caminhoBanco() { return QString::fromLocal8Bit(qgetenv("MDB2SQL_TEST_DB")); }

private slots:
    void listaTreze() {
        if (caminhoBanco().isEmpty())
            QSKIP("MDB2SQL_TEST_DB not set (path of the generated medio.sqlite)");
        mdb2sql::CatalogoSqlite catalogo;
        QVERIFY2(catalogo.abrir(caminhoBanco()), qPrintable(catalogo.erro()));
        const auto entradas = catalogo.entradas();
        QVERIFY2(entradas.has_value(), qPrintable(catalogo.erro()));
        QCOMPARE(entradas->size(), 13); // 12 tables + the view ATIVOS
        QCOMPARE(entradas->first().nome, QStringLiteral("MEDIDA_01")); // file order
        QCOMPARE(entradas->first().linhas, qint64(300));
        const auto visoes = std::count_if(entradas->cbegin(), entradas->cend(),
                                          [](const mdb2sql::EntradaCatalogo& e) { return e.visao; });
        QVERIFY(visoes == 1);
    }

    void primeiraPaginaTem100() {
        if (caminhoBanco().isEmpty())
            QSKIP("MDB2SQL_TEST_DB not set (path of the generated medio.sqlite)");
        mdb2sql::CatalogoSqlite catalogo;
        QVERIFY2(catalogo.abrir(caminhoBanco()), qPrintable(catalogo.erro()));
        const auto pagina = catalogo.primeirasLinhas(QStringLiteral("MEDIDA_01"), 100);
        QVERIFY2(pagina.has_value(), qPrintable(catalogo.erro()));
        QCOMPARE(pagina->linhas.size(), 100);
        QVERIFY(!pagina->colunas.isEmpty());
        QCOMPARE(pagina->linhas.first().size(), pagina->colunas.size());
    }

    void arquivoInexistenteFalhaSemCriarArquivo() {
        mdb2sql::CatalogoSqlite catalogo;
        const QString inexistente = QStringLiteral("C:/nao_existe_mdb2sql/x.sqlite");
        QVERIFY(!catalogo.abrir(inexistente));
        QVERIFY(!catalogo.erro().isEmpty());
        QVERIFY(!catalogo.aberto());
    }
};

QTEST_GUILESS_MAIN(CatalogoTests)

#include "CatalogoTests.moc"
