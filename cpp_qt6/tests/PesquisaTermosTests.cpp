// Self-contained QtTest suite for multi-term search (zero QSKIP; synthetic SQLite in QTemporaryDir).
#include "infra/CatalogoSqlite.h"
#include "infra/PesquisaTermos.h"
#include "infra/WorkerBanco.h"

#include "AuxiliarTestes.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

using mdb2sql::testes::criarBancoSql;

namespace {

    // Table A -> broken view in the middle -> table Z (file order), so a broken view must not
    // stop the search of the tables after it.
    void criarBancoTermos(const QTemporaryDir& dir, QString& outPath) {
        outPath = dir.filePath(QStringLiteral("termos.sqlite"));
        criarBancoSql(
            outPath,
            {QStringLiteral("CREATE TABLE A_cadastro (id INTEGER, nome TEXT, medida REAL)"),
             QStringLiteral("INSERT INTO A_cadastro VALUES (1, 'Tensão nominal', 42.0), "
                            "(2, 'Bomba 1', 1234.5), (3, '', NULL), (4, 'outro', 7)"),
             QStringLiteral("CREATE TABLE tmp_v (id INTEGER)"),
             QStringLiteral("CREATE VIEW M_quebrada AS SELECT * FROM tmp_v"),
             QStringLiteral("DROP TABLE tmp_v"),
             QStringLiteral("CREATE TABLE Z_extra (id INTEGER, tag TEXT)"),
             QStringLiteral("INSERT INTO Z_extra VALUES (1, 'TAG-1'), (2, 'tensao nominal')")});
    }

    const mdb2sql::ResultadoTabelaTermos* acharTabela(const mdb2sql::ResultadoPesquisaTermos& r,
                                                      const QString& nome) {
        for (const auto& t : r.tabelas) {
            if (t.tabela == nome) {
                return &t;
            }
        }
        return nullptr;
    }

} // namespace

class PesquisaTermosTests : public QObject {
    Q_OBJECT

private slots:
    void normalizacaoELeituraNumerica() {
        QCOMPARE(mdb2sql::normalizarTexto(QStringLiteral("Tensão")), QStringLiteral("tensao"));
        QCOMPARE(mdb2sql::normalizarTexto(QStringLiteral("TENSÃO")), QStringLiteral("tensao"));
        QCOMPARE(mdb2sql::normalizarTexto(QStringLiteral("Ação")), QStringLiteral("acao"));
        QCOMPARE(mdb2sql::normalizarTexto(QStringLiteral("açao")), QStringLiteral("acao"));
        QCOMPARE(mdb2sql::normalizarTexto(QStringLiteral("\u0301")), QString());

        const auto num = [](const char* s) {
            return mdb2sql::interpretarNumero(QString::fromLatin1(s));
        };
        QCOMPARE(num("42"), (QList<double>{42.0}));
        QCOMPARE(num("-7.5"), (QList<double>{-7.5}));
        QCOMPARE(num("-7,5"), (QList<double>{-7.5}));
        QCOMPARE(num("1.234,56"), (QList<double>{1234.56}));
        QCOMPARE(num("1,234.56"), (QList<double>{1234.56}));
        QCOMPARE(num("1,234,567"), (QList<double>{1234567.0}));
        // Ambiguous: decimal 1.234 and thousands 1234 are both valid readings.
        QCOMPARE(num("1.234"), (QList<double>{1.234, 1234.0}));
        QVERIFY(num("abc").isEmpty());
        QVERIFY(num("1.2.3").isEmpty());
        QVERIFY(num("").isEmpty());
        QVERIFY(num("-").isEmpty());
        QVERIFY(num("TAG-1").isEmpty());
    }

