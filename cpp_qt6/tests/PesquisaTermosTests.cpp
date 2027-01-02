// Self-contained QtTest suite for multi-term search (zero QSKIP; synthetic SQLite in QTemporaryDir).
#include "dominio/Idioma.h"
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
    // Cancel works also while no row matches: the cursor stops and says why, so no shorter file is delivered.
    void cursorCanceladoParaComErro() {
        QTemporaryDir dir;
        const QString banco = dir.filePath(QStringLiteral("c.sqlite"));
        criarBancoSql(banco, {QStringLiteral("CREATE TABLE t (a TEXT)"), QStringLiteral("INSERT INTO t VALUES ('x'), ('y')")});
        mdb2sql::CatalogoSqlite catalogo;
        QVERIFY(catalogo.abrir(banco));
        const QList<mdb2sql::EtapaPesquisaTermos> etapas{{QStringLiteral("nada"), {}}};
        const auto token = mdb2sql::TokenCancelamento::criar();
        token.cancelar();
        const auto cursor = mdb2sql::abrirCursorTermos(catalogo, etapas, QStringLiteral("t"), token);
        QVERIFY(cursor && !cursor->proximo());
        QCOMPARE(cursor->erro(), mdb2sql::t("error.export_cancelled"));
    }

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
        QCOMPARE(exato.tabelasDosAvisos, QStringList{QStringLiteral("M_quebrada")}); // apart: a table may be called "A: B"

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

        // The copy has every row, whatever the limit of the search.
        QSignalSpy lidas(&ctrl, &mdb2sql::ControladorBanco::achadasLidas);
        mdb2sql::OpcoesTermos uma;
        uma.contem = true;
        uma.limiteLinhasPorTabela = 1;
        ctrl.lerAchadas({{QStringLiteral("o"), uma}}, QStringLiteral("A_cadastro"));
        QVERIFY(lidas.wait(5000));
        QCOMPARE(lidas.at(0).at(0).value<mdb2sql::PaginaDados>().linhas.size(), 3);
        QCOMPARE(lidas.at(0).at(1).toString(), QString());

        // Read, but not yet delivered when a new search starts: it is of the search before.
        ctrl.lerAchadas({{QStringLiteral("o"), uma}}, QStringLiteral("A_cadastro"));
        QThread::msleep(300);
        ctrl.pesquisarTermos(QStringLiteral("outro"), mdb2sql::OpcoesTermos{});
        QVERIFY(spyTermos.wait(5000));
        QCOMPARE(lidas.count(), 1);
    }

    void pesquisaEtapasEmpilhadasEMarcas() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString path;
        criarBancoTermos(dir, path);
        QVERIFY(!path.isEmpty());

        mdb2sql::CatalogoSqlite cat;
        QVERIFY(cat.abrir(path));

        mdb2sql::OpcoesTermos contem;
        contem.contem = true;
        mdb2sql::OpcoesTermos exato;
        exato.contem = false;

        // Step 1 ("o" in Contains: rows 1, 2, 4 of A_cadastro + row 2 of Z_extra) + missing "AUSENTE_1"
        // Step 2 ("42" in Exact on surviving rows: only row 1 of A_cadastro survives; "TAG-1" is in row 1 of Z_extra
        // which did NOT survive Step 1, so "TAG-1" must be reported in naoEncontrados!)
        const QList<mdb2sql::EtapaPesquisaTermos> duasEtapas = {
            {QStringList{QStringLiteral("o"), QStringLiteral("AUSENTE_1")}.join(QChar(0x0A)), contem},
            {QStringList{QStringLiteral("42"), QStringLiteral("TAG-1")}.join(QChar(0x0A)), exato},
        };
        const mdb2sql::ResultadoPesquisaTermos r2 =
            mdb2sql::pesquisarEtapasTermos(cat, duasEtapas);
        QCOMPARE(r2.tabelas.size(), 1);
        QCOMPARE(r2.tabelas.at(0).tabela, QStringLiteral("A_cadastro"));
        QCOMPARE(r2.tabelas.at(0).linhasEncontradas, qint64(1));
        QCOMPARE(r2.tabelas.at(0).pagina.chavesLinhas, (QList<qint64>{1}));
        QVERIFY(r2.tabelas.at(0).chavesEncontradas.contains(1));
        QCOMPARE(r2.naoEncontrados,
                 (QStringList{QStringLiteral("AUSENTE_1"), QStringLiteral("TAG-1")}));

        // Removing Step 1 leaves only Step 2 ("42", "TAG-1"): now "TAG-1" matches Z_extra and "AUSENTE_1" is gone!
        const mdb2sql::ResultadoPesquisaTermos soEtapa2 =
            mdb2sql::pesquisarEtapasTermos(cat, {duasEtapas.at(1)});
        QCOMPARE(soEtapa2.tabelas.size(), 2);
        QVERIFY(soEtapa2.naoEncontrados.isEmpty());

        // filtrarPaginaMarcada keeps only marked physical scan keys.
        const mdb2sql::ResultadoPesquisaTermos etapa1 =
            mdb2sql::pesquisarEtapasTermos(cat, {duasEtapas.at(0)});
        const auto* hitA = acharTabela(etapa1, QStringLiteral("A_cadastro"));
        QVERIFY(hitA != nullptr);
        QCOMPARE(hitA->pagina.chavesLinhas, (QList<qint64>{1, 2, 4}));
        const mdb2sql::PaginaDados filtrada =
            mdb2sql::filtrarPaginaMarcada(hitA->pagina, QSet<qint64>{2, 4});
        QCOMPARE(filtrada.linhas.size(), 2);
        QCOMPARE(filtrada.chavesLinhas, (QList<qint64>{2, 4}));
        QCOMPARE(filtrada.linhas.at(0).at(1).toString(), QStringLiteral("Bomba 1"));
        QCOMPARE(filtrada.linhas.at(1).at(1).toString(), QStringLiteral("outro"));
    }

    // A view may come in another order at each read: the key of a row is its content, so the marks follow it.
    void marcaDeViewSegueALinha() {
        QTemporaryDir dir;
        const QString banco = dir.filePath(QStringLiteral("v.sqlite"));
        criarBancoSql(banco, {QStringLiteral("CREATE TABLE t (id INTEGER, nome TEXT)"),
                              QStringLiteral("WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < 200) "
                                             "INSERT INTO t SELECT i, 'linha ' || i FROM n"),
                              QStringLiteral("CREATE VIEW v AS SELECT * FROM t ORDER BY random()")});
        mdb2sql::CatalogoSqlite cat;
        QVERIFY(cat.abrir(banco));
        mdb2sql::OpcoesTermos contem;
        contem.contem = true;
        const auto chaves = [&cat, &contem](const QString& tabelaRestrita) {
            QHash<int, qint64> porId;
            const auto resultado = mdb2sql::pesquisarTermos(cat, QStringLiteral("linha"), contem, tabelaRestrita);
            if (const auto* achada = acharTabela(resultado, QStringLiteral("v"))) {
                for (qsizetype i = 0; i < achada->pagina.linhas.size(); ++i) {
                    porId.insert(achada->pagina.linhas.at(i).at(0).toInt(), achada->pagina.chavesLinhas.at(i));
                }
            }
            return porId;
        };
        const QHash<int, qint64> primeira = chaves({});
        QCOMPARE(primeira.size(), 200);
        QCOMPARE(chaves({}), primeira);
        QCOMPARE(chaves(QStringLiteral("v")), primeira);
    }

    // Exact: only the spaces at the ends of the cell are left out, as in the other versions.
    void exatoTiraSoEspacosDaCelula() {
        QTemporaryDir dir;
        const QString banco = dir.filePath(QStringLiteral("e.sqlite"));
        criarBancoSql(banco, {QStringLiteral("CREATE TABLE t (x TEXT)"),
                              QStringLiteral("INSERT INTO t VALUES ('abc'), ('  abc '), ('abc' || char(10)), ('abc' || char(9))")});
        mdb2sql::CatalogoSqlite cat;
        QVERIFY(cat.abrir(banco));
        const auto resultado = mdb2sql::pesquisarTermos(cat, QStringLiteral("abc"), {});
        QCOMPARE(resultado.tabelas.size(), 1);
        QCOMPARE(resultado.tabelas.at(0).linhasEncontradas, qint64(2));
    }
};

QTEST_GUILESS_MAIN(PesquisaTermosTests)
#include "PesquisaTermosTests.moc"
