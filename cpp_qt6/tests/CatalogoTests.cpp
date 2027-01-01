// Self-contained QtTest suite for CatalogoSqlite (zero QSKIP; synthetic SQLite in QTemporaryDir).
#include "infra/CatalogoSqlite.h"

#include <QByteArray>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QString>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>

namespace {

    void execOrFail(QSqlDatabase& db, const QString& sql) {
        QSqlQuery q(db);
        QVERIFY2(q.exec(sql), qPrintable(q.lastError().text() + QStringLiteral(" | ") + sql));
    }

    // Builds a synthetic database with 12 tables + 1 view ATIVOS (MEDIDA_01 has 300 rows)
    // so the baseline test names run deterministically without external fixtures.
    void criarBancoPadrao(const QTemporaryDir& dir, QString& outPath) {
        outPath = dir.filePath(QStringLiteral("padrao.sqlite"));
        const QString conn = QStringLiteral("seed_padrao");
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
            db.setDatabaseName(outPath);
            QVERIFY2(db.open(), qPrintable(db.lastError().text()));
            execOrFail(db, QStringLiteral(
                               "CREATE TABLE MEDIDA_01 ("
                               "id INTEGER PRIMARY KEY, nome TEXT NOT NULL, valor REAL, nota TEXT, "
                               "bruto BLOB)"));
            execOrFail(db, QStringLiteral("BEGIN"));
            QSqlQuery ins(db);
            ins.prepare(QStringLiteral(
                "INSERT INTO MEDIDA_01 (id, nome, valor, nota, bruto) VALUES (?, ?, ?, ?, ?)"));
            for (int i = 1; i <= 300; ++i) {
                ins.addBindValue(i);
                ins.addBindValue(QStringLiteral("Item_%1").arg(i, 3, 10, QLatin1Char('0')));
                if (i % 10 == 0) {
                    ins.addBindValue(QVariant(QMetaType(QMetaType::Double)));
                } else {
                    ins.addBindValue(static_cast<double>(i) * 1.5);
                }
                if (i == 1) {
                    ins.addBindValue(QStringLiteral("100% literal_under\\slash"));
                } else if (i == 2) {
                    ins.addBindValue(QStringLiteral("alpha beta gamma"));
                } else if (i == 3) {
                    ins.addBindValue(QStringLiteral(""));
                } else if (i % 5 == 0) {
                    ins.addBindValue(QVariant(QMetaType(QMetaType::QString)));
                } else {
                    ins.addBindValue(QStringLiteral("obs %1").arg(i));
                }
                ins.addBindValue(i == 4 ? QVariant(QByteArray("\x01\x00\x02\x7f", 4))
                                        : QVariant(QMetaType(QMetaType::QByteArray)));
                QVERIFY2(ins.exec(), qPrintable(ins.lastError().text()));
            }
            execOrFail(db, QStringLiteral("COMMIT"));

            for (int t = 2; t <= 12; ++t) {
                execOrFail(db,
                           QStringLiteral("CREATE TABLE TABELA_%1 (id INTEGER PRIMARY KEY, x TEXT)")
                               .arg(t, 2, 10, QLatin1Char('0')));
                execOrFail(db, QStringLiteral("INSERT INTO TABELA_%1 (id, x) VALUES (1, 'ok')")
                                   .arg(t, 2, 10, QLatin1Char('0')));
            }
            execOrFail(db, QStringLiteral("CREATE VIEW ATIVOS AS SELECT id, nome FROM MEDIDA_01 "
                                          "WHERE id <= 10"));
            db.close();
        }
        QSqlDatabase::removeDatabase(conn);
    }

    // Builds a database with hostile identifiers and a broken view.
    void criarBancoHostil(const QTemporaryDir& dir, QString& outPath) {
        outPath = dir.filePath(QStringLiteral("hostil com espaco.sqlite"));
        const QString conn = QStringLiteral("seed_hostil");
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
            db.setDatabaseName(outPath);
            QVERIFY2(db.open(), qPrintable(db.lastError().text()));
            execOrFail(db, QStringLiteral("CREATE TABLE \"a\"\"b c\" ("
                                          "\"col\"\"1\" INTEGER, \"desc 'x'\" TEXT)"));
            execOrFail(db, QStringLiteral("INSERT INTO \"a\"\"b c\" VALUES (2, 'dois'), "
                                          "(10, 'dez'), (NULL, 'nulo')"));
            execOrFail(db, QStringLiteral("CREATE TABLE temp_base (id INTEGER)"));
            execOrFail(db, QStringLiteral("CREATE VIEW view_quebrada AS SELECT * FROM temp_base"));
            execOrFail(db, QStringLiteral("DROP TABLE temp_base"));
            execOrFail(db, QStringLiteral("CREATE TABLE vazia (k INTEGER, v TEXT)"));
            db.close();
        }
        QSqlDatabase::removeDatabase(conn);
    }

} // namespace

