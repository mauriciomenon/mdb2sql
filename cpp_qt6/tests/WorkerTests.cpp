// QtTest suite for ControladorBanco / WorkerBanco on a real QThread.
#include "infra/WorkerBanco.h"

#include "AuxiliarTestes.h"

#include <QSemaphore>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

using mdb2sql::testes::esperarWorker;

namespace {

    void criarBancoWorker(const QTemporaryDir& dir, const QString& arquivo, int nTabelas,
                          bool comViewQuebrada, QString& outPath) {
        outPath = dir.filePath(arquivo);
        const QString conn = QStringLiteral("seed_worker_%1").arg(arquivo);
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
            db.setDatabaseName(outPath);
            QVERIFY2(db.open(), qPrintable(db.lastError().text()));
            QSqlQuery q(db);
            for (int t = 1; t <= nTabelas; ++t) {
                const QString nome = QStringLiteral("T%1").arg(t, 2, 10, QLatin1Char('0'));
                QVERIFY(q.exec(QStringLiteral("CREATE TABLE %1 (id INTEGER, txt TEXT)").arg(nome)));
                QVERIFY(q.exec(QStringLiteral("INSERT INTO %1 VALUES (1, 'a'), (2, 'b')").arg(nome)));
            }
            if (comViewQuebrada) {
                QVERIFY(q.exec(QStringLiteral("CREATE TABLE tmp_v (id INTEGER)")));
                QVERIFY(q.exec(QStringLiteral("CREATE VIEW v_quebrada AS SELECT * FROM tmp_v")));
                QVERIFY(q.exec(QStringLiteral("DROP TABLE tmp_v")));
            }
            db.close();
        }
        QSqlDatabase::removeDatabase(conn);
    }

} // namespace

class WorkerTests : public QObject {
    Q_OBJECT

private slots:
    void executaEmOutraThreadEContaComViewQuebrada() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString path;
        criarBancoWorker(dir, QStringLiteral("w1.sqlite"), 4, true, path);
        QVERIFY(!path.isEmpty());

        mdb2sql::ControladorBanco ctrl;
        QVERIFY(ctrl.threadWorker() != QThread::currentThread());

        QSignalSpy spyAberto(&ctrl, &mdb2sql::ControladorBanco::bancoAberto);
        QSignalSpy spyContagem(&ctrl, &mdb2sql::ControladorBanco::contagemAtualizada);
        QSignalSpy spyFim(&ctrl, &mdb2sql::ControladorBanco::contagensConcluidas);

        ctrl.abrirBanco(path);
        QVERIFY(spyAberto.wait(5000));
        QCOMPARE(spyAberto.count(), 1);
        const auto entradas =
            spyAberto.at(0).at(1).value<QList<mdb2sql::EntradaCatalogo>>();
        QCOMPARE(entradas.size(), 5);

        QTRY_COMPARE_WITH_TIMEOUT(spyFim.count(), 1, 5000);
        QCOMPARE(spyContagem.count(), 5);

