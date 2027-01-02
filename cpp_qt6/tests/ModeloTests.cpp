// QtTest suite for ModeloPaginaTabela, ModeloListaTabelas and multi-word proxy filter
// verified with QAbstractItemModelTester.
#include "dominio/DecimalExato.h"
#include "dominio/Formatacao.h"
#include "modelos/ModeloListaTabelas.h"
#include "modelos/ModeloPaginaTabela.h"
#include "modelos/OrdemResultado.h"

#include <QAbstractItemModelTester>
#include <QByteArray>
#include <QItemSelectionModel>
#include <QPersistentModelIndex>
#include <QSortFilterProxyModel>
#include <QTest>

class ModeloTests : public QObject {
    Q_OBJECT

private slots:
    void singleDoAccessFicaComONumeroMaisCurto() {
        QCOMPARE(mdb2sql::doubleDoSingle(0.1F), 0.1);
        QCOMPARE(mdb2sql::doubleDoSingle(-3.14159F), -3.14159);
        QCOMPARE(mdb2sql::doubleDoSingle(1.2345678F), 1.2345678); // 7 digits would change the value
        QCOMPARE(mdb2sql::doubleDoSingle(16777216.0F), 16777216.0);
        QCOMPARE(mdb2sql::doubleDoSingle(1e-20F), 1e-20);
    }

    void modeloPaginaPassaModelTesterEFormataValores() {
        mdb2sql::ModeloPaginaTabela modelo;
        QAbstractItemModelTester tester(&modelo, QAbstractItemModelTester::FailureReportingMode::Fatal);
        (void)tester;

        mdb2sql::PaginaDados pag;
        pag.tabela = QStringLiteral("T1");
        pag.colunas = {QStringLiteral("id"), QStringLiteral("nome"), QStringLiteral("bin")};
        pag.ehNumerica = {true, false, false};
        pag.deslocamento = 100;
        pag.totalFiltrado = 250;
        pag.linhas = {
            {42.0, QVariant(QMetaType(QMetaType::QString)), QByteArray("abcd")},
            {7, QStringLiteral("a\tb\nc"), QVariant()},
        };

        modelo.definirPagina(pag);
        QCOMPARE(modelo.rowCount(), 2);
        QCOMPARE(modelo.columnCount(), 3);
        QCOMPARE(modelo.rowCount(modelo.index(0, 0)), 0);

        // Whole double shown without .0 and right-aligned
        QCOMPARE(modelo.data(modelo.index(0, 0), Qt::DisplayRole).toString(), QStringLiteral("42"));
        QCOMPARE(modelo.data(modelo.index(0, 0), Qt::TextAlignmentRole).toInt(),
                 static_cast<int>(Qt::AlignRight | Qt::AlignVCenter));

        // NULL shown empty, EhNuloRole true
        QCOMPARE(modelo.data(modelo.index(0, 1), Qt::DisplayRole).toString(), QString());
        QVERIFY(modelo.data(modelo.index(0, 1), mdb2sql::ModeloPaginaTabela::EhNuloRole).toBool());

        // BLOB: readable text as it is, anything else in hexadecimal
        QCOMPARE(modelo.data(modelo.index(0, 2), Qt::DisplayRole).toString(), QStringLiteral("abcd"));
        QCOMPARE(mdb2sql::textoDeBytes(QByteArray("\x01\xab", 2)), QStringLiteral("01AB"));
        QCOMPARE(mdb2sql::textoDeBytes(QByteArray("\xff", 1)), QStringLiteral("FF"));

        // Vertical header reflects offset (1-based)
        QCOMPARE(modelo.headerData(0, Qt::Vertical, Qt::DisplayRole).toString(),
                 QStringLiteral("101"));
        QCOMPARE(modelo.headerData(1, Qt::Vertical, Qt::DisplayRole).toString(),
                 QStringLiteral("102"));

        // TSV escaping
        QCOMPARE(modelo.linhaComoTsv(1), QStringLiteral("7\t\"a\tb\nc\"\t"));

        // Tooltip must return plain text (never literal HTML entities like &amp; / &lt;),
        // and IEEE-754 doubles keep exact shortest round-trip precision (>15 digits).
        mdb2sql::PaginaDados pagTip;
        pagTip.tabela = QStringLiteral("T2");
        pagTip.colunas = {QStringLiteral("txt"), QStringLiteral("dbl")};
        pagTip.ehNumerica = {false, true};
        pagTip.linhas = {{QStringLiteral("A & <B> \"C\""), 1.0000000000000002}};
        modelo.definirPagina(pagTip);
        QCOMPARE(modelo.data(modelo.index(0, 0), Qt::ToolTipRole).toString(),
                 QStringLiteral("A & <B> \"C\""));
        QCOMPARE(modelo.data(modelo.index(0, 1), Qt::DisplayRole).toString(),
                 QStringLiteral("1.0000000000000002"));

        modelo.limpar();
        QCOMPARE(modelo.rowCount(), 0);
        QCOMPARE(modelo.columnCount(), 0);
    }

