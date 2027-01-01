// Self-contained QtTest suite for the Access converter and the CSV / SQLite exporters (zero QSKIP).
// The real conversion uses tests/data/mdb2sql_test.mdb (generic fixture: Tipos, Medicoes de campo, Vazia).
#include "dominio/Arquivos.h"
#include "infra/CatalogoSqlite.h"
#include "infra/ConversorAccess.h"
#include "infra/Exportador.h"
#include "infra/WorkerBanco.h"

#include "AuxiliarTestes.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>

using mdb2sql::testes::criarBancoSql;
using mdb2sql::testes::lerArquivo;

namespace {

    const QString fixtureMdb = QStringLiteral(MDB2SQL_SOURCE_DIR "/tests/data/mdb2sql_test.mdb");
    const QString mdbtoolsDev =
        QStringLiteral(MDB2SQL_SOURCE_DIR "/../zig_imgui/.tools/mdbtools-1.0.1");
    const QByteArray bomUtf8("\xEF\xBB\xBF", 3);

    void criarBancoExport(const QTemporaryDir& dir, QString& outPath) {
        outPath = dir.filePath(QStringLiteral("export.sqlite"));
        criarBancoSql(outPath,
                      {QStringLiteral("CREATE TABLE \"Medição\" (id INTEGER PRIMARY KEY, nome TEXT, "
                                      "valor REAL, bruto BLOB)"),
                       QStringLiteral("INSERT INTO \"Medição\" VALUES (1, 'Ação \"x\"', 1.5, NULL)"),
                       QStringLiteral("INSERT INTO \"Medição\" VALUES (2, 'linha1' || char(10) || "
                                      "'linha2', NULL, x'01FF')"),
                       QStringLiteral("INSERT INTO \"Medição\" VALUES (3, 'a,b', 42.0, NULL)")});
    }

    // Binds converted cells into an in-memory SQLite and returns typeof() of each one.
    QStringList tiposGravados(const QVariantList& valores) {
        QStringList tipos;
        const QString conn = QStringLiteral("tipos_gravados");
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
            db.setDatabaseName(QStringLiteral(":memory:"));
            if (db.open()) {
                QSqlQuery q(db);
                q.exec(QStringLiteral("CREATE TABLE t (v)"));
                for (const QVariant& v : valores) {
                    q.prepare(QStringLiteral("INSERT INTO t VALUES (?)"));
                    q.addBindValue(v);
                    q.exec();
                }
                q.exec(QStringLiteral("SELECT typeof(v) FROM t ORDER BY rowid"));
                while (q.next()) {
                    tipos.append(q.value(0).toString());
                }
            }
            db.close();
        }
        QSqlDatabase::removeDatabase(conn);
        return tipos;
    }

} // namespace