        int okCount = 0;
        int errCount = 0;
        for (const QList<QVariant>& args : spyContagem) {
            if (args.at(1).toBool()) {
                ++okCount;
                QCOMPARE(args.at(2).toLongLong(), qint64(2));
            } else {
                ++errCount;
                QCOMPARE(args.at(0).toString(), QStringLiteral("v_quebrada"));
                QVERIFY(!args.at(3).toString().isEmpty());
            }
        }
        QCOMPARE(okCount, 4);
        QCOMPARE(errCount, 1);
    }

    // The file opened before the cancel reached the worker: the window is told which file is open, never the old name
    // over the data of the new one.
    void cancelamentoTardioAnunciaOBancoQueFicouAberto() {
        QTemporaryDir dir;
        QString dbA;
        QString dbB;
        criarBancoWorker(dir, QStringLiteral("a.sqlite"), 3, false, dbA);
        criarBancoWorker(dir, QStringLiteral("b.sqlite"), 2, false, dbB);

        mdb2sql::ControladorBanco ctrl;
        QSignalSpy spyAberto(&ctrl, &mdb2sql::ControladorBanco::bancoAberto);
        ctrl.abrirBanco(dbA);
        QVERIFY(spyAberto.wait(5000));

        ctrl.abrirBanco(dbB);
        esperarWorker(ctrl); // b.sqlite is open
        ctrl.cancelarAbertura();
        QTRY_COMPARE_WITH_TIMEOUT(spyAberto.count(), 2, 5000);
        QCOMPARE(spyAberto.last().at(0).toString(), dbB);

        QSemaphore porta;
        auto* trava = new QObject; // holds the worker until the cancel is in: b.sqlite goes on and nothing is announced
        trava->moveToThread(ctrl.threadWorker());
        QMetaObject::invokeMethod(trava, [&porta, trava] {
            porta.acquire();
            trava->deleteLater();
        }, Qt::QueuedConnection);
        ctrl.abrirBanco(dbA);
        ctrl.cancelarAbertura();
        porta.release();
        esperarWorker(ctrl);
        QCoreApplication::processEvents();
        QCOMPARE(spyAberto.count(), 2);
    }

    void trocaRapidaDeBancoEPaginaDescartaObsoletas() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString dbA;
        QString dbB;
        criarBancoWorker(dir, QStringLiteral("a.sqlite"), 10, false, dbA);
        criarBancoWorker(dir, QStringLiteral("b.sqlite"), 2, false, dbB);
        QVERIFY(!dbA.isEmpty() && !dbB.isEmpty());

        mdb2sql::ControladorBanco ctrl;
        QSignalSpy spyAberto(&ctrl, &mdb2sql::ControladorBanco::bancoAberto);
        QSignalSpy spyPagina(&ctrl, &mdb2sql::ControladorBanco::paginaCarregada);

        ctrl.abrirBanco(dbA);
        ctrl.abrirBanco(dbB);
        QTRY_VERIFY_WITH_TIMEOUT(spyAberto.count() >= 1, 5000);
        QCOMPARE(spyAberto.last().at(0).toString(), dbB);

        // Rapid page requests: obsolete T01 request must never overwrite T02
        mdb2sql::ConsultaPagina r1;
        r1.tabela = QStringLiteral("T01");
        mdb2sql::ConsultaPagina r2;
        r2.tabela = QStringLiteral("T02");
        ctrl.carregarPagina(r1);
        ctrl.carregarPagina(r2);
        QTRY_VERIFY_WITH_TIMEOUT(spyPagina.count() >= 1, 5000);
        // Drain any remaining queued events and verify T01 was discarded
        QCoreApplication::processEvents();
        QCOMPARE(spyPagina.count(), 1);
        const auto pag = spyPagina.at(0).at(0).value<mdb2sql::PaginaDados>();
        QCOMPARE(pag.tabela, QStringLiteral("T02"));
        QCOMPARE(pag.linhas.size(), 2);
    }

    void encerramentoLimpoLiberaArquivoNoWindows() {
        QTemporaryDir dir;
        dir.setAutoRemove(false);
        QVERIFY(dir.isValid());
        QString path;
        criarBancoWorker(dir, QStringLiteral("lock.sqlite"), 8, false, path);
        QVERIFY(!path.isEmpty());
        {
            mdb2sql::ControladorBanco ctrl;
            QSignalSpy spyAberto(&ctrl, &mdb2sql::ControladorBanco::bancoAberto);
            ctrl.abrirBanco(path);
            QVERIFY(spyAberto.wait(5000));
            // Destroy controller while background counts may still be queued
        }
        // On Windows an unclosed SQLite handle would make remove() fail
        QVERIFY2(dir.remove(), "Failed to remove temporary dir: SQLite handle leaked");
    }

    void sqlEEsquemaAssincronos() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString path;
        criarBancoWorker(dir, QStringLiteral("sql.sqlite"), 2, false, path);
        QVERIFY(!path.isEmpty());

        mdb2sql::ControladorBanco ctrl;
        QSignalSpy spyAberto(&ctrl, &mdb2sql::ControladorBanco::bancoAberto);
        QSignalSpy spyEsq(&ctrl, &mdb2sql::ControladorBanco::esquemaCarregado);
        QSignalSpy spySql(&ctrl, &mdb2sql::ControladorBanco::sqlExecutado);
        QSignalSpy spyErrSql(&ctrl, &mdb2sql::ControladorBanco::erroSql);

        ctrl.abrirBanco(path);
        QVERIFY(spyAberto.wait(5000));

        ctrl.carregarEsquema(QStringLiteral("T01"));
        QVERIFY(spyEsq.wait(5000));
        QCOMPARE(spyEsq.at(0).at(0).toString(), QStringLiteral("T01"));
        QCOMPARE(spyEsq.at(0).at(1).value<QList<mdb2sql::ColunaEsquema>>().size(), 2);

        ctrl.executarSql(QStringLiteral("SELECT COUNT(*) AS n FROM T01"), 50);
        QVERIFY(spySql.wait(5000));
        const auto res = spySql.at(0).at(0).value<mdb2sql::PaginaDados>();
        QCOMPARE(res.linhas.size(), 1);
        QCOMPARE(res.linhas.at(0).at(0).toInt(), 2);

        ctrl.executarSql(QStringLiteral("DROP TABLE T01"), 50);
        QVERIFY(spyErrSql.wait(5000));
        QVERIFY(!spyErrSql.at(0).at(0).toString().isEmpty());
    }

    // DuckDB stops the query that runs when another one is asked for, or when it is canceled: nothing waits for it.
    void sqlLongoParaQuandoOutroComeca() {
        QTemporaryDir dir;
        const QString banco = dir.filePath(QStringLiteral("longo.duckdb"));
        mdb2sql::testes::criarBancoDuck(banco, QStringLiteral("CREATE TABLE t AS SELECT 7 AS n"));
        mdb2sql::ControladorBanco ctrl;
        QSignalSpy spyAberto(&ctrl, &mdb2sql::ControladorBanco::bancoAberto);
        QSignalSpy spySql(&ctrl, &mdb2sql::ControladorBanco::sqlExecutado);
        QSignalSpy spyErro(&ctrl, &mdb2sql::ControladorBanco::erroSql);
        QSignalSpy spyPagina(&ctrl, &mdb2sql::ControladorBanco::paginaCarregada);
        ctrl.abrirBanco(banco);
        QVERIFY(spyAberto.wait(5000));
        const QString longo = QString::fromLatin1(mdb2sql::testes::kSqlLongo);
        for (const int espera : {0, 300}) { // also before the engine has started it
            ctrl.executarSql(longo);
            QTest::qWait(espera);
            ctrl.executarSql(QStringLiteral("SELECT n FROM t"));
            QVERIFY(spySql.wait(5000));
            QCOMPARE(spySql.last().at(0).value<mdb2sql::PaginaDados>().linhas.at(0).at(0).toInt(), 7);
        }
        ctrl.executarSql(longo);
        QTest::qWait(300);
        ctrl.cancelarSql();
        ctrl.carregarPagina({.tabela = QStringLiteral("t")});
        QVERIFY(spyPagina.wait(5000));
        QCOMPARE(spySql.size(), 2);
        QCOMPARE(spyErro.size(), 0);
    }
};

QTEST_GUILESS_MAIN(WorkerTests)

#include "WorkerTests.moc"