    // A click on a title of a result: numbers by their value, also decimals longer than a double and 1e+20; NULL last in both
    // directions; the column of the marks orders nothing.
    void ordemDoResultadoPeloValor() {
        mdb2sql::ModeloPaginaTabela modelo;
        modelo.definirColunaMarcaHabilitada(true);
        mdb2sql::PaginaDados pagina;
        pagina.colunas = {QStringLiteral("d"), QStringLiteral("f")};
        pagina.ehNumerica = {true, true};
        pagina.linhas = {{QStringLiteral("10.50"), 1e20}, {QStringLiteral("-3"), 2.5}, {QVariant(), QVariant()},
                         {QStringLiteral("10.5000000000000000001"), -7.0}, {QStringLiteral("9"), 3.0}};
        modelo.definirPagina(pagina);
        mdb2sql::OrdemResultado ordem;
        ordem.setSourceModel(&modelo);
        ordem.setSortRole(mdb2sql::ModeloPaginaTabela::ValorBrutoRole);
        const auto linhas = [&ordem] {
            QList<int> origem;
            for (int r = 0; r < ordem.rowCount(); ++r) {
                origem.append(ordem.mapToSource(ordem.index(r, 0)).row());
            }
            return origem;
        };
        ordem.sort(1, Qt::AscendingOrder);
        QCOMPARE(linhas(), (QList<int>{1, 4, 0, 3, 2}));
        ordem.sort(1, Qt::DescendingOrder);
        QCOMPARE(linhas(), (QList<int>{3, 0, 4, 1, 2}));
        ordem.sort(2, Qt::AscendingOrder);
        QCOMPARE(linhas(), (QList<int>{3, 1, 4, 0, 2}));
        ordem.sort(0, Qt::DescendingOrder);
        QCOMPARE(linhas(), (QList<int>{3, 1, 4, 0, 2}));

        // One column with integers, reals and the values that are not numbers: the order of DuckDB, text after all of them.
        modelo.definirColunaMarcaHabilitada(false);
        pagina.colunas = {QStringLiteral("m")};
        pagina.ehNumerica = {true};
        pagina.linhas = {{qQNaN()}, {3}, {QStringLiteral("x")}, {-1e20}, {qInf()}, {2.5}, {-qInf()}, {QVariant()}, {4e-7}, {QByteArray("1")}};
        modelo.definirPagina(pagina);
        ordem.sort(0, Qt::AscendingOrder);
        QCOMPARE(linhas(), (QList<int>{6, 3, 8, 5, 1, 4, 0, 9, 2, 7}));
        ordem.sort(0, Qt::DescendingOrder);
        QCOMPARE(linhas(), (QList<int>{2, 9, 0, 4, 1, 5, 8, 3, 6, 7}));

        mdb2sql::DecimalNormalizado zero;
        mdb2sql::DecimalNormalizado menosZero;
        QVERIFY(mdb2sql::decomporDecimalExato(QStringLiteral("0.00"), zero) && mdb2sql::decomporDecimalExato(QStringLiteral("-0"), menosZero));
        QCOMPARE(mdb2sql::compararDecimalExato(zero, menosZero), 0);
        for (const char* texto : {"", "-", ".", "1,5", "1e3"}) {
            QVERIFY2(!mdb2sql::decomporDecimalExato(QLatin1StringView(texto), zero), texto);
        }
        QCOMPARE(mdb2sql::nomesUnicosColunas({QStringLiteral("a"), QStringLiteral("A"), QStringLiteral("a_2"), QString()}),
                 (QStringList{QStringLiteral("a"), QStringLiteral("A_2"), QStringLiteral("a_2_2"), QStringLiteral("coluna")}));
    }