class AccessExportTests : public QObject {
    Q_OBJECT

private slots:
    void mapeamentoTiposESchemaAccess() {
        QVERIFY(mdb2sql::ehArquivoAccess(QStringLiteral("C:/dados/A.ACCDB")));
        QVERIFY(mdb2sql::ehArquivoAccess(QStringLiteral("b.mdb")));
        QVERIFY(!mdb2sql::ehArquivoAccess(QStringLiteral("c.sqlite")));
        QVERIFY(!mdb2sql::ehArquivoAccess(QStringLiteral("mdb")));

        const auto tipo = [](const char* t) {
            return mdb2sql::mapearTipoAccessParaSqlite(QString::fromLatin1(t));
        };
        QCOMPARE(tipo("Long Integer"), QStringLiteral("INTEGER"));
        QCOMPARE(tipo("Integer"), QStringLiteral("SMALLINT"));
        QCOMPARE(tipo("Byte"), QStringLiteral("TINYINT"));
        QCOMPARE(tipo("Boolean"), QStringLiteral("BOOLEAN"));
        QCOMPARE(tipo("Double"), QStringLiteral("DOUBLE"));
        QCOMPARE(tipo("Currency"), QStringLiteral("DECIMAL(19,4)"));
        QCOMPARE(tipo("Numeric (10, 0)"), QStringLiteral("INTEGER"));
        QCOMPARE(tipo("Numeric (10, 2)"), QStringLiteral("DECIMAL(10,2)"));
        QCOMPARE(tipo("Decimal (19, 4)"), QStringLiteral("DECIMAL(19,4)"));
        QCOMPARE(tipo("DateTime"), QStringLiteral("DATETIME"));
        QCOMPARE(tipo("OLE (255)"), QStringLiteral("BLOB"));
        QCOMPARE(tipo("Text (50)"), QStringLiteral("TEXT"));
        QCOMPARE(tipo("Memo/Hyperlink (255)"), QStringLiteral("TEXT"));

        // Same shape as mdb-schema output: comment header, tabs, CRLF, accents in names.
        const QString schema = QStringLiteral(
            "-- MDB Tools header\r\n"
            "-- That file uses encoding ISO-8859-1\r\n"
            "\r\n"
            "CREATE TABLE [Medições de campo]\r\n"
            " (\r\n"
            "\t[Ponto nº]\t\t\tLong Integer, \r\n"
            "\t[Descrição]\t\t\tText (80)\r\n"
            ");\r\n"
            "\r\n"
            "CREATE TABLE [Vazia]\r\n"
            " (\r\n"
            "\t[x]\t\t\tNumeric (12, 3)\r\n"
            ");\r\n");
        const QList<mdb2sql::TabelaAccess> tabelas = mdb2sql::parsearSchemaAccess(schema);
        QCOMPARE(tabelas.size(), 2);
        QCOMPARE(tabelas.at(0).nome, QStringLiteral("Medições de campo"));
        QCOMPARE(tabelas.at(0).colunas.size(), 2);
        QCOMPARE(tabelas.at(0).colunas.at(0).nome, QStringLiteral("Ponto nº"));
        QCOMPARE(tabelas.at(0).colunas.at(0).tipoSqlite, QStringLiteral("INTEGER"));
        QCOMPARE(tabelas.at(0).colunas.at(1).nome, QStringLiteral("Descrição"));
        QCOMPARE(tabelas.at(0).colunas.at(1).tipoSqlite, QStringLiteral("TEXT"));
        QCOMPARE(tabelas.at(1).nome, QStringLiteral("Vazia"));
        QCOMPARE(tabelas.at(1).colunas.at(0).tipoSqlite, QStringLiteral("DECIMAL(12,3)"));
    }