class CatalogoTests : public QObject {
    Q_OBJECT

private slots:
    void listaTreze() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString path;
        criarBancoPadrao(dir, path);
        QVERIFY(!path.isEmpty());

        mdb2sql::CatalogoSqlite catalogo;
        QVERIFY2(catalogo.abrir(path), qPrintable(catalogo.erro()));
        const auto entradas = catalogo.listarEntradas();
        QVERIFY2(entradas.has_value(), qPrintable(catalogo.erro()));
        QCOMPARE(entradas->size(), 13); // 12 tables + view ATIVOS
        QCOMPARE(entradas->first().nome, QStringLiteral("ATIVOS")); // alphabetical order
        const auto contagem = catalogo.contarTabela(entradas->first().nome);
        QVERIFY2(contagem.ok, qPrintable(contagem.erro));
        QCOMPARE(contagem.linhas, qint64(10));
        const auto visoes = std::count_if(entradas->cbegin(), entradas->cend(),
                                          [](const mdb2sql::EntradaCatalogo& e) { return e.visao; });
        QVERIFY(visoes == 1);
    }

    void primeiraPaginaTem100() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString path;
        criarBancoPadrao(dir, path);
        QVERIFY(!path.isEmpty());

        mdb2sql::CatalogoSqlite catalogo;
        QVERIFY2(catalogo.abrir(path), qPrintable(catalogo.erro()));
        mdb2sql::ConsultaPagina req;
        req.tabela = QStringLiteral("MEDIDA_01");
        req.limite = 100;
        const auto pagina = catalogo.paginaTabela(req);
        QVERIFY2(pagina.has_value(), qPrintable(catalogo.erro()));
        QCOMPARE(pagina->linhas.size(), 100);
        QCOMPARE(pagina->totalFiltrado, qint64(300));
        QVERIFY(!pagina->colunas.isEmpty());
        QCOMPARE(pagina->linhas.first().size(), pagina->colunas.size());
    }

    void arquivoInexistenteFalhaSemCriarArquivo() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        mdb2sql::CatalogoSqlite catalogo;
        const QString inexistente = dir.filePath(QStringLiteral("nao_existe.sqlite"));
        QVERIFY(!catalogo.abrir(inexistente));
        QVERIFY(!catalogo.erro().isEmpty());
        QVERIFY(!catalogo.aberto());
        QVERIFY(!QFile::exists(inexistente));
    }

    void diretorioEArquivoLixoFalham() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        mdb2sql::CatalogoSqlite catalogo;
        QVERIFY(!catalogo.abrir(dir.path()));
        QVERIFY(!catalogo.aberto());

        const QString lixo = dir.filePath(QStringLiteral("texto.sqlite"));
        QFile f(lixo);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not a sqlite file at all");
        f.close();
        QVERIFY(!catalogo.abrir(lixo));
        QVERIFY(!catalogo.aberto());
    }

    void viewQuebradaIsoladaEIdentificadoresHostis() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString path;
        criarBancoHostil(dir, path);
        QVERIFY(!path.isEmpty());

        mdb2sql::CatalogoSqlite catalogo;
        QVERIFY2(catalogo.abrir(path), qPrintable(catalogo.erro()));
        const auto entradas = catalogo.listarEntradas();
        QVERIFY2(entradas.has_value(), qPrintable(catalogo.erro()));
        QCOMPARE(entradas->size(), 3);

        const QString tabelaHostil = QStringLiteral("a\"b c");
        const auto cntOk = catalogo.contarTabela(tabelaHostil);
        QVERIFY2(cntOk.ok, qPrintable(cntOk.erro));
        QCOMPARE(cntOk.linhas, qint64(3));

        const auto cntQuebrada = catalogo.contarTabela(QStringLiteral("view_quebrada"));
        QVERIFY(!cntQuebrada.ok);
        QVERIFY(!cntQuebrada.erro.isEmpty());

        const auto esq = catalogo.esquemaTabela(tabelaHostil);
        QVERIFY2(esq.has_value(), qPrintable(catalogo.erro()));
        QCOMPARE(esq->size(), 2);
        QCOMPARE(esq->at(0).nome, QStringLiteral("col\"1"));
        QVERIFY(esq->at(0).ehNumerica);
        QCOMPARE(esq->at(1).nome, QStringLiteral("desc 'x'"));

        // Numeric sort with NULL last on hostile table/column names
        mdb2sql::ConsultaPagina req;
        req.tabela = tabelaHostil;
        req.colunaOrdem = QStringLiteral("col\"1");
        req.ordemDesc = false;
        const auto pagAsc = catalogo.paginaTabela(req);
        QVERIFY2(pagAsc.has_value(), qPrintable(catalogo.erro()));
        QCOMPARE(pagAsc->linhas.size(), 3);
        QCOMPARE(pagAsc->linhas.at(0).at(0).toInt(), 2);
        QCOMPARE(pagAsc->linhas.at(1).at(0).toInt(), 10);
        QVERIFY(pagAsc->linhas.at(2).at(0).isNull());

        req.ordemDesc = true;
        const auto pagDesc = catalogo.paginaTabela(req);
        QVERIFY2(pagDesc.has_value(), qPrintable(catalogo.erro()));
        QCOMPARE(pagDesc->linhas.at(0).at(0).toInt(), 10);
        QCOMPARE(pagDesc->linhas.at(1).at(0).toInt(), 2);
        QVERIFY(pagDesc->linhas.at(2).at(0).isNull());
    }

    void paginacaoBuscaFiltrosEColunaInvalida() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString path;
        criarBancoPadrao(dir, path);
        QVERIFY(!path.isEmpty());

        mdb2sql::CatalogoSqlite catalogo;
        QVERIFY2(catalogo.abrir(path), qPrintable(catalogo.erro()));

        // Wildcard literals (%, _, \) must not act as SQL wildcards
        mdb2sql::ConsultaPagina req;
        req.tabela = QStringLiteral("MEDIDA_01");
        req.busca = QStringLiteral("100% literal_under\\slash");
        const auto pagLit = catalogo.paginaTabela(req);
        QVERIFY2(pagLit.has_value(), qPrintable(catalogo.erro()));
        QCOMPARE(pagLit->totalFiltrado, qint64(1));
        QCOMPARE(pagLit->linhas.first().at(0).toInt(), 1);

        // Multi-word out-of-order search
        req.busca = QStringLiteral("GAMMA alpha");
        const auto pagMulti = catalogo.paginaTabela(req);
        QVERIFY2(pagMulti.has_value(), qPrintable(catalogo.erro()));
        QCOMPARE(pagMulti->totalFiltrado, qint64(1));
        QCOMPARE(pagMulti->linhas.first().at(0).toInt(), 2);

        // Exact filter: IS NULL vs empty string "" vs REAL vs BLOB
        req.busca.clear();
        req.filtros = {{QStringLiteral("nota"), QVariant(), QString(), true}};
        const auto pagNull = catalogo.paginaTabela(req);
        QVERIFY2(pagNull.has_value(), qPrintable(catalogo.erro()));
        QCOMPARE(pagNull->totalFiltrado, qint64(60)); // multiples of 5 in 1..300

        req.filtros = {{QStringLiteral("nota"), QStringLiteral(""), QString(), false}};
        const auto pagVazio = catalogo.paginaTabela(req);
        QVERIFY2(pagVazio.has_value(), qPrintable(catalogo.erro()));
        QCOMPARE(pagVazio->totalFiltrado, qint64(1)); // row 3 only

        // REAL filter preserves numeric type (42.0 matches row 28 where valor = 28 * 1.5 = 42.0)
        req.filtros = {{QStringLiteral("valor"), QVariant(42.0), QStringLiteral("42"), false}};
        const auto pagReal = catalogo.paginaTabela(req);
        QVERIFY2(pagReal.has_value(), qPrintable(catalogo.erro()));
        QCOMPARE(pagReal->totalFiltrado, qint64(1));
        QCOMPARE(pagReal->linhas.first().at(0).toInt(), 28);

        // BLOB filter preserves raw bytes
        req.filtros = {{QStringLiteral("bruto"), QVariant(QByteArray("\x01\x00\x02\x7f", 4)),
                        QStringLiteral("<BLOB 4 bytes>"), false}};
        const auto pagBlob = catalogo.paginaTabela(req);
        QVERIFY2(pagBlob.has_value(), qPrintable(catalogo.erro()));
        QCOMPARE(pagBlob->totalFiltrado, qint64(1));
        QCOMPARE(pagBlob->linhas.first().at(0).toInt(), 4);

        // Failed open of a second database preserves the currently open database
        QVERIFY(!catalogo.abrir(dir.filePath(QStringLiteral("nao_existe_2.sqlite"))));
        QVERIFY(catalogo.aberto());
        QCOMPARE(catalogo.caminho(), path);
        const auto cntAposFalha = catalogo.contarTabela(QStringLiteral("MEDIDA_01"));
        QVERIFY(cntAposFalha.ok);
        QCOMPARE(cntAposFalha.linhas, qint64(300));

        // Offset past end returns empty rows with columns preserved; negative limit clamped
        req.filtros.clear();
        req.limite = -5;
        req.deslocamento = 999;
        const auto pagFim = catalogo.paginaTabela(req);
        QVERIFY2(pagFim.has_value(), qPrintable(catalogo.erro()));
        QCOMPARE(pagFim->linhas.size(), 0);
        QCOMPARE(pagFim->totalFiltrado, qint64(300));
        QCOMPARE(pagFim->colunas.size(), 5);

        // Invalid sort column rejected
        req.deslocamento = 0;
        req.colunaOrdem = QStringLiteral("id; DROP TABLE MEDIDA_01");
        QVERIFY(!catalogo.paginaTabela(req).has_value());
    }

    void sqlSomenteLeituraValidacaoEExecucao() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString path;
        criarBancoPadrao(dir, path);
        QVERIFY(!path.isEmpty());

        // Accepted forms
        QVERIFY(mdb2sql::ehConsultaSomenteLeitura(QStringLiteral("SELECT 1;")));
        QVERIFY(mdb2sql::ehConsultaSomenteLeitura(
            QStringLiteral("-- comment\n/* block */ SELECT ';' AS semi;")));
        QVERIFY(mdb2sql::ehConsultaSomenteLeitura(
            QStringLiteral("WITH c AS (SELECT 1 AS a) SELECT * FROM c")));
        QVERIFY(mdb2sql::ehConsultaSomenteLeitura(
            QStringLiteral("EXPLAIN QUERY PLAN SELECT * FROM MEDIDA_01")));
        QVERIFY(mdb2sql::ehConsultaSomenteLeitura(QStringLiteral("PRAGMA table_info(MEDIDA_01)")));
        QVERIFY(mdb2sql::ehConsultaSomenteLeitura(QStringLiteral("PRAGMA page_count")));

        // Rejected forms
        QVERIFY(!mdb2sql::ehConsultaSomenteLeitura(QStringLiteral("   ")));
        QVERIFY(!mdb2sql::ehConsultaSomenteLeitura(QStringLiteral("DELETE FROM MEDIDA_01")));
        QVERIFY(!mdb2sql::ehConsultaSomenteLeitura(
            QStringLiteral("SELECT 1; DROP TABLE MEDIDA_01")));
        QVERIFY(!mdb2sql::ehConsultaSomenteLeitura(
            QStringLiteral("WITH c AS (SELECT 1) DELETE FROM MEDIDA_01")));
        QVERIFY(!mdb2sql::ehConsultaSomenteLeitura(QStringLiteral("PRAGMA journal_mode = WAL")));
        QVERIFY(!mdb2sql::ehConsultaSomenteLeitura(QStringLiteral("PRAGMA optimize")));
        QVERIFY(!mdb2sql::ehConsultaSomenteLeitura(
            QStringLiteral("EXPLAIN PRAGMA journal_mode = WAL")));
        QVERIFY(!mdb2sql::ehConsultaSomenteLeitura(
            QStringLiteral("EXPLAIN QUERY PLAN PRAGMA optimize")));
        QVERIFY(!mdb2sql::ehConsultaSomenteLeitura(
            QStringLiteral("PRAGMA writable_schema(1)")));
        QVERIFY(!mdb2sql::ehConsultaSomenteLeitura(QStringLiteral("ATTACH 'x.db' AS x")));
        QVERIFY(!mdb2sql::ehConsultaSomenteLeitura(QStringLiteral("SELECT 'unterminated")));

        mdb2sql::CatalogoSqlite catalogo;
        QVERIFY2(catalogo.abrir(path), qPrintable(catalogo.erro()));

        // Limit + truncation on SELECT and non-subqueryable PRAGMA
        const auto resSel =
            catalogo.executarSqlSomenteLeitura(QStringLiteral("SELECT id, nome FROM MEDIDA_01"), 25);
        QVERIFY2(resSel.has_value(), qPrintable(catalogo.erro()));
        QCOMPARE(resSel->linhas.size(), 25);
        QVERIFY(resSel->truncado);

        const auto resPragma =
            catalogo.executarSqlSomenteLeitura(QStringLiteral("PRAGMA table_info(MEDIDA_01)"), 10);
        QVERIFY2(resPragma.has_value(), qPrintable(catalogo.erro()));
        QCOMPARE(resPragma->linhas.size(), 5);
        QVERIFY(!resPragma->truncado);

        QVERIFY(!catalogo
                     .executarSqlSomenteLeitura(QStringLiteral("DELETE FROM MEDIDA_01"), 10)
                     .has_value());
    }
};

QTEST_GUILESS_MAIN(CatalogoTests)

#include "CatalogoTests.moc"