    void modeloListaPreservaSelecaoEFiltraMultiPalavra() {
        mdb2sql::ModeloListaTabelas modelo;
        QAbstractItemModelTester tester(&modelo, QAbstractItemModelTester::FailureReportingMode::Fatal);
        (void)tester;

        QSortFilterProxyModel proxy;
        proxy.setSourceModel(&modelo);
        proxy.setFilterKeyColumn(mdb2sql::ModeloListaTabelas::ColunaNome);
        proxy.setSortRole(mdb2sql::ModeloListaTabelas::OrdenacaoRole);
        QAbstractItemModelTester proxyTester(&proxy,
                                             QAbstractItemModelTester::FailureReportingMode::Fatal);
        (void)proxyTester;

        QList<mdb2sql::EntradaCatalogo> lista = {
            {QStringLiteral("orders_2026 [v1]"), false, 0, mdb2sql::EstadoContagem::Pendente, {}},
            {QStringLiteral("customers_main"), false, 0, mdb2sql::EstadoContagem::Pendente, {}},
            {QStringLiteral("broken_view"), true, 0, mdb2sql::EstadoContagem::Pendente, {}},
        };
        modelo.definirEntradas(lista);
        QCOMPARE(modelo.rowCount(), 3);
        QCOMPARE(modelo.data(modelo.index(0, 1), Qt::DisplayRole).toString(),
                 QStringLiteral("..."));

        // Selection preserved across incremental count updates (no model reset)
        QItemSelectionModel selecao(&proxy);
        selecao.select(proxy.index(1, 0),
                       QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        const QPersistentModelIndex persistente(proxy.index(1, 0));
        QVERIFY(persistente.isValid());
        QVERIFY(modelo.atualizarContagem(QStringLiteral("orders_2026 [v1]"), true, 1250, {}));
        QVERIFY(modelo.atualizarContagem(QStringLiteral("customers_main"), true, 900, {}));
        QVERIFY(modelo.atualizarContagem(QStringLiteral("broken_view"), false, 0,
                                         QStringLiteral("no such table: x")));
        QVERIFY(persistente.isValid());
        QCOMPARE(persistente.data(mdb2sql::ModeloListaTabelas::NomeTabelaRole).toString(),
                 QStringLiteral("customers_main"));
        QCOMPARE(selecao.selectedRows().size(), 1);
        QCOMPARE(selecao.selectedRows()
                     .first()
                     .data(mdb2sql::ModeloListaTabelas::NomeTabelaRole)
                     .toString(),
                 QStringLiteral("customers_main"));
        QCOMPARE(modelo.data(modelo.index(2, 1), Qt::DisplayRole).toString(), QString());
        QCOMPARE(modelo.data(modelo.index(2, 1), Qt::ToolTipRole).toString(),
                 QStringLiteral("no such table: x"));

        // Multi-word out-of-order filter with regex metacharacters escaped
        proxy.setFilterRegularExpression(
            mdb2sql::filtroMultiPalavraRegex(QStringLiteral("[v1] orders")));
        QCOMPARE(proxy.rowCount(), 1);
        QCOMPARE(proxy.index(0, 0).data(mdb2sql::ModeloListaTabelas::NomeTabelaRole).toString(),
                 QStringLiteral("orders_2026 [v1]"));

        // Numeric sorting by OrdenacaoRole (900 < 1250, not string "1.250" < "900")
        proxy.setFilterRegularExpression(QRegularExpression());
        proxy.sort(mdb2sql::ModeloListaTabelas::ColunaLinhas, Qt::DescendingOrder);
        QCOMPARE(proxy.index(0, 0).data(mdb2sql::ModeloListaTabelas::NomeTabelaRole).toString(),
                 QStringLiteral("orders_2026 [v1]"));
        QCOMPARE(proxy.index(1, 0).data(mdb2sql::ModeloListaTabelas::NomeTabelaRole).toString(),
                 QStringLiteral("customers_main"));
        QCOMPARE(proxy.index(2, 0).data(mdb2sql::ModeloListaTabelas::NomeTabelaRole).toString(),
                 QStringLiteral("broken_view"));
    }
};

QTEST_GUILESS_MAIN(ModeloTests)

#include "ModeloTests.moc"
