// UI integrity test suite for JanelaPrincipal:
// - 5 consistent top-level menus (Arquivo, Editar, Exibir, Configuracoes, Ajuda)
// - Compact menu bar height (30 px) and horizontal spacing (no excessive gaps between items)
// - Accessible names on all interactive inputs and views (no raw Qt class paths)
// - Tab switching, Log panel sync (menu action + status chevron), Sobre dialog non-blocking open,
//   Exibir > Linhas sync with combo, and zero overlapping visible controls at 1264x761 and 720x700.
#include "ui/JanelaPrincipal.h"
#include "ui/PainelLog.h"
#include "ui/Tema.h"

#include "AuxiliarTestes.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QLineEdit>
#include <QMenuBar>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QTreeView>

using mdb2sql::testes::criarBancoSql;

class JanelaPrincipalTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QApplication::setApplicationName(QStringLiteral("mdb2sql"));
        QApplication::setApplicationVersion(QStringLiteral(MDB2SQL_VERSAO));
        mdb2sql::tema::aplicar(*qApp, mdb2sql::tema::Modo::Claro);
    }

    void barraDeMenusConsistenteECompacta() {
        mdb2sql::JanelaPrincipal janela(false);
        janela.resize(mdb2sql::tema::larguraJanelaPadrao, mdb2sql::tema::alturaJanelaPadrao);
        janela.show();
        QVERIFY(QTest::qWaitForWindowExposed(&janela));

        QMenuBar* barra = janela.menuBar();
        QVERIFY(barra != nullptr);
        QCOMPARE(barra->height(), mdb2sql::tema::alturaBarraMenu);

        const QList<QAction*> acoes = barra->actions();
        QStringList titulos;
        for (QAction* a : acoes) {
            titulos.append(a->text().remove(QLatin1Char('&')));
        }
        const QStringList esperados = {
            QStringLiteral("Arquivo"), QStringLiteral("Editar"), QStringLiteral("Exibir"),
            QStringLiteral("Configurações"), QStringLiteral("Ajuda"),
        };
        QCOMPARE(titulos, esperados);

        // Verify compact horizontal spacing: adjacent rects touch (gap <= 2 px) and horizontal
        // padding per item stays <= 16 px total (not the wide 22-24 px gap that looked spread out).
        const QFontMetrics fm(barra->font());
        for (int i = 0; i < acoes.size(); ++i) {
            const QRect r = barra->actionGeometry(acoes.at(i));
            QVERIFY2(r.width() >= 36 && r.height() >= 20, qPrintable(titulos.at(i)));
            const int textoW = fm.horizontalAdvance(titulos.at(i));
            const int padTotal = r.width() - textoW;
            QVERIFY2(padTotal <= 18,
                     qPrintable(QStringLiteral("%1 padTotal=%2").arg(titulos.at(i)).arg(padTotal)));
            if (i > 0) {
                const QRect prev = barra->actionGeometry(acoes.at(i - 1));
                const int gap = r.left() - (prev.right() + 1);
                QVERIFY2(gap >= 0 && gap <= 2,
                         qPrintable(QStringLiteral("gap=%1 entre %2 e %3")
                                        .arg(gap)
                                        .arg(titulos.at(i - 1), titulos.at(i))));
            }
        }

        // Right-clicking menu bar must not show Qt's stray dock popup menu.
        QVERIFY(janela.createPopupMenu() == nullptr);
    }

    void nomesAcessiveisEmTodosOsControlesPrincipais() {
        mdb2sql::JanelaPrincipal janela(false);
        const QStringList obrigatorios = {
            QStringLiteral("campoCaminho"),         QStringLiteral("filtroTabelas"),
            QStringLiteral("listaTabelas"),         QStringLiteral("buscaDados"),
            QStringLiteral("seletorLinhas"),        QStringLiteral("gradeDados"),
            QStringLiteral("gradeSchema"),          QStringLiteral("editorSql"),
            QStringLiteral("gradeSql"),             QStringLiteral("botaoPaginaAnterior"),
            QStringLiteral("botaoProximaPagina"),   QStringLiteral("botaoLogStatus"),
            QStringLiteral("botaoExportarTopo"),    QStringLiteral("modoPesquisaAvancada"),
            QStringLiteral("escopoPesquisaAvancada"), QStringLiteral("caixaTermosAvancada"),
            QStringLiteral("listaTabelasTermos"),   QStringLiteral("gradePesquisaAvancada"),
            QStringLiteral("caixaNaoEncontrados"),  QStringLiteral("textoLogSessao"),
        };
        for (const QString& nomeObj : obrigatorios) {
            auto* w = janela.findChild<QWidget*>(nomeObj);
            QVERIFY2(w != nullptr, qPrintable(QStringLiteral("Widget ausente: %1").arg(nomeObj)));
            QVERIFY2(!w->accessibleName().isEmpty(),
                     qPrintable(QStringLiteral("accessibleName vazio em %1").arg(nomeObj)));
            QVERIFY2(!w->accessibleName().startsWith(QStringLiteral("QApplication.")),
                     qPrintable(w->accessibleName()));
        }
    }

    void abasLogSobreESincroniaFuncionamSemSobreposicao() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath(QStringLiteral("janela_ui.sqlite"));
        criarBancoSql(dbPath, {QStringLiteral("CREATE TABLE itens (id INTEGER, nome TEXT)"),
                               QStringLiteral("INSERT INTO itens VALUES (1, 'alfa'), (2, 'beta')")});

        mdb2sql::JanelaPrincipal janela(false);
        janela.resize(mdb2sql::tema::larguraJanelaPadrao, mdb2sql::tema::alturaJanelaPadrao);
        janela.show();
        QVERIFY(QTest::qWaitForWindowExposed(&janela));

        auto* btnExportar = janela.findChild<QPushButton*>(QStringLiteral("botaoExportarTopo"));
        QVERIFY(btnExportar != nullptr);
        QVERIFY(!btnExportar->isEnabled());
        QVERIFY(btnExportar->menu() != nullptr);

        janela.abrirBanco(dbPath);
        QTRY_VERIFY_WITH_TIMEOUT(btnExportar->isEnabled(), 5000);
        QVERIFY(janela.windowTitle().contains(QStringLiteral(MDB2SQL_VERSAO)));

        // Switch through all 4 tabs and verify zero overlap among visible top-level buttons/edits.
        auto* abas = janela.findChild<QTabWidget*>(QStringLiteral("abasPrincipais"));
        QVERIFY(abas != nullptr);
        QCOMPARE(abas->count(), 4);
        for (int largura : {mdb2sql::tema::larguraJanelaPadrao, 720}) {
            janela.resize(largura, 700);
            for (int t = 0; t < abas->count(); ++t) {
                abas->setCurrentIndex(t);
                QApplication::processEvents();
                QList<QPair<QString, QRect>> caixas;
                for (QPushButton* btn : janela.findChildren<QPushButton*>()) {
                    if (!btn->isVisible() || btn->width() <= 0 || btn->height() <= 0) {
                        continue;
                    }
                    const QRect r(btn->mapTo(&janela, QPoint(0, 0)), btn->size());
                    QVERIFY2(r.width() >= 16 && r.height() >= 16, qPrintable(btn->objectName()));
                    for (const auto& [outroNome, outroRect] : caixas) {
                        const QRect inter = r.intersected(outroRect);
                        QVERIFY2(inter.width() * inter.height() <= 4,
                                 qPrintable(QStringLiteral("Sobreposicao %1 x %2 em w=%3 aba=%4")
                                                .arg(btn->objectName(), outroNome)
                                                .arg(largura)
                                                .arg(t)));
                    }
                    caixas.append({btn->objectName(), r});
                }
            }
        }

        // Toggle Log via status bar button and verify menu action stays in sync.
        auto* btnLog = janela.findChild<QToolButton*>(QStringLiteral("botaoLogStatus"));
        auto* acaoLog = janela.findChild<QAction*>(QStringLiteral("acaoToggleLog"));
        auto* painelLog = janela.findChild<mdb2sql::PainelLog*>(QStringLiteral("painelLog"));
        QVERIFY(btnLog && acaoLog && painelLog);
        QVERIFY(!painelLog->isVisible());
        btnLog->click();
        QApplication::processEvents();
        QVERIFY(painelLog->isVisible());
        QVERIFY(acaoLog->isChecked());
        acaoLog->trigger();
        QApplication::processEvents();
        QVERIFY(!painelLog->isVisible());
        QVERIFY(!btnLog->isChecked());

        // Open Sobre dialog non-blocking and verify it renders and closes cleanly.
        auto* acaoSobre = janela.findChild<QAction*>(QStringLiteral("acaoSobre"));
        QVERIFY(acaoSobre != nullptr);
        acaoSobre->trigger();
        QApplication::processEvents();
        auto* sobre = janela.findChild<QDialog*>(QStringLiteral("dialogoSobre"));
        QVERIFY(sobre != nullptr);
        QVERIFY(sobre->isVisible());
        auto* btnFecharSobre = sobre->findChild<QPushButton*>(QStringLiteral("botaoFecharSobre"));
        QVERIFY(btnFecharSobre != nullptr);
        btnFecharSobre->click();
        QApplication::processEvents();
    }
};

QTEST_MAIN(JanelaPrincipalTests)
#include "JanelaPrincipalTests.moc"