    void parserCsvMdbMultilinhaENullVsVazioEBlob() {
        const QByteArray csv(
            "id,nota,dados,valor\n"
            "1,\"linha 1\nlinha 2\",\"0x0100027F\",1.5\n"
            "2,\"\",0100027F,\n"
            "3,\"diz \"\"oi\"\"\",,-7\r\n");
        const QList<QList<mdb2sql::CampoCsvMdb>> linhas = mdb2sql::parsearCsvMdb(csv);
        QCOMPARE(linhas.size(), 4);
        for (const auto& linha : linhas) {
            QCOMPARE(linha.size(), 4);
        }

        const QByteArray blob("\x01\x00\x02\x7f", 4);
        const auto cel = [&linhas](int r, int c, const char* tipo) {
            return mdb2sql::converterCelulaMdb(linhas.at(r).at(c), QString::fromLatin1(tipo));
        };

        QCOMPARE(cel(1, 1, "TEXT").toString(), QStringLiteral("linha 1\nlinha 2"));
        QCOMPARE(cel(1, 2, "BLOB").toByteArray(), blob);
        QCOMPARE(cel(1, 3, "REAL").toDouble(), 1.5);
        QCOMPARE(cel(1, 0, "INTEGER").toLongLong(), qint64(1));

        // Quoted "" = empty string; unquoted empty = NULL.
        const QVariant vazio = cel(2, 1, "TEXT");
        QCOMPARE(vazio.typeId(), QMetaType::QString);
        QVERIFY(vazio.toString().isEmpty());
        QVERIFY(!vazio.toString().isNull());
        QCOMPARE(cel(2, 2, "BLOB").toByteArray(), blob);
        QVERIFY(!cel(2, 3, "REAL").isValid());

        QCOMPARE(cel(3, 1, "TEXT").toString(), QStringLiteral("diz \"oi\""));
        QVERIFY(!cel(3, 2, "BLOB").isValid());
        QCOMPARE(cel(3, 3, "REAL").toDouble(), -7.0);

        // Lone CR line endings must not add a spurious empty trailing row.
        const QList<QList<mdb2sql::CampoCsvMdb>> crLinhas =
            mdb2sql::parsearCsvMdb(QByteArray("id\r1\r"));
        QCOMPARE(crLinhas.size(), 2);
        QCOMPARE(crLinhas.at(1).at(0).texto, QStringLiteral("1"));

        // Unquoted sentinel \x01NULL\x01 becomes NULL; quoted literal sentinel stays text;
        // Linux mdbtools invalid date 1900-01-00 becomes NULL.
        QVERIFY(!mdb2sql::converterCelulaMdb({QStringLiteral("\x01NULL\x01"), false},
                                             QStringLiteral("TEXT"))
                     .isValid());
        QCOMPARE(mdb2sql::converterCelulaMdb({QStringLiteral("\x01NULL\x01"), true},
                                             QStringLiteral("TEXT"))
                     .toString(),
                 QStringLiteral("\x01NULL\x01"));
        QVERIFY(!mdb2sql::converterCelulaMdb({QStringLiteral("1900-01-00 00:00:00"), true},
                                             QStringLiteral("TIMESTAMP"))
                     .isValid());

        // What SQLite really stores after binding (null QString would silently become NULL).
        const QStringList tipos =
            tiposGravados({cel(2, 1, "TEXT"), cel(2, 3, "REAL"), cel(1, 2, "BLOB"),
                           cel(1, 0, "INTEGER"), cel(1, 3, "REAL")});
        QCOMPARE(tipos, (QStringList{QStringLiteral("text"), QStringLiteral("null"),
                                     QStringLiteral("blob"), QStringLiteral("integer"),
                                     QStringLiteral("real")}));
    }

