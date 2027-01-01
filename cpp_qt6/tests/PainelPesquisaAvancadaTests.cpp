// End-to-end QtTest suite for PainelPesquisaAvancada (filter-on-filter, step strips, splitters, marks, prompts).
#include "infra/CatalogoSqlite.h"
#include "infra/PesquisaTermos.h"
#include "ui/PainelPesquisaAvancada.h"
#include "ui/Tema.h"

#include "AuxiliarTestes.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QListWidget>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalSpy>
#include <QSplitter>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QWheelEvent>

#include <cstdlib>

using mdb2sql::testes::criarBancoSql;

namespace {

    QString linhas(std::initializer_list<QString> itens) {
        return QStringList(itens).join(QChar(0x0A));
    }

} // namespace

class PainelPesquisaAvancadaTests : public QObject {
    Q_OBJECT

private slots:
    void caixasRedimensionaveisEDivisoresNaoColapsaveis() {
        mdb2sql::PainelPesquisaAvancada painel;
        painel.resize(1100, 720);
        painel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&painel));

        QSplitter* vert = painel.divisorVertical();
        QSplitter* horiz = painel.divisorResultado();
        QVERIFY(vert != nullptr);
        QVERIFY(horiz != nullptr);
        QCOMPARE(vert->count(), 3);
        QVERIFY(!vert->childrenCollapsible());
        QVERIFY(!horiz->childrenCollapsible());
        for (int i = 0; i < vert->count(); ++i) {
            QVERIFY(vert->widget(i)->minimumHeight() >= mdb2sql::tema::alturaMinCaixaTermos);
        }
        QVERIFY(horiz->widget(0)->minimumWidth() >= mdb2sql::tema::larguraMinListaTermos);
        QVERIFY(horiz->widget(1)->minimumWidth() >= mdb2sql::tema::larguraMinGradeTermos);
    }

    // Preferences...: OK is valid for the next search and shows next to the count of lines; Cancel changes nothing.
    void asTresCaixasTemAMesmaAltura() {
        mdb2sql::PainelPesquisaAvancada painel;
        for (const QSize& tamanho : {QSize(1100, 720), QSize(1100, 900), QSize(700, 640)}) {
            painel.resize(tamanho);
            painel.show();
            QVERIFY(QTest::qWaitForWindowExposed(&painel));
            QApplication::processEvents();
            const int termos = painel.editorTermos()->height();
            QVERIFY(termos >= mdb2sql::tema::alturaMinCaixaTermos);
            QVERIFY2(std::abs(painel.divisorResultado()->height() - termos) <= 2, qPrintable(QString::number(tamanho.height())));
            QVERIFY2(std::abs(painel.caixaNaoEncontrados()->height() - termos) <= 2, qPrintable(QString::number(tamanho.height())));
        }
    }

    void preferenciasValemNaProximaPesquisa() {
        mdb2sql::PainelPesquisaAvancada painel;
        painel.show();
        painel.definirBancoAberto(true);
        painel.definirTabelaAtual(QStringLiteral("pts"));
        painel.editorTermos()->setPlainText(QStringLiteral("U9A\n\n-\nU9A\n"));
        const auto* contagem = painel.findChild<QLabel*>(QStringLiteral("contagemTermosAvancada"));
        QCOMPARE(contagem->text(), QStringLiteral("4 linhas de entrada · Exato · Todas as tabelas"));

        const auto escolher = [&painel](const QString& botao) {
            QTimer::singleShot(0, &painel, [botao] {
                auto* caixa = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(caixa);
                for (QRadioButton* opcao : caixa->findChildren<QRadioButton*>()) {
                    if (opcao->text() == QStringLiteral("Contém") || opcao->text() == QStringLiteral("Tabela atual")) {
                        opcao->click();
                    }
                }
                for (QPushButton* b : caixa->findChildren<QPushButton*>()) {
                    if (b->text() == botao) {
                        b->click();
                    }
                }
            });
            painel.findChild<QPushButton*>(QStringLiteral("botaoPreferenciasTermos"))->click();
        };
        escolher(QStringLiteral("Cancelar"));
        QCOMPARE(contagem->text(), QStringLiteral("4 linhas de entrada · Exato · Todas as tabelas"));
        escolher(QStringLiteral("OK"));
        QCOMPARE(contagem->text(), QStringLiteral("4 linhas de entrada · Contém · Tabela atual"));

        QSignalSpy pedido(&painel, &mdb2sql::PainelPesquisaAvancada::etapasPesquisaSolicitada);
        painel.executarPesquisa();
        QCOMPARE(pedido.count(), 1);
        QCOMPARE(pedido.at(0).at(1).toString(), QStringLiteral("pts"));
        QVERIFY(pedido.at(0).at(0).value<QList<mdb2sql::EtapaPesquisaTermos>>().first().opcoes.contem);
    }

    void filtroSobreFiltroFaixasVoltarEditarERemover() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath(QStringLiteral("ui_termos.sqlite"));
        criarBancoSql(
            dbPath,
            {QStringLiteral("CREATE TABLE pts (rtu INTEGER, sub TEXT, desc TEXT)"),
             QStringLiteral("INSERT INTO pts VALUES "
                            "(50, 'U9A', 'GENERADOR CGS'), "
                            "(50, 'U9A', 'TURBINA CGI'), "
                            "(51, 'U18A', 'GENERADOR AUX')")});

        mdb2sql::CatalogoSqlite cat;
        QVERIFY(cat.abrir(dbPath));

        mdb2sql::PainelPesquisaAvancada painel;
        painel.resize(1100, 720);
        painel.show();
        painel.definirBancoAberto(true);

        // Wire synchronous execution against CatalogoSqlite for deterministic UI testing.
        connect(&painel, &mdb2sql::PainelPesquisaAvancada::etapasPesquisaSolicitada, &painel,
                [&](const QList<mdb2sql::EtapaPesquisaTermos>& etapas, const QString& restrita) {
                    painel.aplicarResultado(
                        mdb2sql::pesquisarEtapasTermos(cat, etapas, restrita), 5);
                });

        auto* btnNova = painel.findChild<QPushButton*>(QStringLiteral("botaoAlvoNovaPesquisa"));
        auto* btnNoRes = painel.findChild<QPushButton*>(QStringLiteral("botaoAlvoNoResultado"));
        auto* btnPesquisar = painel.findChild<QPushButton*>(QStringLiteral("botaoPesquisarTermos"));
        auto* btnVoltar = painel.findChild<QPushButton*>(QStringLiteral("botaoVoltarTermos"));
        auto* contem = painel.findChild<QPushButton*>(QStringLiteral("botaoModoContem"));
        QVERIFY(btnNova && btnNoRes && btnPesquisar && btnVoltar && contem);

        // Step 1: Exact search for U9A and AUSENTE_1 -> 2 rows in pts, 1 unfound.
        painel.editorTermos()->setPlainText(
            linhas({QStringLiteral("U9A"), QStringLiteral("AUSENTE_1")}));
        btnPesquisar->click();
        QCOMPARE(painel.etapasAtivas().size(), 1);
        QCOMPARE(painel.modeloResultado()->rowCount(), 2);
        QCOMPARE(painel.caixaNaoEncontrados()->toPlainText(), QStringLiteral("AUSENTE_1"));
        QVERIFY(btnNoRes->isEnabled());
        QVERIFY(!btnVoltar->isEnabled()); // one step in Nova pesquisa: nothing to go back to

        // Voltar out of "No resultado" with one step: its text returns to the box and the result stays.
        btnNoRes->click();
        QVERIFY(btnVoltar->isEnabled());
        btnVoltar->click();
        QVERIFY(btnNova->isChecked() && !btnVoltar->isEnabled());
        QCOMPARE(painel.editorTermos()->toPlainText(), linhas({QStringLiteral("U9A"), QStringLiteral("AUSENTE_1")}));
        QCOMPARE(painel.modeloResultado()->rowCount(), 2);

        // Switch to "No resultado": box clears and Step 1 strip appears at the top of the terms box.
        btnNoRes->click();
        QVERIFY(painel.editorTermos()->toPlainText().isEmpty());
        auto* barra = painel.editorTermos()->barraEtapas();
        QVERIFY(barra->isVisible());
        QCOMPARE(barra->quantidadeEtapas(), 1);
        QCOMPARE(mdb2sql::BarraEtapasTermos::dicaCompletaEtapa(0, painel.etapasAtivas().at(0)),
                 QStringLiteral("Etapa 1 (Exato): U9A, AUSENTE_1"));

        // Step 2 in "No resultado" (Contains "generador" + "AUSENTE_2") -> narrows to 1 row, 2 unfound.
        contem->click();
        painel.editorTermos()->setPlainText(
            linhas({QStringLiteral("generador"), QStringLiteral("AUSENTE_2")}));
        btnPesquisar->click();
        QCOMPARE(painel.etapasAtivas().size(), 2);
        QCOMPARE(barra->quantidadeEtapas(), 2);
        QCOMPARE(painel.modeloResultado()->rowCount(), 1);
        QCOMPARE(painel.caixaNaoEncontrados()->toPlainText(),
                 linhas({QStringLiteral("AUSENTE_1"), QStringLiteral("AUSENTE_2")}));

        // Remove Step 1 via 'x' on hover -> re-runs Step 2 alone: both GENERADOR rows (U9A + U18A) match,
        // and AUSENTE_1 immediately leaves Nao encontrados!
        const QPoint centroX = barra->retanguloRemover(0).center();
        QTest::mouseClick(barra, Qt::LeftButton, Qt::NoModifier, centroX);
        QCOMPARE(painel.etapasAtivas().size(), 1);
        QCOMPARE(painel.modeloResultado()->rowCount(), 2);
        QCOMPARE(painel.caixaNaoEncontrados()->toPlainText(), QStringLiteral("AUSENTE_2"));

        // Add another step ("51") -> 1 row (U18A), then test "Voltar" restoring previous result + terms!
        painel.findChild<QPushButton*>(QStringLiteral("botaoModoExato"))->click();
        painel.editorTermos()->setPlainText(QStringLiteral("51"));
        btnPesquisar->click();
        QCOMPARE(painel.etapasAtivas().size(), 2);
        QCOMPARE(painel.modeloResultado()->rowCount(), 1);

        btnVoltar->click();
        QCOMPARE(painel.etapasAtivas().size(), 1);
        QCOMPARE(painel.modeloResultado()->rowCount(), 2);
        QCOMPARE(painel.editorTermos()->toPlainText(), QStringLiteral("51"));

        // Click body of Step 1 strip -> loads Step 1 for editing.
        QTest::mouseClick(barra, Qt::LeftButton, Qt::NoModifier, barra->pontoCorpoEtapa(0));
        QVERIFY(painel.etapasAtivas().isEmpty());
        QVERIFY(btnNova->isChecked());
        QVERIFY(painel.editorTermos()->toPlainText().contains(QStringLiteral("generador")));

        // Editing the first of two steps keeps the second one: its pasted list exists nowhere else.
        btnPesquisar->click();
        btnNoRes->click();
        painel.editorTermos()->setPlainText(QStringLiteral("51"));
        btnPesquisar->click();
        QCOMPARE(painel.etapasAtivas().size(), 2);
        QTest::mouseClick(barra, Qt::LeftButton, Qt::NoModifier, barra->pontoCorpoEtapa(0));
        QCOMPARE(painel.etapasAtivas().size(), 1);
        QCOMPARE(painel.etapasAtivas().at(0).texto, QStringLiteral("51"));
        QVERIFY(painel.editorTermos()->toPlainText().contains(QStringLiteral("generador")));
    }

    void marcasIndependentesSoMarcadasEConfirmacoes() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath(QStringLiteral("marcas_termos.sqlite"));
        criarBancoSql(
            dbPath,
            {QStringLiteral("CREATE TABLE pts (rtu INTEGER, sub TEXT, desc TEXT)"),
             QStringLiteral("INSERT INTO pts VALUES "
                            "(50, 'U9A', 'GENERADOR CGS'), "
                            "(50, 'U9A', 'TURBINA CGI')")});

        mdb2sql::CatalogoSqlite cat;
        QVERIFY(cat.abrir(dbPath));

        mdb2sql::PainelPesquisaAvancada painel;
        painel.resize(1100, 720);
        painel.show();
        painel.definirBancoAberto(true);
        connect(&painel, &mdb2sql::PainelPesquisaAvancada::etapasPesquisaSolicitada, &painel,
                [&](const QList<mdb2sql::EtapaPesquisaTermos>& etapas, const QString& restrita) {
                    painel.aplicarResultado(
                        mdb2sql::pesquisarEtapasTermos(cat, etapas, restrita), 3);
                });

        auto* btnPesquisar = painel.findChild<QPushButton*>(QStringLiteral("botaoPesquisarTermos"));
        auto* btnCopiar = painel.findChild<QPushButton*>(QStringLiteral("botaoCopiarTermos"));
        auto* btnExportar = painel.findChild<QPushButton*>(QStringLiteral("botaoExportarTermosCsv"));
        auto* btnDesmarcar = painel.findChild<QPushButton*>(QStringLiteral("botaoDesmarcarTermos"));
        auto* chkSoMarcadas = painel.findChild<QCheckBox*>(QStringLiteral("checkSoMarcadasTermos"));
        QVERIFY(btnPesquisar && btnCopiar && btnExportar && btnDesmarcar && chkSoMarcadas);

        painel.editorTermos()->setPlainText(QStringLiteral("U9A"));
        btnPesquisar->click();
        QCOMPARE(painel.modeloResultado()->rowCount(), 2);
        QVERIFY(!painel.temLinhasMarcadas());

        // Mark row 0 via model checkable column.
        const QModelIndex idxCheck = painel.modeloResultado()->index(0, 0);
        QVERIFY(painel.modeloResultado()->setData(idxCheck, Qt::Checked, Qt::CheckStateRole));
        QVERIFY(painel.temLinhasMarcadas());
        QCOMPARE(painel.totalLinhasMarcadas(), 1);

        // Copy Data asks confirmation when marked rows exist and copies only the marked row.
        QApplication::clipboard()->clear();
        painel.definirEscolhaMarcadasParaTeste(
            mdb2sql::PainelPesquisaAvancada::EscolhaMarcadas::SomenteMarcadas);
        btnCopiar->click();
        QCOMPARE(painel.perguntasMarcadasExibidas(), 1);
        const QString copiado = QApplication::clipboard()->text();
        QVERIFY(copiado.contains(QStringLiteral("GENERADOR CGS")));
        QVERIFY(!copiado.contains(QStringLiteral("TURBINA CGI")));

        // Save (the report in Excel) asks too and emits only the marked row when SomenteMarcadas is chosen.
        QSignalSpy spyExport(&painel, &mdb2sql::PainelPesquisaAvancada::relatorioSolicitado);
        QVERIFY(btnExportar->isEnabled());
        painel.findChild<QPushButton*>(QStringLiteral("botaoSalvarTermos"))->click();
        QCOMPARE(painel.perguntasMarcadasExibidas(), 2);
        QCOMPARE(spyExport.count(), 1);
        QCOMPARE(spyExport.at(0).at(0).toString(), QStringLiteral("xlsx"));
        const auto pagExp = spyExport.at(0).at(1).value<QList<QPair<QString, mdb2sql::PaginaDados>>>().constFirst().second;
        QCOMPARE(pagExp.linhas.size(), 1);
        QCOMPARE(pagExp.linhas.at(0).at(2).toString(), QStringLiteral("GENERADOR CGS"));

        // "So as marcadas" narrows the displayed grid to the 1 marked row; "Desmarcar todas" restores all.
        chkSoMarcadas->setChecked(true);
        QCOMPARE(painel.modeloResultado()->rowCount(), 1);
        btnDesmarcar->click();
        QVERIFY(!painel.temLinhasMarcadas());
        QVERIFY(!chkSoMarcadas->isChecked());
        QCOMPARE(painel.modeloResultado()->rowCount(), 2);

        // Regression: Enter runs search; Ctrl+Enter inserts newline; descending sort keeps NULL last;
        // multi-table marks export emits all marked tables without dropping any.
        const QString dbMultiPath = dir.filePath(QStringLiteral("multi_marcas.sqlite"));
        criarBancoSql(
            dbMultiPath,
            {QStringLiteral("CREATE TABLE t1 (id INTEGER, nome TEXT)"),
             QStringLiteral("INSERT INTO t1 VALUES (1, 'ALVO'), (2, NULL)"),
             QStringLiteral("CREATE TABLE t2 (id INTEGER, nome TEXT)"),
             QStringLiteral("INSERT INTO t2 VALUES (10, 'ALVO')")});
        mdb2sql::CatalogoSqlite catMulti;
        QVERIFY(catMulti.abrir(dbMultiPath));

        mdb2sql::PainelPesquisaAvancada painelMulti;
        painelMulti.resize(1100, 720);
        painelMulti.show();
        painelMulti.definirBancoAberto(true);
        connect(&painelMulti, &mdb2sql::PainelPesquisaAvancada::etapasPesquisaSolicitada,
                &painelMulti,
                [&](const QList<mdb2sql::EtapaPesquisaTermos>& etapas, const QString& restrita) {
                    painelMulti.aplicarResultado(
                        mdb2sql::pesquisarEtapasTermos(catMulti, etapas, restrita), 2);
                });

        // Ctrl+Enter inserts newline without starting search; plain Enter triggers search.
        painelMulti.editorTermos()->setPlainText(QStringLiteral("ALVO"));
        QTest::keyClick(painelMulti.editorTermos(), Qt::Key_Return, Qt::ControlModifier);
        QVERIFY(painelMulti.editorTermos()->toPlainText().contains(QLatin1Char('\n')));
        QCOMPARE(painelMulti.etapasAtivas().size(), 0);
        painelMulti.editorTermos()->setPlainText(QStringLiteral("ALVO\n2"));
        QTest::keyClick(painelMulti.editorTermos(), Qt::Key_Return, Qt::NoModifier);
        QCOMPARE(painelMulti.etapasAtivas().size(), 1);
        QCOMPARE(painelMulti.modeloResultado()->rowCount(), 2);

        // Descending sort on 'nome' (col 2) must keep NULL last, not first!
        painelMulti.gradeResultado()->sortByColumn(2, Qt::DescendingOrder);
        auto* proxyMulti = painelMulti.gradeResultado()->model();
        QCOMPARE(proxyMulti->data(proxyMulti->index(0, 2), Qt::DisplayRole).toString(),
                 QStringLiteral("ALVO"));
        QVERIFY(proxyMulti->data(proxyMulti->index(1, 2), mdb2sql::ModeloPaginaTabela::EhNuloRole)
                    .toBool());

        // Mark 1 row in t1 and 1 row in t2 -> export emits both tables!
        QVERIFY(painelMulti.modeloResultado()->setData(
            painelMulti.modeloResultado()->index(0, 0), Qt::Checked, Qt::CheckStateRole));
        auto* listaHit = painelMulti.findChild<QListWidget*>(QStringLiteral("listaTabelasTermos"));
        QVERIFY(listaHit != nullptr && listaHit->count() == 2);
        listaHit->setCurrentRow(1);
        QVERIFY(painelMulti.modeloResultado()->setData(
            painelMulti.modeloResultado()->index(0, 0), Qt::Checked, Qt::CheckStateRole));
        QCOMPARE(painelMulti.totalLinhasMarcadas(), 2);
        QCOMPARE(painelMulti.paginasMarcadasTodas().size(), 2);

        QSignalSpy spyMultiExp(
            &painelMulti, &mdb2sql::PainelPesquisaAvancada::relatorioSolicitado);
        painelMulti.definirEscolhaMarcadasParaTeste(
            mdb2sql::PainelPesquisaAvancada::EscolhaMarcadas::SomenteMarcadas);
        auto* btnExpMulti =
            painelMulti.findChild<QPushButton*>(QStringLiteral("botaoSalvarTermos"));
        QVERIFY(btnExpMulti != nullptr);
        btnExpMulti->click();
        QCOMPARE(spyMultiExp.count(), 1);
        const auto abasEmitidas =
            spyMultiExp.at(0).at(1).value<QList<QPair<QString, mdb2sql::PaginaDados>>>();
        QCOMPARE(abasEmitidas.size(), 2);

        // Keyboard accessibility on BarraEtapasTermos: accessible name + Delete removes step.
        auto* barraMulti = painelMulti.editorTermos()->barraEtapas();
        QCOMPARE(barraMulti->accessibleName(), QStringLiteral("Etapas da pesquisa"));
        QCOMPARE(barraMulti->focusPolicy(), Qt::StrongFocus);
        auto* btnNoResMulti =
            painelMulti.findChild<QPushButton*>(QStringLiteral("botaoAlvoNoResultado"));
        btnNoResMulti->click();
        QVERIFY(barraMulti->isVisible());
        barraMulti->setFocus();
        QTest::keyClick(barraMulti, Qt::Key_Delete);
        QVERIFY(painelMulti.etapasAtivas().isEmpty());

        // More steps than the bar shows: a wheel and a touchpad (pixels, no angle) go through them.
        mdb2sql::BarraEtapasTermos cheia;
        cheia.definirEtapas(QList<mdb2sql::EtapaPesquisaTermos>(6));
        cheia.resize(300, 60);
        const int topo = cheia.pontoCorpoEtapa(0).y();
        const auto girar = [&cheia](QPoint pixels, QPoint angulo) {
            QWheelEvent roda(QPointF(10, 10), cheia.mapToGlobal(QPointF(10, 10)), pixels, angulo, Qt::NoButton, Qt::NoModifier,
                             Qt::NoScrollPhase, false);
            QApplication::sendEvent(&cheia, &roda);
            return cheia.pontoCorpoEtapa(0).y();
        };
        const int depois = girar({0, -8}, {});
        QVERIFY2(depois < topo, qPrintable(QString::number(depois)));
        QCOMPARE(girar({}, {0, 120}), topo);
    }

    // As in the other versions: the rows in the order of the pasted terms, up to Rows; the copy has every row found; "Only
    // marked" and the question of the copy are of the table on the screen.
    void linhasMarcasECopiaDaTabelaNaTela() {
        QTemporaryDir dir;
        const QString caminho = dir.filePath(QStringLiteral("duas.sqlite"));
        criarBancoSql(caminho, {QStringLiteral("CREATE TABLE a (x TEXT)"), QStringLiteral("INSERT INTO a VALUES ('um'), ('dois'), ('tres')"),
                                QStringLiteral("CREATE TABLE b (x TEXT)"), QStringLiteral("INSERT INTO b VALUES ('dois')")});
        mdb2sql::CatalogoSqlite cat;
        QVERIFY(cat.abrir(caminho));
        mdb2sql::PainelPesquisaAvancada painel;
        painel.definirBancoAberto(true);
        connect(&painel, &mdb2sql::PainelPesquisaAvancada::etapasPesquisaSolicitada, &painel,
                [&](const QList<mdb2sql::EtapaPesquisaTermos>& etapas, const QString& restrita) {
                    painel.aplicarResultado(mdb2sql::pesquisarEtapasTermos(cat, etapas, restrita), 1);
                });
        int linhas = 2;
        painel.definirLinhasNaTela([&linhas] { return linhas; });
        QSignalSpy avisos(&painel, &mdb2sql::PainelPesquisaAvancada::copiado);
        painel.editorTermos()->setPlainText(QStringLiteral("tres\num\ndois"));
        painel.findChild<QPushButton*>(QStringLiteral("botaoPesquisarTermos"))->click();
        auto* modelo = painel.modeloResultado();
        const auto coluna = [modelo] {
            QStringList valores;
            for (int r = 0; r < modelo->rowCount(); ++r) {
                valores.append(modelo->textoCelulaBruto(r, 0));
            }
            return valores;
        };
        QCOMPARE(coluna(), (QStringList{QStringLiteral("tres"), QStringLiteral("um")}));
        painel.copiarDadosResultado();
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("x\ntres\num\ndois"));
        QCOMPARE(avisos.takeFirst().at(0).toString(), QStringLiteral("3 linhas copiadas"));
        linhas = 100;
        painel.atualizarLinhasNaTela();
        QCOMPARE(coluna().size(), 3);

        auto* lista = painel.findChild<QListWidget*>(QStringLiteral("listaTabelasTermos"));
        auto* soMarcadas = painel.findChild<QCheckBox*>(QStringLiteral("checkSoMarcadasTermos"));
        QVERIFY(modelo->alternarMarcaLinha(1));
        soMarcadas->setChecked(true);
        QCOMPARE(coluna(), QStringList{QStringLiteral("um")});
        QCOMPARE(lista->count(), 2);
        lista->setCurrentRow(1);
        QVERIFY(!soMarcadas->isChecked() && soMarcadas->isHidden() && painel.temLinhasMarcadas() && !painel.temMarcasNaTela());
        painel.copiarDadosResultado();
        QCOMPARE(painel.perguntasMarcadasExibidas(), 0);
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("x\ndois"));
        lista->setCurrentRow(0);
        soMarcadas->setChecked(true);
        painel.desmarcarTodas();
        QVERIFY(!painel.temLinhasMarcadas() && !soMarcadas->isChecked());
        QCOMPARE(coluna().size(), 3);

        // Not all the rows in the memory: the copy asks for them and the report reads that table again.
        mdb2sql::OpcoesTermos uma;
        uma.limiteLinhasPorTabela = 1;
        painel.aplicarResultado(mdb2sql::pesquisarEtapasTermos(cat, {{QStringLiteral("um\ndois"), uma}}), 1);
        QSignalSpy pedidas(&painel, &mdb2sql::PainelPesquisaAvancada::achadasSolicitadas);
        painel.copiarDadosResultado();
        QCOMPARE(pedidas.takeFirst().at(0).toString(), QStringLiteral("a"));
        mdb2sql::PaginaDados lida{.tabela = QStringLiteral("a"), .colunas = {QStringLiteral("x")}, .ehNumerica = {false},
                                  .linhas = {{QStringLiteral("um")}, {QStringLiteral("dois")}}};
        painel.receberAchadas(lida);
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("x\num\ndois"));
        QApplication::clipboard()->setText(QStringLiteral("outra"));
        painel.receberAchadas(lida); // nobody waits for it any more
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("outra"));
        // The limit keeps the rows of the first terms, not the first ones of the table.
        QCOMPARE(modelo->textoCelulaBruto(0, 0), QStringLiteral("um"));
        const auto poucas = mdb2sql::pesquisarEtapasTermos(cat, {{QStringLiteral("tres\ndois\num"), uma}}, QStringLiteral("a"));
        QCOMPARE(poucas.tabelas.at(0).pagina.linhas, QList<QVariantList>{{QStringLiteral("tres")}});
        QCOMPARE(painel.paginasInteiras().keys(), QStringList{QStringLiteral("b")});
    }

    // Cancel of a search that runs: a new one leaves its terms in the box; one in the result gives the previous back.
    void cancelarPesquisaDevolveAAnterior() {
        mdb2sql::PainelPesquisaAvancada painel;
        painel.definirBancoAberto(true);
        auto* pesquisar = painel.findChild<QPushButton*>(QStringLiteral("botaoPesquisarTermos"));
        painel.editorTermos()->setPlainText(QStringLiteral("um"));
        pesquisar->click(); // nobody answers it
        painel.cancelarPesquisa();
        QCOMPARE(painel.editorTermos()->toPlainText(), QStringLiteral("um"));
        QVERIFY(painel.etapasAtivas().isEmpty());

        mdb2sql::ResultadoPesquisaTermos resultado;
        resultado.etapas = {{QStringLiteral("um"), {}}};
        resultado.termosBuscados = {QStringLiteral("um")};
        pesquisar->click();
        painel.aplicarResultado(resultado, 1);
        const auto* resumo = painel.findChild<QLabel*>(QStringLiteral("resumoPesquisaAvancada"));
        const QString antes = resumo->text();
        painel.findChild<QPushButton*>(QStringLiteral("botaoAlvoNoResultado"))->click();
        painel.editorTermos()->setPlainText(QStringLiteral("dois"));
        pesquisar->click();
        QCOMPARE(resumo->text(), QStringLiteral("Pesquisando..."));
        QVERIFY(!pesquisar->isEnabled()); // one at a time
        painel.cancelarPesquisa();
        QCOMPARE(resumo->text(), antes);
        QCOMPARE(painel.etapasAtivas().size(), 1);
        QCOMPARE(painel.editorTermos()->toPlainText(), QStringLiteral("dois"));

        resultado.etapas.append({QStringLiteral("dois"), {}});
        mdb2sql::ResultadoTabelaTermos achada{.tabela = QStringLiteral("t"), .linhasEncontradas = 1};
        achada.pagina = {.tabela = QStringLiteral("t"), .colunas = {QStringLiteral("x")}, .ehNumerica = {false},
                         .linhas = {{QStringLiteral("um dois")}}, .chavesLinhas = {7}};
        achada.chavesEncontradas = {7};
        resultado.tabelas = {achada};
        pesquisar->click();
        painel.aplicarResultado(resultado, 1);
        QVERIFY(painel.modeloResultado()->alternarMarcaLinha(0));
        QCOMPARE(painel.tabelasEncontradas(), QStringList{QStringLiteral("t")});
        painel.editorTermos()->setPlainText(QStringLiteral("tres"));
        pesquisar->click(); // the report is of the result on the screen, never of the search that runs
        QVERIFY(!painel.temRelatorio() && !painel.findChild<QPushButton*>(QStringLiteral("botaoSalvarTermos"))->isEnabled());
        QCOMPARE(painel.etapasDoResultado().size(), 2);
        painel.cancelarPesquisa();
        QVERIFY(painel.temRelatorio());
        emit painel.editorTermos()->barraEtapas()->removerEtapaSolicitado(0);
        painel.cancelarPesquisa(); // the rows of two steps would be under one
        QCOMPARE(painel.etapasAtivas().size(), 1);
        QVERIFY(painel.tabelasEncontradas().isEmpty() && !painel.temLinhasMarcadas());
    }

    void capturaTemasSemCorte() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath(QStringLiteral("visual_termos.sqlite"));
        criarBancoSql(
            dbPath,
            {QStringLiteral("CREATE TABLE pts (RTUNO INTEGER, PNTNO INTEGER, SUBNAM TEXT, PNTNAM TEXT)"),
             QStringLiteral("INSERT INTO pts VALUES "
                            "(50, 238, 'U9A', 'GENERADOR CGS'), "
                            "(50, 242, 'U9A', 'TURBINA CGI'), "
                            "(51, 104, 'U18A', 'DISJUNTOR 52-1')")});

        mdb2sql::CatalogoSqlite cat;
        QVERIFY(cat.abrir(dbPath));

        mdb2sql::tema::aplicar(*qApp, mdb2sql::tema::Modo::Claro);
        mdb2sql::PainelPesquisaAvancada painel;
        painel.resize(1180, 740);
        painel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&painel));
        painel.definirBancoAberto(true);
        connect(&painel, &mdb2sql::PainelPesquisaAvancada::etapasPesquisaSolicitada, &painel,
                [&](const QList<mdb2sql::EtapaPesquisaTermos>& etapas, const QString& restrita) {
                    painel.aplicarResultado(
                        mdb2sql::pesquisarEtapasTermos(cat, etapas, restrita), 4);
                });

        auto* btnNoRes = painel.findChild<QPushButton*>(QStringLiteral("botaoAlvoNoResultado"));
        auto* btnPesquisar = painel.findChild<QPushButton*>(QStringLiteral("botaoPesquisarTermos"));
        auto* contem = painel.findChild<QPushButton*>(QStringLiteral("botaoModoContem"));
        painel.editorTermos()->setPlainText(
            linhas({QStringLiteral("U9A"), QStringLiteral("U18A"), QStringLiteral("AUSENTE_01")}));
        btnPesquisar->click();
        btnNoRes->click();
        contem->click();
        painel.editorTermos()->setPlainText(
            linhas({QStringLiteral("generador"), QStringLiteral("AUSENTE_02")}));
        btnPesquisar->click();
        painel.modeloResultado()->setData(painel.modeloResultado()->index(0, 0), Qt::Checked,
                                          Qt::CheckStateRole);
        painel.editorTermos()->setPlainText(QStringLiteral("50"));
        QApplication::processEvents();

        for (QPushButton* btn : painel.findChildren<QPushButton*>()) {
            if (btn->isVisible()) {
                QVERIFY2(btn->width() >= btn->minimumSizeHint().width(),
                         qPrintable(btn->objectName()));
            }
        }

        const QString outDir = qEnvironmentVariable("MDB2SQL_CAPTURE_DIR");
        if (!outDir.isEmpty()) {
            QDir().mkpath(outDir);
            QVERIFY(painel.grab().save(QDir(outDir).filePath(QStringLiteral("cpp_claro.png"))));
        }

        mdb2sql::tema::aplicar(*qApp, mdb2sql::tema::Modo::Escuro);
        QApplication::processEvents();
        if (!outDir.isEmpty()) {
            QVERIFY(painel.grab().save(QDir(outDir).filePath(QStringLiteral("cpp_escuro.png"))));
        }
    }

    void iconePadraoCarregadoEIdenticoAoCompartilhado() {
        QIcon iconeApp(QStringLiteral(":/recursos/mdb2sql.ico"));
        if (iconeApp.availableSizes().isEmpty()) {
            iconeApp = QIcon(QStringLiteral(":/recursos/mdb2sql.png"));
        }
        QVERIFY2(!iconeApp.isNull(), "Icone padrao embutido nao pode ser nulo");
        QVERIFY2(!iconeApp.pixmap(32, 32).isNull(), "Pixmap 32x32 do icone padrao nao carregou");

        QFile arqLocal(QStringLiteral(MDB2SQL_SOURCE_DIR "/resources/mdb2sql.ico"));
        QVERIFY(arqLocal.open(QIODevice::ReadOnly));
        const QByteArray bytesLocal = arqLocal.readAll();
        QVERIFY(bytesLocal.size() > 6);
        const auto qtdImagens = static_cast<unsigned char>(bytesLocal.at(4)) |
                                (static_cast<unsigned char>(bytesLocal.at(5)) << 8);
        QCOMPARE(qtdImagens, 7u);

        QFile arqCompartilhado(
            QStringLiteral(MDB2SQL_SOURCE_DIR "/../python_pyqt6/src/resources/mdb2sql.ico"));
        if (arqCompartilhado.exists()) {
            QVERIFY(arqCompartilhado.open(QIODevice::ReadOnly));
            QCOMPARE(bytesLocal, arqCompartilhado.readAll());
        }
    }
};

QTEST_MAIN(PainelPesquisaAvancadaTests)
#include "PainelPesquisaAvancadaTests.moc"