    void parserListaTermosRegras() {
        const mdb2sql::ListaTermosParseada padrao = mdb2sql::parsearListaTermos(
            QStringLiteral("Bomba 1\r\nbômba 1\r\n\r\n-\r\nTAG-1\r\n  Válvula  \n"));
        QCOMPARE(padrao.termosOriginais, (QStringList{QStringLiteral("Bomba 1"),
                                                      QStringLiteral("TAG-1"),
                                                      QStringLiteral("Válvula")}));
        QCOMPARE(padrao.chavesNormalizadas, (QStringList{QStringLiteral("bomba 1"),
                                                         QStringLiteral("tag-1"),
                                                         QStringLiteral("valvula")}));
        QCOMPARE(padrao.repetidos, 1);

        mdb2sql::OpcoesTermos manter;
        manter.ignorarVazias = false;
        manter.ignorarTraco = false;
        const mdb2sql::ListaTermosParseada mantidos =
            mdb2sql::parsearListaTermos(QStringLiteral("A\n\n-\nB\n"), manter);
        QCOMPARE(mantidos.termosOriginais, (QStringList{QStringLiteral("A"), QString(),
                                                        QStringLiteral("-"), QStringLiteral("B")}));
        QCOMPARE(mantidos.repetidos, 1); // the trailing blank line repeats the first blank
    }

    void pesquisaExatoContemViewQuebradaENaoEncontrados() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString path;
        criarBancoTermos(dir, path);
        QVERIFY(!path.isEmpty());

        mdb2sql::CatalogoSqlite cat;
        QVERIFY2(cat.abrir(path), qPrintable(cat.erro()));

        // Exact: accent/case folding, numeric reading on numeric columns, pasted order kept.
        const QString termosExato = QStringLiteral(
            "TENSÃO NOMINAL\n42.0\n1.234,5\nTAG-1\nNaoExiste\n\u0301\n");
        const mdb2sql::ResultadoPesquisaTermos exato =
            mdb2sql::pesquisarTermos(cat, termosExato, mdb2sql::OpcoesTermos{});
        QVERIFY(!exato.cancelado);
        QCOMPARE(exato.termosBuscados.size(), 6);
        QCOMPARE(exato.naoEncontrados,
                 (QStringList{QStringLiteral("NaoExiste"), QStringLiteral("\u0301")}));
        QCOMPARE(exato.tabelas.size(), 2);
        QCOMPARE(exato.tabelas.at(0).tabela, QStringLiteral("A_cadastro"));
        QCOMPARE(exato.tabelas.at(1).tabela, QStringLiteral("Z_extra"));
        QCOMPARE(exato.tabelas.at(0).linhasEncontradas, qint64(2)); // rows 1 and 2
        QCOMPARE(exato.tabelas.at(1).linhasEncontradas, qint64(2)); // TAG-1, tensao nominal
        QCOMPARE(exato.avisos.size(), 1);
        QVERIFY(exato.avisos.at(0).startsWith(QStringLiteral("M_quebrada")));

        // Contains: a lone combining accent folds to "" and must not match every row.
        mdb2sql::OpcoesTermos contem;
        contem.contem = true;
        const mdb2sql::ResultadoPesquisaTermos parcial = mdb2sql::pesquisarTermos(
            cat, QStringLiteral("nomin\nbomb\n\u0301\n"), contem);
        QCOMPARE(parcial.naoEncontrados, (QStringList{QStringLiteral("\u0301")}));
        const auto* hitA = acharTabela(parcial, QStringLiteral("A_cadastro"));
        const auto* hitZ = acharTabela(parcial, QStringLiteral("Z_extra"));
        QVERIFY(hitA != nullptr);
        QVERIFY(hitZ != nullptr);
        QCOMPARE(hitA->linhasEncontradas, qint64(2));
        QCOMPARE(hitZ->linhasEncontradas, qint64(1));
        QCOMPARE(hitA->pagina.colunas,
                 (QStringList{QStringLiteral("id"), QStringLiteral("nome"), QStringLiteral("medida")}));