    void conversaoAccessRealComFixture() {
        const QString dirTools = mdb2sql::localizarMdbtools(mdbtoolsDev);
        QVERIFY2(!dirTools.isEmpty(),
                 "mdbtools not found: run zig_imgui/scripts/setup_tools.ps1 or set "
                 "MDB2SQL_MDBTOOLS_DIR / -DMDB2SQL_MDBTOOLS_DIR");
        QVERIFY(QFileInfo::exists(fixtureMdb));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString destino = dir.filePath(QStringLiteral("convertido.sqlite"));

        int chamadasProgresso = 0;
        int totalVisto = 0;
        const mdb2sql::ResultadoConversaoAccess res = mdb2sql::converterAccessParaSqlite(
            fixtureMdb, destino, dirTools, {},
            [&](int, int total, const QString&) {
                ++chamadasProgresso;
                totalVisto = total;
            });
        QVERIFY2(res.ok, qPrintable(res.erro));
        QVERIFY(!res.cancelado);
        QCOMPARE(res.tabelasConvertidas, 3);
        QCOMPARE(chamadasProgresso, 3);
        QCOMPARE(totalVisto, 3);

        mdb2sql::CatalogoSqlite cat;
        QVERIFY2(cat.abrir(destino), qPrintable(cat.erro()));
        const auto entradas = cat.listarEntradas();
        QVERIFY(entradas.has_value());
        QStringList nomes;
        for (const auto& e : *entradas) {
            nomes.append(e.nome);
        }
        nomes.sort();
        QCOMPARE(nomes, (QStringList{QStringLiteral("Medições de campo"), QStringLiteral("Tipos"),
                                     QStringLiteral("Vazia")}));
        QCOMPARE(cat.contarTabela(QStringLiteral("Tipos")).linhas, qint64(3));
        QCOMPARE(cat.contarTabela(QStringLiteral("Medições de campo")).linhas, qint64(2));
        QCOMPARE(cat.contarTabela(QStringLiteral("Vazia")).linhas, qint64(0));

        const auto tipos = cat.executarSqlSomenteLeitura(QStringLiteral(
            "SELECT typeof(id), typeof(nome), typeof(valor), typeof(preco), typeof(razao), "
            "quando, typeof(ativo), pequeno, curto, typeof(dados), hex(dados), nome, valor "
            "FROM Tipos ORDER BY id"));
        QVERIFY2(tipos.has_value(), qPrintable(cat.erro()));
        QCOMPARE(tipos->linhas.size(), 3);
        const QVariantList& r1 = tipos->linhas.at(0);
        QCOMPARE(r1.at(0).toString(), QStringLiteral("integer"));
        QCOMPARE(r1.at(1).toString(), QStringLiteral("text"));
        QCOMPARE(r1.at(2).toString(), QStringLiteral("real"));
        QCOMPARE(r1.at(3).toString(), QStringLiteral("real"));
        QCOMPARE(r1.at(4).toString(), QStringLiteral("real"));
        QCOMPARE(r1.at(5).toString(), QStringLiteral("2026-07-14 10:30:00"));
        QCOMPARE(r1.at(6).toString(), QStringLiteral("integer"));
        QCOMPARE(r1.at(7).toLongLong(), qint64(255));
        QCOMPARE(r1.at(8).toLongLong(), qint64(-7));
        QCOMPARE(r1.at(9).toString(), QStringLiteral("blob"));
        QCOMPARE(r1.at(10).toString(), QStringLiteral("00FF10"));
        QCOMPARE(r1.at(11).toString(), QStringLiteral("Ação"));
        QCOMPARE(r1.at(12).toDouble(), 1234.56);

        const QVariantList& r2 = tipos->linhas.at(1);
        QCOMPARE(r2.at(9).toString(), QStringLiteral("null"));
        QCOMPARE(r2.at(11).toString(), QStringLiteral("it's \"q\""));
        QCOMPARE(r2.at(12).toDouble(), -0.01);

        const QVariantList& r3 = tipos->linhas.at(2);
        QCOMPARE(r3.at(1).toString(), QStringLiteral("null"));
        QCOMPARE(r3.at(2).toString(), QStringLiteral("null"));

        const auto medicoes = cat.executarSqlSomenteLeitura(QStringLiteral(
            "SELECT \"Ponto nº\", \"Descrição\", typeof(\"Descrição\") FROM \"Medições de campo\" "
            "ORDER BY 1"));
        QVERIFY2(medicoes.has_value(), qPrintable(cat.erro()));
        QCOMPARE(medicoes->linhas.size(), 2);
        QCOMPARE(medicoes->linhas.at(0).at(0).toLongLong(), qint64(10));
        QCOMPARE(medicoes->linhas.at(0).at(1).toString(), QStringLiteral("TENSÃO DE CAMPO"));
        QCOMPARE(medicoes->linhas.at(1).at(2).toString(), QStringLiteral("null"));
        cat.fechar();

        // Cancellation leaves no partial file; a missing source fails with a message.
        const QString cancelado = dir.filePath(QStringLiteral("cancelado.sqlite"));
        const auto resCancel = mdb2sql::converterAccessParaSqlite(fixtureMdb, cancelado, dirTools,
                                                                  [] { return true; });
        QVERIFY(!resCancel.ok);
        QVERIFY(resCancel.cancelado);
        QVERIFY(!QFileInfo::exists(cancelado));

        const auto resFalta = mdb2sql::converterAccessParaSqlite(
            dir.filePath(QStringLiteral("nao_existe.mdb")),
            dir.filePath(QStringLiteral("x.sqlite")), dirTools);
        QVERIFY(!resFalta.ok);
        QVERIFY(!resFalta.erro.isEmpty());
    }