        // Restricted to one table: no other table is read, so no broken-view warning.
        const mdb2sql::ResultadoPesquisaTermos restrito = mdb2sql::pesquisarTermos(
            cat, QStringLiteral("TAG-1"), mdb2sql::OpcoesTermos{}, QStringLiteral("Z_extra"));
        QCOMPARE(restrito.tabelas.size(), 1);
        QVERIFY(restrito.avisos.isEmpty());
        QVERIFY(restrito.naoEncontrados.isEmpty());

        // Row cap per table: counts every hit but keeps only the cap.
        mdb2sql::OpcoesTermos limitado;
        limitado.contem = true;
        limitado.limiteLinhasPorTabela = 1;
        const mdb2sql::ResultadoPesquisaTermos capado = mdb2sql::pesquisarTermos(
            cat, QStringLiteral("o"), limitado, QStringLiteral("A_cadastro"));
        QCOMPARE(capado.tabelas.size(), 1);
        QCOMPARE(capado.tabelas.at(0).linhasEncontradas, qint64(3));
        QCOMPARE(capado.tabelas.at(0).pagina.linhas.size(), 1);
        QVERIFY(capado.tabelas.at(0).truncado);

        // Cooperative cancellation.
        const mdb2sql::ResultadoPesquisaTermos cancelado = mdb2sql::pesquisarTermos(
            cat, QStringLiteral("TAG-1"), mdb2sql::OpcoesTermos{}, {}, [] { return true; });
        QVERIFY(cancelado.cancelado);
        QVERIFY(cancelado.tabelas.isEmpty());
    }

    void pesquisaTermosAssincronaNoWorker() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString path;
        criarBancoTermos(dir, path);
        QVERIFY(!path.isEmpty());

        mdb2sql::ControladorBanco ctrl;
        QSignalSpy spyAberto(&ctrl, &mdb2sql::ControladorBanco::bancoAberto);
        QSignalSpy spyTermos(&ctrl, &mdb2sql::ControladorBanco::termosPesquisados);
        QThread* threadRecebida = nullptr;
        connect(&ctrl, &mdb2sql::ControladorBanco::termosPesquisados, this,
                [&threadRecebida] { threadRecebida = QThread::currentThread(); });

        ctrl.abrirBanco(path);
        QVERIFY(spyAberto.wait(5000));

        ctrl.pesquisarTermos(QStringLiteral("TAG-1\nNada"), mdb2sql::OpcoesTermos{});
        QVERIFY(spyTermos.wait(5000));
        QCOMPARE(spyTermos.count(), 1);
        QCOMPARE(threadRecebida, QThread::currentThread());
        QVERIFY(threadRecebida != ctrl.threadWorker());

        const auto res = spyTermos.at(0).at(0).value<mdb2sql::ResultadoPesquisaTermos>();
        QCOMPARE(res.tabelas.size(), 1);
        QCOMPARE(res.tabelas.at(0).tabela, QStringLiteral("Z_extra"));
        QCOMPARE(res.naoEncontrados, (QStringList{QStringLiteral("Nada")}));
        QCOMPARE(res.avisos.size(), 1);

        // A newer search supersedes an older one: the worker handles requests in FIFO order, so
        // an obsolete result would arrive before the latest and fail the checks below.
        ctrl.pesquisarTermos(QStringLiteral("bomba 1"), mdb2sql::OpcoesTermos{});
        ctrl.pesquisarTermos(QStringLiteral("outro"), mdb2sql::OpcoesTermos{});
        QVERIFY(spyTermos.wait(5000));
        QCOMPARE(spyTermos.count(), 2);
        const auto ultimo = spyTermos.at(1).at(0).value<mdb2sql::ResultadoPesquisaTermos>();
        QCOMPARE(ultimo.termosBuscados, (QStringList{QStringLiteral("outro")}));
    }
};

QTEST_GUILESS_MAIN(PesquisaTermosTests)
#include "PesquisaTermosTests.moc"