    // Optional: a copy of a real Access file; with MDB2SQL_TEST_OUT the converted SQLite stays there to be compared.
    void conversaoDeUmAccessReal() {
        const QString accdb = qEnvironmentVariable("MDB2SQL_TEST_ACCDB");
        if (accdb.isEmpty()) {
            QSKIP("MDB2SQL_TEST_ACCDB not set");
        }
        QTemporaryDir tmp;
        const QDir saida(qEnvironmentVariable("MDB2SQL_TEST_OUT", tmp.path()));
        const QString destino = saida.filePath(QStringLiteral("cpp.sqlite"));
        QFile::remove(destino);
        const auto res = mdb2sql::converterAccessComFallback(accdb, destino);
        QVERIFY2(res.ok, qPrintable(res.erro));
        mdb2sql::CatalogoSqlite sqlite;
        QVERIFY(sqlite.abrir(destino));
        const auto entradas = sqlite.listarEntradas();
        QVERIFY(entradas.has_value() && !entradas->isEmpty());
        for (const mdb2sql::EntradaCatalogo& e : *entradas) {
            QVERIFY2(sqlite.contarTabela(e.nome).ok, qPrintable(e.nome));
        }
    }

    void exportacaoCsvStreamingESalvarCopiaSqlite() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString origem;
        criarBancoExport(dir, origem);
        QVERIFY(!origem.isEmpty());

        mdb2sql::CatalogoSqlite cat;
        QVERIFY2(cat.abrir(origem), qPrintable(cat.erro()));

        // Streaming export ignores page limit/offset and keeps sort, quotes, newlines, NULL, BLOB.
        mdb2sql::ConsultaPagina req;
        req.tabela = QStringLiteral("Medição");
        req.limite = 1;
        req.deslocamento = 1;
        req.colunaOrdem = QStringLiteral("id");
        req.ordemDesc = true;
        const QString csvTabela = dir.filePath(QStringLiteral("tabela.csv"));
        QString erro;
        QVERIFY2(mdb2sql::exportarConsultaCsv(cat, req, csvTabela, QLatin1Char(','), true, &erro),
                 qPrintable(erro));
        QCOMPARE(lerArquivo(csvTabela),
                 bomUtf8 + QStringLiteral("id,nome,valor,bruto\r\n"
                                          "3,\"a,b\",42,\r\n"
                                          "2,\"linha1\nlinha2\",,01FF\r\n"
                                          "1,\"Ação \"\"x\"\"\",1.5,\r\n")
                               .toUtf8());

        // Typed value filter applies to the export too.
        req.filtros = {mdb2sql::FiltroValor{QStringLiteral("valor"), QVariant(42.0),
                                            QStringLiteral("42"), false}};
        const QString csvFiltro = dir.filePath(QStringLiteral("filtro.csv"));
        QVERIFY2(mdb2sql::exportarConsultaCsv(cat, req, csvFiltro, QLatin1Char(','), false, &erro),
                 qPrintable(erro));
        QCOMPARE(lerArquivo(csvFiltro), QByteArray("id,nome,valor,bruto\r\n3,\"a,b\",42,\r\n"));

        const QString csvSql = dir.filePath(QStringLiteral("sql.csv"));
        QVERIFY2(mdb2sql::exportarSqlCsv(cat,
                                         QStringLiteral("SELECT nome FROM \"Medição\" WHERE id = 1"),
                                         csvSql, QLatin1Char(';'), false, &erro),
                 qPrintable(erro));
        QCOMPARE(lerArquivo(csvSql), QStringLiteral("nome\r\n\"Ação \"\"x\"\"\"\r\n").toUtf8());

        const QString csvNegado = dir.filePath(QStringLiteral("negado.csv"));
        erro.clear();
        QVERIFY(!mdb2sql::exportarSqlCsv(cat, QStringLiteral("DELETE FROM \"Medição\""), csvNegado,
                                         QLatin1Char(','), true, &erro));
        QVERIFY(!erro.isEmpty());
        QVERIFY(!QFileInfo::exists(csvNegado));

        mdb2sql::PaginaDados pagina;
        pagina.colunas = {QStringLiteral("a"), QStringLiteral("b")};
        pagina.linhas = {{QVariant(1), QVariant()},
                         {QVariant(QStringLiteral("x\ny")), QVariant(QByteArray("\x0a\x00", 2))}};
        const QString csvPagina = dir.filePath(QStringLiteral("pagina.csv"));
        QVERIFY2(mdb2sql::exportarPaginaCsv(pagina, csvPagina, QLatin1Char(','), false, &erro),
                 qPrintable(erro));
        QCOMPARE(lerArquivo(csvPagina), QByteArray("a,b\r\n1,\r\n\"x\ny\",0A00\r\n"));
        mdb2sql::PaginaDados umaColuna; // its NULL is "": programs that read a CSV skip a blank line
        umaColuna.colunas = {QStringLiteral("a")};
        umaColuna.linhas = {{QVariant()}, {QVariant(2)}};
        QVERIFY2(mdb2sql::exportarPaginaCsv(umaColuna, csvPagina, QLatin1Char(','), false, &erro), qPrintable(erro));
        QCOMPARE(lerArquivo(csvPagina), QByteArray("a\r\n\"\"\r\n2\r\n"));

        // Destination in a missing folder fails without leaving a file.
        const QString semPasta = dir.filePath(QStringLiteral("nao/existe/p.csv"));
        QVERIFY(!mdb2sql::exportarPaginaCsv(pagina, semPasta, QLatin1Char(','), false, &erro));
        QVERIFY(!QFileInfo::exists(semPasta));

        // Same-path detection and safe SQLite copy.
        QVERIFY(mdb2sql::mesmoCaminho(origem, dir.filePath(QStringLiteral("sub/../export.sqlite"))));
#ifdef Q_OS_WIN
        QVERIFY(mdb2sql::mesmoCaminho(origem, origem.toUpper()));
#endif
        QVERIFY(!mdb2sql::mesmoCaminho(origem, csvTabela));
        QVERIFY(!mdb2sql::mesmoCaminho(origem, QString()));

        const QString copia = dir.filePath(QStringLiteral("copia.sqlite"));
        QVERIFY2(mdb2sql::salvarCopiaSqlite(origem, copia, &erro), qPrintable(erro));
        QCOMPARE(lerArquivo(copia), lerArquivo(origem));

        // Pre-cancelled token must abort salvarCopiaSqlite without creating destination.
        const QString copiaCancel = dir.filePath(QStringLiteral("copia_cancel.sqlite"));
        mdb2sql::TokenCancelamento tokCancel = mdb2sql::TokenCancelamento::criar();
        tokCancel.cancelar();
        erro.clear();
        QVERIFY(!mdb2sql::salvarCopiaSqlite(origem, copiaCancel, tokCancel, &erro));
        QVERIFY(!erro.isEmpty());
        QVERIFY(!QFileInfo::exists(copiaCancel));
        erro.clear();
        QVERIFY(!mdb2sql::salvarCopiaSqlite(origem, origem, &erro));
        QVERIFY(!erro.isEmpty());

        mdb2sql::CatalogoSqlite catCopia;
        QVERIFY2(catCopia.abrir(copia), qPrintable(catCopia.erro()));
        QCOMPARE(catCopia.contarTabela(QStringLiteral("Medição")).linhas, qint64(3));
    }

    void salvarCopiaEExportarPaginaPeloWorker() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString origem;
        criarBancoExport(dir, origem);
        QVERIFY(!origem.isEmpty());

        mdb2sql::ControladorBanco ctrl;
        QSignalSpy spyAberto(&ctrl, &mdb2sql::ControladorBanco::bancoAberto);
        QSignalSpy spyExport(&ctrl, &mdb2sql::ControladorBanco::exportacaoConcluida);
        QSignalSpy spyCopia(&ctrl, &mdb2sql::ControladorBanco::copiaSqliteSalva);
        ctrl.abrirBanco(origem);
        QVERIFY(spyAberto.wait(5000));

        const QString copia = dir.filePath(QStringLiteral("copia_worker.sqlite"));
        ctrl.salvarCopiaSqlite(copia);
        QVERIFY(spyCopia.wait(5000));
        QCOMPARE(spyCopia.at(0).at(0).toString(), copia);
        QVERIFY2(spyCopia.at(0).at(1).toBool(), qPrintable(spyCopia.at(0).at(2).toString()));
        QCOMPARE(spyExport.count(), 0); // saving a copy is not reported as a CSV export
        QCOMPARE(lerArquivo(copia), lerArquivo(origem));

        mdb2sql::PaginaDados pagina;
        pagina.colunas = {QStringLiteral("n")};
        pagina.linhas = {{QVariant(7)}};
        const QString csv = dir.filePath(QStringLiteral("worker.csv"));
        ctrl.exportarPaginaCsv(pagina, csv);
        QVERIFY(spyExport.wait(5000));
        QVERIFY(spyExport.at(0).at(1).toBool());
        QCOMPARE(lerArquivo(csv), bomUtf8 + QByteArray("n\r\n7\r\n"));
        QCOMPARE(spyCopia.count(), 1);
    }

    void salvarCopiaSqlitePreservaTransacaoEmWal() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString origem = dir.filePath(QStringLiteral("wal_src.sqlite"));
        const QString walPath = origem + QStringLiteral("-wal");

        const QString connW = QStringLiteral("wal_writer");
        const QString connR = QStringLiteral("wal_reader");
        {
            QSqlDatabase dbW = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connW);
            dbW.setDatabaseName(origem);
            QVERIFY2(dbW.open(), qPrintable(dbW.lastError().text()));
            mdb2sql::testes::execOrFail(dbW, QStringLiteral("PRAGMA journal_mode = WAL"));
            mdb2sql::testes::execOrFail(dbW, QStringLiteral("PRAGMA wal_autocheckpoint = 0"));
            mdb2sql::testes::execOrFail(dbW, QStringLiteral("CREATE TABLE itens (id INTEGER, nome TEXT)"));
            mdb2sql::testes::execOrFail(dbW, QStringLiteral("INSERT INTO itens VALUES (1, 'base')"));

            // Keep a reader open so SQLite cannot checkpoint on close before the copy runs.
            QSqlDatabase dbR = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connR);
            dbR.setDatabaseName(origem);
            QVERIFY2(dbR.open(), qPrintable(dbR.lastError().text()));
            {
                QSqlQuery q(dbR);
                QVERIFY(q.exec(QStringLiteral("BEGIN")));
                QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM itens")));
                QVERIFY(q.next());
            }

            // Commit a second row that remains exclusively inside the -wal file.
            mdb2sql::testes::execOrFail(dbW, QStringLiteral("INSERT INTO itens VALUES (2, 'no_wal')"));
            QVERIFY2(QFileInfo::exists(walPath) && QFileInfo(walPath).size() > 0,
                     "Expected active -wal file with uncheckpointed transaction");

            const QString copia = dir.filePath(QStringLiteral("wal_copia.sqlite"));
            QString erro;
            const bool salvouNovo = mdb2sql::salvarCopiaSqlite(origem, copia, &erro);
            // Overwrite an existing destination file as well.
            QString erroSobrescrever;
            const bool salvouSobre = mdb2sql::salvarCopiaSqlite(origem, copia, &erroSobrescrever);

            {
                QSqlQuery qEnd(dbR);
                qEnd.exec(QStringLiteral("COMMIT"));
            }
            dbR.close();
            dbW.close();

            QVERIFY2(salvouNovo, qPrintable(erro));
            QVERIFY2(salvouSobre, qPrintable(erroSobrescrever));

            mdb2sql::CatalogoSqlite catCopia;
            QVERIFY2(catCopia.abrir(copia), qPrintable(catCopia.erro()));
            const mdb2sql::ResultadoContagem cnt = catCopia.contarTabela(QStringLiteral("itens"));
            QVERIFY2(cnt.ok, qPrintable(cnt.erro));
            QCOMPARE(cnt.linhas, qint64(2));
        }
        QSqlDatabase::removeDatabase(connR);
        QSqlDatabase::removeDatabase(connW);
    }
};

QTEST_GUILESS_MAIN(AccessExportTests)
#include "AccessExportTests.moc"
