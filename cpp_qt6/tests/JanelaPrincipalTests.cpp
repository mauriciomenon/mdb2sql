// UI integrity test suite for JanelaPrincipal:
// - 5 consistent top-level menus (Arquivo, Editar, Exibir, Configuracoes, Ajuda)
// - Compact menu bar height (30 px) and horizontal spacing (no excessive gaps between items)
// - Accessible names on all interactive inputs and views (no raw Qt class paths)
// - Tab switching, Log panel sync (menu action + status chevron), Sobre dialog non-blocking open,
//   Exibir > Linhas sync with combo, and zero overlapping visible controls at 1264x761 and 720x700.
#include "dominio/Idioma.h"
#include "infra/CatalogoSqlite.h"
#include "modelos/ModeloPaginaTabela.h"
#include "ui/CaixaAndamento.h"
#include "ui/Colunas.h"
#include "ui/JanelaPrincipal.h"
#include "ui/PainelLog.h"
#include "ui/Preferencias.h"
#include "ui/Tema.h"

#include "AuxiliarTestes.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QHeaderView>
#include <QHelpEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScopeGuard>
#include <QScrollBar>
#include <QShortcut>
#include <QStandardItemModel>
#include <QTabBar>
#include <QTabWidget>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>
#include <QTextDocumentFragment>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QTreeView>

#include <algorithm>

using mdb2sql::testes::criarBancoDuck;
using mdb2sql::testes::criarBancoSql;

namespace {

    // A window with a small generated database already open on one of its tables.
    struct JanelaAberta {
        QTemporaryDir dir;
        QString caminho = dir.filePath(QStringLiteral("cena.sqlite"));
        mdb2sql::JanelaPrincipal janela;

        void abrir(const QString& tabela) {
            abrirCom({QStringLiteral("CREATE TABLE alfa (id INTEGER, nome TEXT)"),
                      QStringLiteral("CREATE TABLE \"Ação\" (id INTEGER)"),
                      QStringLiteral("CREATE TABLE zeta (id INTEGER, nome TEXT)"),
                      QStringLiteral("INSERT INTO zeta VALUES (1, 'ya'), (2, 'yb')")},
                     tabela);
        }
        void abrirCom(const QStringList& comandos, const QString& tabela) { // three tables
            caminho.endsWith(QStringLiteral(".duckdb")) ? criarBancoDuck(caminho, comandos.join(QStringLiteral("; ")))
                                                        : criarBancoSql(caminho, comandos);
            janela.show();
            janela.abrirBanco(caminho);
            QTRY_VERIFY(!trabalhando() && lista()->model()->rowCount() == 3);
            janela.findChild<QPushButton*>(QStringLiteral("botaoEscopoTabela"))->click(); // a new file goes back to all of them
            escolher(tabela);
        }
        void escolher(const QString& tabela) {
            for (int i = 0; i < 3; ++i) {
                const QModelIndex linha = lista()->model()->index(i, 0);
                if (linha.data().toString() == tabela) {
                    lista()->setCurrentIndex(linha);
                }
            }
            QTRY_VERIFY(rodape().startsWith(tabela));
        }
        [[nodiscard]] QTreeView* lista() const {
            return janela.findChild<QTreeView*>(QStringLiteral("listaTabelas"));
        }
        [[nodiscard]] QString rodape() const {
            return janela.findChild<QLabel*>(QStringLiteral("rodapeDados"))->text();
        }
        [[nodiscard]] QString primeiroNome() const {
            const auto* grade = janela.findChild<QTableView*>(QStringLiteral("gradeDados"));
            return grade->model()->index(0, 2).data().toString(); // after the marks and the id
        }
        template <class T>
        [[nodiscard]] T* achar(const char* nome) const {
            T* achado = janela.findChild<T*>(QLatin1StringView(nome));
            Q_ASSERT_X(achado, "achar", nome);
            return achado;
        }
        // Runs an item of the Export menu and saves where the dialog asks: in `destino`, a file or a folder.
        void exportar(const char* acao, const QString& destino) {
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
            QTimer responde;
            QObject::connect(&responde, &QTimer::timeout, &janela, [&destino] {
                if (auto* caixa = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
                    caixa->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->setText(destino);
                    QMetaObject::invokeMethod(caixa, "accept");
                }
            });
            responde.start(20);
            QVERIFY2(achar<QAction>(acao)->isEnabled(), acao);
            achar<QAction>(acao)->trigger();
            QTRY_VERIFY(!trabalhando());
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, false);
            const QString status = achar<QLabel>("mensagemStatus")->text();
            QVERIFY2(status.contains(QStringLiteral("exportada")) && status.contains(QFileInfo(destino).fileName()), qPrintable(status));
        }
        [[nodiscard]] bool trabalhando() const {
            return !janela.findChild<QToolButton*>(QStringLiteral("botaoCancelarTrabalho"))->isHidden();
        }
    };

    // With MDB2SQL_CAPTURE_DIR, a picture of the dialog in each theme.
    void fotografar(QDialog& aviso, const char* prefixo = "cpp_pergunta") {
        const QString pasta = qEnvironmentVariable("MDB2SQL_CAPTURE_DIR");
        if (pasta.isEmpty()) {
            return;
        }
        using mdb2sql::tema::Modo;
        for (const auto& [modo, nome] : {std::pair{Modo::Escuro, "%1_escuro.png"}, std::pair{Modo::Claro, "%1_claro.png"}}) {
            mdb2sql::tema::aplicar(*qApp, modo);
            QVERIFY(aviso.grab().save(QDir(pasta).filePath(QString::fromLatin1(nome).arg(QLatin1StringView(prefixo)))));
        }
    }

    // Enter without a button name, else a click on the button with that text.
    void responderPergunta(QDialog& aviso, const QString& botao) {
        if (botao.isEmpty()) {
            QTest::keyClick(&aviso, Qt::Key_Return);
            return;
        }
        for (QAbstractButton* b : aviso.findChildren<QAbstractButton*>()) {
            if (b->text() == botao) {
                b->click();
            }
        }
    }

} // namespace

class JanelaPrincipalTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QVERIFY(dirConfiguracoes_.isValid()); // never the settings of who runs the tests
        qputenv("MDB2SQL_SETTINGS", QFile::encodeName(dirConfiguracoes_.filePath(QStringLiteral("teste.ini"))));
        QApplication::setApplicationName(QStringLiteral("mdb2sql"));
        QApplication::setApplicationVersion(QStringLiteral(MDB2SQL_VERSAO));
        mdb2sql::tema::aplicar(*qApp, mdb2sql::tema::Modo::Claro);
    }

    void barraDeMenusConsistenteECompacta() {
        mdb2sql::JanelaPrincipal janela;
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

    // The language changes with a table open: fixed texts, texts made from the state and the numbers.
    void trocaDeIdiomaRefazATelaAberta() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        QTRY_VERIFY(cena.janela.findChild<QTableView*>(QStringLiteral("gradeSchema"))->model()->rowCount() == 2);
        const auto texto = [&cena](const char* nome) { return cena.janela.findChild<QWidget*>(QLatin1StringView(nome)); };
        const QString rodapeAntes = cena.rodape();
        QVERIFY(rodapeAntes.contains(QStringLiteral("linha")));
        mdb2sql::Idioma::instancia().definir(mdb2sql::Lingua::En);
        const auto volta = qScopeGuard([] { mdb2sql::Idioma::instancia().definir(mdb2sql::Lingua::PtBr); });
        QCOMPARE(cena.janela.findChild<QTabWidget*>()->tabText(0), QStringLiteral("Data"));
        QCOMPARE(cena.janela.menuBar()->actions().first()->text(), QStringLiteral("&File"));
        QVERIFY2(cena.rodape().contains(QStringLiteral("row")), qPrintable(cena.rodape()));
        QCOMPARE(texto("gradeSql")->accessibleName(), QStringLiteral("SQL result"));
        QCOMPARE(cena.janela.findChild<QTableView*>(QStringLiteral("gradeSchema"))->model()->headerData(0, Qt::Horizontal).toString(),
                 QStringLiteral("Column"));
        QCOMPARE(cena.janela.findChild<QTreeView*>(QStringLiteral("listaTabelas"))->model()->headerData(1, Qt::Horizontal).toString(),
                 QStringLiteral("Rows"));
        QVERIFY(cena.janela.findChild<QLabel*>(QStringLiteral("resumoPesquisaAvancada"))->text().startsWith(QStringLiteral("Found")));
        mdb2sql::Idioma::instancia().definir(mdb2sql::Lingua::PtBr);
        QCOMPARE(cena.rodape(), rodapeAntes);
    }

    // Hidden columns: by name, kept with other rows of the same table, gone with another table; one always stays.
    void colunasOcultasSeguemATabela() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        const auto* grade = cena.janela.findChild<QTableView*>(QStringLiteral("gradeDados"));
        const auto* aviso = cena.janela.findChild<QLabel*>(QStringLiteral("rotuloOcultas"));
        const auto oculta = [grade](const QString& nome) {
            for (int c = 0; c < grade->model()->columnCount(); ++c) {
                if (grade->model()->headerData(c, Qt::Horizontal).toString() == nome) {
                    return grade->isColumnHidden(c);
                }
            }
            return true;
        };
        cena.janela.findChild<QPushButton*>(QStringLiteral("botaoColunas"))->click();
        auto* caixa = cena.janela.findChild<QDialog*>(QStringLiteral("caixaColunas"));
        QVERIFY(caixa);
        QCOMPARE(caixa->windowTitle(), QStringLiteral("Colunas de zeta"));
        auto* lista = caixa->findChild<QListWidget*>(QStringLiteral("listaColunas"));
        lista->item(0)->setCheckState(Qt::Unchecked);
        QVERIFY(oculta(QStringLiteral("id")) && !oculta(QStringLiteral("nome")));
        QCOMPARE(aviso->text(), QStringLiteral("1 coluna oculta"));
        lista->item(1)->setCheckState(Qt::Unchecked); // the last one comes back
        QCOMPARE(lista->item(1)->checkState(), Qt::Checked);
        QCOMPARE(caixa->findChild<QLabel*>(QStringLiteral("contagemColunas"))->text(), QStringLiteral("1 de 2 visíveis"));
        fotografar(*caixa, "cpp_colunas");
        caixa->close();
        cena.janela.findChild<QLineEdit*>(QStringLiteral("buscaDados"))->setText(QStringLiteral("yb"));
        QTRY_COMPARE(cena.rodape(), QStringLiteral("zeta: linha 1 de 1 encontrada"));
        QVERIFY(oculta(QStringLiteral("id")));
        cena.achar<QAction>("acaoReabrir")->trigger(); // F5: the same table, the same columns
        QTRY_VERIFY(!cena.trabalhando());
        QTRY_COMPARE(cena.rodape(), QStringLiteral("zeta: linha 1 de 1 encontrada"));
        QVERIFY(oculta(QStringLiteral("id")));
        cena.janela.findChild<QLineEdit*>(QStringLiteral("buscaDados"))->clear();
        cena.escolher(QStringLiteral("alfa"));
        cena.escolher(QStringLiteral("zeta"));
        QVERIFY(!oculta(QStringLiteral("id")) && aviso->isHidden());
    }

    // The same table read again: a hidden column keeps the width it had, and the grid is never left with no column.
    void colunaOcultaGuardaALargura() {
        QTableView grade;
        mdb2sql::ModeloPaginaTabela modelo;
        grade.setModel(&modelo);
        auto* colunas = new mdb2sql::ColunasDaGrade(&grade, [] { return QString(); }, 0);
        const auto carregar = [&modelo, colunas](const QStringList& nomes) {
            mdb2sql::PaginaDados pagina;
            pagina.colunas = nomes;
            pagina.ehNumerica = QList<bool>(nomes.size(), false);
            colunas->trocarLinhas(true, [&] { modelo.definirPagina(pagina); });
        };
        carregar({QStringLiteral("a"), QStringLiteral("b")});
        grade.setColumnWidth(0, 137);
        colunas->ocultar({QStringLiteral("a")});
        carregar({QStringLiteral("a"), QStringLiteral("b")});
        QVERIFY(grade.isColumnHidden(0));
        colunas->ocultar({});
        QCOMPARE(grade.columnWidth(0), 137);
        colunas->ocultar({QStringLiteral("a")});
        carregar({QStringLiteral("a")}); // b is gone from the file
        QVERIFY(!grade.isColumnHidden(0) && colunas->ocultas().isEmpty());
    }

    // The list of tables is in alphabetical order whatever the case, as in the other versions.
    void tabelasEmOrdemSemDiferenciarMaiusculas() {
        JanelaAberta cena;
        cena.abrirCom({QStringLiteral("CREATE TABLE Gama (id INTEGER)"), QStringLiteral("CREATE TABLE beta (id INTEGER)"),
                       QStringLiteral("CREATE TABLE Alfa (id INTEGER)")},
                      QStringLiteral("beta"));
        QStringList nomes;
        for (int i = 0; i < 3; ++i) {
            nomes.append(cena.lista()->model()->index(i, 0).data().toString());
        }
        QCOMPARE(nomes, (QStringList{QStringLiteral("Alfa"), QStringLiteral("beta"), QStringLiteral("Gama")}));
    }

    // A favorite goes first with its star, whatever the order, and the open table does not change.
    void favoritaFicaNoTopo() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        cena.janela.findChild<QAction*>(QStringLiteral("acaoFavoritar"))->trigger();
        QCOMPARE(cena.lista()->model()->index(0, 0).data().toString(), QStringLiteral("\u2605 zeta"));
        cena.lista()->sortByColumn(0, Qt::DescendingOrder);
        QCOMPARE(cena.lista()->model()->index(0, 0).data().toString(), QStringLiteral("\u2605 zeta"));
        QCOMPARE(cena.lista()->currentIndex().row(), 0);
        QVERIFY(cena.rodape().startsWith(QStringLiteral("zeta")));
        cena.janela.findChild<QAction*>(QStringLiteral("acaoReabrir"))->trigger();
        QTRY_VERIFY(!cena.trabalhando());
        QCOMPARE(cena.lista()->model()->index(0, 0).data().toString(), QStringLiteral("\u2605 zeta"));
        cena.janela.findChild<QAction*>(QStringLiteral("acaoFavoritar"))->trigger();
        QCOMPARE(cena.lista()->model()->index(0, 0).data().toString(), QStringLiteral("zeta"));
    }

    // Each choice of the menu works at once, is stored, and the next window opens with it.
    void escolhasDoMenuFicamGuardadas() {
        const auto volta = qScopeGuard([] {
            mdb2sql::gravarPreferencias({});
            mdb2sql::gravarPreferenciasPesquisa({});
            mdb2sql::Idioma::instancia().definir(mdb2sql::Lingua::PtBr);
        });
        QCOMPARE(mdb2sql::lerPreferencias(), mdb2sql::PreferenciasGerais{});
        {
            JanelaAberta cena;
            cena.abrir(QStringLiteral("zeta"));
            const auto acao = [&cena](const char* nome) {
                auto* achada = cena.janela.findChild<QAction*>(QLatin1StringView(nome));
                Q_ASSERT_X(achada, "acao", nome);
                return achada;
            };
            acao("acaoTema_2")->trigger();
            acao("acaoEscopoPadrao_1")->trigger();
            acao("acaoComparacaoPadrao_1")->trigger();
            acao("acaoExibirNulo")->trigger();
            acao("acaoIdioma_2")->trigger();
            QCOMPARE(cena.janela.menuBar()->actions().first()->text(), QStringLiteral("&Archivo"));
            QVERIFY(cena.janela.findChild<QPushButton*>(QStringLiteral("botaoModoContem"))->isChecked());
        }
        const mdb2sql::PreferenciasGerais lidas = mdb2sql::lerPreferencias();
        QCOMPARE(lidas.modo, mdb2sql::tema::Modo::Escuro);
        QCOMPARE(lidas.lingua, mdb2sql::Lingua::Es);
        QVERIFY(lidas.soTabelaAtual && lidas.exibirNulo);
        QCOMPARE(lidas.linhas, 100);
        const mdb2sql::JanelaPrincipal outra;
        QVERIFY(outra.findChild<QAction*>(QStringLiteral("acaoTema_2"))->isChecked());
        QVERIFY(outra.findChild<QPushButton*>(QStringLiteral("botaoModoContem"))->isChecked());
    }

    // The box changes everything on OK and nothing on Cancel.
    void caixaDePreferenciasGravaSoNoOk() {
        const auto volta = qScopeGuard([] {
            mdb2sql::gravarPreferencias({});
            mdb2sql::gravarPreferenciasPesquisa({});
        });
        mdb2sql::JanelaPrincipal janela;
        janela.show();
        for (const bool aceitar : {false, true}) {
            QTimer::singleShot(0, &janela, [aceitar] {
                auto* caixa = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(caixa && caixa->objectName() == QStringLiteral("preferencias"));
                auto* linhas = caixa->findChild<QComboBox*>(QStringLiteral("linhasPadrao"));
                linhas->setCurrentIndex(linhas->findData(500));
                fotografar(*caixa, "cpp_preferencias");
                aceitar ? caixa->accept() : caixa->reject();
            });
            janela.findChild<QAction*>(QStringLiteral("acaoPreferencias"))->trigger();
            QCOMPARE(mdb2sql::lerPreferencias().linhas, aceitar ? 500 : 100);
            QCOMPARE(janela.findChild<QComboBox*>(QStringLiteral("seletorLinhas"))->currentData().toInt(), aceitar ? 500 : 100);
        }
        mdb2sql::JanelaPrincipal escura(mdb2sql::tema::Modo::Escuro); // --escuro: only of this run, also after OK
        escura.show();
        QTimer::singleShot(0, &escura, [] { qobject_cast<QDialog*>(QApplication::activeModalWidget())->accept(); });
        escura.findChild<QAction*>(QStringLiteral("acaoPreferencias"))->trigger();
        QCOMPARE(mdb2sql::lerPreferencias().modo, mdb2sql::tema::Modo::Sistema);
    }

    // Fit to window: a page has the rows that fit; a higher grid gets more; the next page starts after the last row.
    void linhasAjustadasAJanela() {
        JanelaAberta cena;
        QStringList comandos = {QStringLiteral("CREATE TABLE longa (id INTEGER, nome TEXT)"),
                                QStringLiteral("CREATE TABLE a1 (id INTEGER)"), QStringLiteral("CREATE TABLE a2 (id INTEGER)"),
                                QStringLiteral("WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < 300) "
                                               "INSERT INTO longa SELECT i, NULL FROM n")};
        cena.abrirCom(comandos, QStringLiteral("longa"));
        auto* linhas = cena.janela.findChild<QComboBox*>(QStringLiteral("seletorLinhas"));
        const auto* grade = cena.janela.findChild<QTableView*>(QStringLiteral("gradeDados"));
        const auto cabem = [grade] { return grade->viewport()->height() / grade->verticalHeader()->defaultSectionSize(); };
        linhas->setCurrentIndex(linhas->findData(mdb2sql::kLinhasAjustadas));
        QTRY_COMPARE(grade->model()->rowCount(), cabem());
        const int antes = grade->model()->rowCount();
        cena.janela.resize(cena.janela.width(), cena.janela.height() + 200);
        QTRY_VERIFY(grade->model()->rowCount() > antes);
        QCOMPARE(grade->model()->rowCount(), cabem());
        cena.janela.findChild<QPushButton*>(QStringLiteral("botaoProximaPagina"))->click();
        QTRY_COMPARE(grade->model()->index(0, 1).data().toInt(), cabem() + 1);
        // Show NULL: only what the cell shows.
        QCOMPARE(grade->model()->index(0, 2).data().toString(), QString());
        cena.janela.findChild<QAction*>(QStringLiteral("acaoExibirNulo"))->trigger();
        QCOMPARE(grade->model()->index(0, 2).data().toString(), QStringLiteral("NULL"));
        mdb2sql::gravarPreferencias({});
    }

    // All tables: a list "table (rows)" in the place of the grid; one opens with the same search and the arrow goes back.
    void buscaEmTodasAsTabelas() {
        JanelaAberta cena;
        cena.abrirCom({QStringLiteral("CREATE TABLE alfa (id INTEGER, nome TEXT)"),
                       QStringLiteral("CREATE TABLE \"Ação\" (id INTEGER)"),
                       QStringLiteral("CREATE TABLE zeta (id INTEGER, nome TEXT)"),
                       QStringLiteral("INSERT INTO alfa VALUES (1, 'Casa azul'), (2, 'casa'), (3, 'rua')"),
                       QStringLiteral("INSERT INTO zeta VALUES (1, 'CASA')")},
                      QStringLiteral("zeta"));
        auto* busca = cena.achar<QLineEdit>("buscaDados");
        const auto* lista = cena.achar<QListWidget>("listaAchadas");
        const auto* voltar = cena.achar<QAction>("voltarParaLista");
        const auto* exportar = cena.achar<QAction>("acaoExportarBusca");
        const QString achadas = QStringLiteral("2 tabelas com linhas que contêm \"casa\"");
        QCOMPARE(busca->placeholderText(), QStringLiteral("Pesquisar na tabela atual zeta"));
        cena.achar<QAction>("acaoEscopoTodas")->trigger();
        QVERIFY(cena.achar<QPushButton>("botaoEscopoTodas")->isChecked());
        QCOMPARE(busca->placeholderText(), QStringLiteral("Pesquisar em todas as tabelas"));
        QVERIFY(!exportar->isEnabled());
        busca->setText(QStringLiteral("casa"));
        QTest::keyClick(busca, Qt::Key_Return); // at once
        QTRY_COMPARE(cena.rodape(), achadas);
        QVERIFY(lista->isVisible() && exportar->isEnabled());
        QVERIFY(!cena.achar<QPushButton>("botaoProximaPagina")->isEnabled());
        QStringList itens;
        for (int i = 0; i < lista->count(); ++i) {
            itens.append(lista->item(i)->text());
        }
        QCOMPARE(itens, (QStringList{QStringLiteral("alfa (2)"), QStringLiteral("zeta (1)")}));
        const QString planilha = cena.dir.filePath(QStringLiteral("busca.xlsx"));
        cena.exportar("acaoExportarBusca", planilha);
        QVERIFY(QFileInfo(planilha).size() > 0);

        emit cena.achar<QListWidget>("listaAchadas")->itemClicked(lista->item(0));
        QTRY_COMPARE(cena.rodape(), QStringLiteral("alfa: linhas 1 a 2 de 2 encontradas"));
        QVERIFY(voltar->isVisible() && !lista->isVisible() && cena.achar<QPushButton>("botaoEscopoTabela")->isChecked());
        QCOMPARE(cena.lista()->currentIndex().data().toString(), QStringLiteral("alfa"));
        cena.achar<QAction>("voltarParaLista")->trigger();
        QTRY_COMPARE(cena.rodape(), achadas);
        QVERIFY(!voltar->isVisible());
        auto* grade = cena.achar<QTableView>("gradeDados"); // behind the list: its row is not on the screen
        grade->setCurrentIndex(grade->model()->index(0, 1));
        cena.achar<QAction>("acaoMarcar")->trigger();
        QCOMPARE(grade->model()->index(0, 0).data(Qt::CheckStateRole).toInt(), static_cast<int>(Qt::Unchecked));
        cena.achar<QAction>("acaoReabrir")->trigger(); // F5 with the list on the screen
        QTRY_VERIFY(!cena.trabalhando());
        QTRY_COMPARE(cena.rodape(), achadas);
        // An open that fails while the list and an SQL are being made: both are made again.
        cena.achar<QPlainTextEdit>("editorSql")->setPlainText(QStringLiteral("SELECT 1 AS um"));
        cena.achar<QPushButton>("botaoExecutarSql")->click();
        QTest::keyClick(busca, Qt::Key_Return);
        cena.janela.abrirBanco(cena.dir.filePath(QStringLiteral("nao existe.sqlite")));
        QVERIFY(!cena.achar<QPushButton>("botaoExecutarSql")->isEnabled()); // it would run on the other file
        QTRY_COMPARE(cena.rodape(), achadas);
        QTRY_COMPARE(cena.achar<QTableView>("gradeSql")->model()->rowCount(), 1);
        QVERIFY(cena.achar<QPushButton>("botaoExecutarSql")->isEnabled());
        busca->clear();
        QTRY_COMPARE(cena.rodape(), QStringLiteral("alfa: linhas 1 a 3 de 3"));
        QVERIFY(!lista->isVisible());
    }

    // Space marks the row, that stays on top of every page of its table until F5; "Only marked" and their export.
    void linhasMarcadasDaAbaDados() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        auto* grade = cena.achar<QTableView>("gradeDados");
        auto* so = cena.achar<QCheckBox>("caixaSoMarcadas");
        auto* busca = cena.achar<QLineEdit>("buscaDados");
        QVERIFY(so->isHidden() && !cena.achar<QAction>("acaoSoMarcadas")->isEnabled());
        grade->setFocus();
        grade->setCurrentIndex(grade->model()->index(1, 2));
        cena.janela.activateWindow();
        QTest::keyClick(grade, Qt::Key_Space);
        QCOMPARE(cena.rodape(), QStringLiteral("zeta: linhas 1 a 2 de 2, 1 marcada"));
        QCOMPARE(cena.primeiroNome(), QStringLiteral("ya")); // nothing jumps
        QVERIFY(!so->isHidden());
        busca->setText(QStringLiteral("ya"));
        QTRY_COMPARE(cena.rodape(), QStringLiteral("zeta: linha 1 de 1 encontrada, 1 marcada"));
        QCOMPARE(cena.primeiroNome(), QStringLiteral("yb"));
        QCOMPARE(grade->model()->rowCount(), 2);
        so->setChecked(true);
        QTRY_COMPARE(cena.rodape(), QStringLiteral("zeta: linha 1 de 1, 1 marcada"));
        QVERIFY(cena.achar<QAction>("acaoSoMarcadas")->isChecked());
        const QString csv = cena.dir.filePath(QStringLiteral("marcadas.csv"));
        cena.exportar("acaoExportarMarcadas_csv", csv);
        QCOMPARE(mdb2sql::testes::lerArquivo(csv), QByteArray("\xEF\xBB\xBFid,nome\r\n2,yb\r\n"));

        cena.escolher(QStringLiteral("alfa"));
        QVERIFY(so->isHidden() && !so->isChecked());
        cena.escolher(QStringLiteral("zeta"));
        QTRY_COMPARE(cena.rodape(), QStringLiteral("zeta: linha 1 de 1 encontrada, 1 marcada"));
        busca->clear();
        QTRY_COMPARE(cena.rodape(), QStringLiteral("zeta: linhas 1 a 2 de 2, 1 marcada"));
        cena.achar<QAction>("acaoDesmarcarTodas")->trigger();
        QCOMPARE(cena.rodape(), QStringLiteral("zeta: linhas 1 a 2 de 2"));
        cena.achar<QAction>("acaoMarcar")->trigger();
        cena.achar<QAction>("acaoReabrir")->trigger();
        QTRY_VERIFY(!cena.trabalhando());
        QTRY_COMPARE(cena.rodape(), QStringLiteral("zeta: linhas 1 a 2 de 2"));
    }

    // With the Log hidden, an error stays in the status bar, counted, until the Log opens; the next query that works
    // takes its own error away. The next language says the file that is open.
    void erroNaoLidoFicaNaBarraDeStatus() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        const auto* status = cena.achar<QLabel>("mensagemStatus");
        const auto* contador = cena.achar<QLabel>("rotuloNaoLidos");
        const QString aberto = QStringLiteral("Aberto: cena.sqlite (3 tabelas)");
        QCOMPARE(status->text(), aberto);
        QVERIFY(contador->isHidden());
        auto* editor = cena.achar<QPlainTextEdit>("editorSql");
        const auto rodar = [&cena, editor](const char* sql) {
            editor->setPlainText(QLatin1StringView(sql));
            cena.achar<QPushButton>("botaoExecutarSql")->click();
        };
        rodar("SELECT nada FROM zeta");
        QTRY_VERIFY(status->text().contains(QStringLiteral("nada")));
        QCOMPARE(status->property("alerta").toString(), QStringLiteral("erro"));
        QCOMPARE(contador->text(), QStringLiteral("(1)"));
        rodar("SELECT 1");
        QTRY_COMPARE(status->text(), aberto);
        QVERIFY(contador->isHidden() && status->property("alerta").toString().isEmpty());
        rodar("SELECT nada FROM zeta");
        QTRY_VERIFY(!contador->isHidden());
        cena.achar<QAction>("acaoToggleLog")->trigger();
        QVERIFY(contador->isHidden());
        mdb2sql::Idioma::instancia().definir(mdb2sql::Lingua::En);
        const auto volta = qScopeGuard([] { mdb2sql::Idioma::instancia().definir(mdb2sql::Lingua::PtBr); });
        QVERIFY2(status->text().contains(QStringLiteral("cena.sqlite")), qPrintable(status->text()));
    }

    // An Access file saved as SQLite opens the saved one the next time, until one of the two changes.
    void accessSalvoAbreSemConverter() {
        const auto volta = qScopeGuard([] { mdb2sql::gravarPreferencias({}); });
        QTemporaryDir dir;
        const QString access = dir.filePath(QStringLiteral("a.mdb"));
        const QString salvo = dir.filePath(QStringLiteral("a.sqlite"));
        const auto escrever = [](const QString& caminho, const QByteArray& texto) {
            QFile arquivo(caminho);
            QVERIFY(arquivo.open(QIODevice::WriteOnly) && arquivo.write(texto) == texto.size());
        };
        escrever(access, "um");
        criarBancoSql(salvo, {QStringLiteral("CREATE TABLE guardada (id INTEGER)")});
        QCOMPARE(mdb2sql::conversaoSalva(access), QString());
        mdb2sql::lembrarConversao(access, mdb2sql::versaoDoArquivo(access), salvo);
        QCOMPARE(mdb2sql::conversaoSalva(access), salvo);
        mdb2sql::JanelaPrincipal janela;
        janela.show();
        janela.abrirBanco(access);
        const auto* lista = janela.findChild<QTreeView*>(QStringLiteral("listaTabelas"));
        QTRY_COMPARE(lista->model()->rowCount(), 1);
        QCOMPARE(lista->model()->index(0, 0).data().toString(), QStringLiteral("guardada"));
        QCOMPARE(janela.findChild<QLineEdit*>(QStringLiteral("campoCaminho"))->text(), QDir::toNativeSeparators(access));
        QVERIFY(janela.findChild<QPlainTextEdit*>(QStringLiteral("textoLogSessao"))->toPlainText().contains(QStringLiteral("a.mdb: aberto o SQLite salvo dele")));
        escrever(access, "outro");
        QCOMPARE(mdb2sql::conversaoSalva(access), QString());
        escrever(access, "um");
        mdb2sql::lembrarConversao(access, mdb2sql::versaoDoArquivo(access), salvo);
        janela.findChild<QAction*>(QStringLiteral("acaoFechar"))->trigger();
        QTRY_VERIFY(QFile::remove(salvo) || !QFile::exists(salvo)); // closed: nothing holds it
        QCOMPARE(mdb2sql::conversaoSalva(access), QString());
    }

    // Edit > Filter by this value, with the cell of the grid.
    void filtroPeloValorDaCelula() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        auto* grade = cena.achar<QTableView>("gradeDados");
        grade->setCurrentIndex(grade->model()->index(0, 0)); // the marks are not a value
        cena.achar<QAction>("acaoFiltrarValor")->trigger();
        QCOMPARE(cena.rodape(), QStringLiteral("zeta: linhas 1 a 2 de 2"));
        grade->setCurrentIndex(grade->model()->index(1, 2));
        cena.achar<QAction>("acaoFiltrarValor")->trigger();
        QTRY_COMPARE(cena.rodape(), QStringLiteral("zeta: linha 1 de 1 encontrada"));
        QCOMPARE(cena.primeiroNome(), QStringLiteral("yb"));
        QVERIFY(cena.achar<QWidget>("barraFiltros")->isVisible());
    }

    // The copies of a grid, each with its words in the status bar; Esc in the progress box cancels the work.
    void copiasEAndamento() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        auto* grade = cena.achar<QTableView>("gradeDados");
        grade->setCurrentIndex(grade->model()->index(1, 2));
        cena.achar<QAction>("acaoCopiarCelula")->trigger();
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("yb"));
        QCOMPARE(cena.achar<QLabel>("mensagemStatus")->text(), QStringLiteral("Valor copiado"));
        for (QAction* acao : cena.janela.findChildren<QAction*>()) {
            if (acao->text() == mdb2sql::t("action.copy_row_header")) {
                acao->trigger();
            }
        }
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("id\tnome\n2\tyb"));
        QCOMPARE(cena.achar<QLabel>("mensagemStatus")->text(), QStringLiteral("Linha com cabeçalho copiada"));

        int cancelados = 0;
        mdb2sql::CaixaAndamento caixa(&cena.janela, QStringLiteral("Exportar"), QStringLiteral("t"), [&cancelados] { ++cancelados; });
        caixa.show();
        QTest::keyClick(&caixa, Qt::Key_Escape);
        QCOMPARE(cancelados, 1);
    }

    // The schemas and the report of the Advanced Search, each to a file; the report also to a folder.
    void exportaSchemasERelatorio() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        QTRY_VERIFY(cena.achar<QTableView>("gradeSchema")->model()->rowCount() == 2);
        const auto lido = [&cena](const char* nome) { return mdb2sql::testes::lerArquivo(cena.dir.filePath(QLatin1StringView(nome))); };
        cena.exportar("acaoExportarSchemaTabela_csv", cena.dir.filePath(QStringLiteral("tabela.csv")));
        QCOMPARE(lido("tabela.csv"), QByteArray("\xEF\xBB\xBF" "Coluna,Tipo,Aceita nulo\r\nid,INTEGER,Sim\r\nnome,TEXT,Sim\r\n"));
        cena.exportar("acaoExportarSchemaBanco_csv", cena.dir.filePath(QStringLiteral("banco.csv")));
        QVERIFY2(lido("banco.csv").contains("zeta,nome,TEXT,Sim\r\n") && lido("banco.csv").contains("alfa,id,INTEGER,Sim\r\n"),
                 lido("banco.csv").constData());

        // The whole file, as in Save, but only a copy.
        for (const char* formato : {"xlsx", "sqlite", "duckdb"}) {
            cena.exportar(qPrintable(QStringLiteral("acaoExportarBanco_%1").arg(QLatin1StringView(formato))),
                          cena.dir.filePath(QStringLiteral("inteiro.") + QLatin1StringView(formato)));
            QVERIFY2(cena.achar<QLabel>("mensagemStatus")->text().startsWith(QStringLiteral("3 tabelas")), formato);
        }
        mdb2sql::CatalogoSqlite inteiro;
        QVERIFY(inteiro.abrir(cena.dir.filePath(QStringLiteral("inteiro.sqlite"))));
        QCOMPARE(inteiro.listarEntradas()->size(), 3);

        cena.achar<QPlainTextEdit>("caixaTermosAvancada")->setPlainText(QStringLiteral("yb"));
        cena.achar<QAction>("acaoExecutarTermos")->trigger();
        QTRY_VERIFY(cena.achar<QPushButton>("botaoSalvarTermos")->isEnabled());
        QVERIFY2(cena.achar<QLabel>("resumoPesquisaAvancada")->text().endsWith(QStringLiteral("(Exato)")),
                 qPrintable(cena.achar<QLabel>("resumoPesquisaAvancada")->text()));
        QCOMPARE(cena.achar<QPushButton>("botaoExportarTermosCsv")->menu()->actions().size(), 4);
        const QString relatorio = cena.dir.filePath(QStringLiteral("relatorio.sqlite"));
        cena.exportar("acaoExportarTermos_sqlite", relatorio);
        mdb2sql::CatalogoSqlite lidoDeVolta;
        QVERIFY(lidoDeVolta.abrir(relatorio));
        QCOMPARE(lidoDeVolta.executarSqlSomenteLeitura(QStringLiteral("SELECT nome FROM zeta"), 5)->linhas.size(), 1);
        QTemporaryDir pasta;
        cena.exportar("acaoExportarTermos_csv", pasta.path());
        QCOMPARE(mdb2sql::testes::lerArquivo(pasta.filePath(QStringLiteral("zeta.csv"))), QByteArray("\xEF\xBB\xBFid,nome\r\n2,yb\r\n"));
    }

    // Schema: the place of each column in the primary key, only in a table that has one; out of it, empty also with Show NULL.
    void schemaComChavePrimaria() {
        JanelaAberta cena;
        cena.abrirCom({QStringLiteral("CREATE TABLE a (x INTEGER, y TEXT, z TEXT, PRIMARY KEY (y, x))"), QStringLiteral("CREATE TABLE b (x INTEGER)"),
                       QStringLiteral("CREATE TABLE c (x INTEGER)")},
                      QStringLiteral("a"));
        auto* schema = cena.achar<QTableView>("gradeSchema")->model();
        QTRY_COMPARE(schema->columnCount(), 4);
        cena.janela.findChild<QAction*>(QStringLiteral("acaoExibirNulo"))->trigger();
        QCOMPARE(schema->headerData(3, Qt::Horizontal).toString(), QStringLiteral("Chave primária"));
        QCOMPARE((QStringList{schema->index(0, 3).data().toString(), schema->index(1, 3).data().toString(), schema->index(2, 3).data().toString()}),
                 (QStringList{QStringLiteral("2"), QStringLiteral("1"), QString()}));
        cena.escolher(QStringLiteral("b"));
        QTRY_COMPARE(schema->columnCount(), 3);
        mdb2sql::gravarPreferencias({});
    }

    // Templates: an empty box gets the query, one with text gets it after it; of two queries, the result of the last one.
    void modelosDoSql() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        QTRY_VERIFY(cena.achar<QTableView>("gradeSchema")->model()->rowCount() == 2);
        QMenu* menu = cena.achar<QPushButton>("botaoModelos")->menu();
        auto* editor = cena.achar<QPlainTextEdit>("editorSql");
        const auto usar = [menu](int qual) {
            emit menu->aboutToShow();
            menu->actions().at(qual)->trigger();
        };
        usar(0);
        QCOMPARE(menu->actions().size(), 7);
        QCOMPARE(editor->toPlainText(), QStringLiteral("SELECT * FROM \"zeta\" LIMIT 100;"));
        editor->setPlainText(QStringLiteral("SELECT 1 -- um\n "));
        usar(5);
        QCOMPARE(editor->toPlainText(),
                 QStringLiteral("SELECT 1 -- um\n;\n\nSELECT DISTINCT \"id\" FROM \"zeta\" ORDER BY \"id\" LIMIT 100;"));
        cena.achar<QPushButton>("botaoExecutarSql")->click();
        const auto* resultado = cena.achar<QTableView>("gradeSql")->model();
        QTRY_COMPARE(resultado->rowCount(), 2);
        editor->setPlainText(QStringLiteral("DROP TABLE zeta; SELECT 1"));
        cena.achar<QPushButton>("botaoExecutarSql")->click();
        QCOMPARE(resultado->rowCount(), 0); // refused, though the last one only reads
        QVERIFY(cena.achar<QLabel>("mensagemStatus")->text().contains(QStringLiteral("somente leitura")));
    }

    void nomesAcessiveisEmTodosOsControlesPrincipais() {
        mdb2sql::JanelaPrincipal janela;
        const QList<QPair<QString, QString>> esperados = {
            {QStringLiteral("campoCaminho"), QStringLiteral("Caminho do banco")},
            {QStringLiteral("filtroTabelas"), QStringLiteral("Filtrar 0 tabelas")},
            {QStringLiteral("listaTabelas"), QStringLiteral("Tabelas")},
            {QStringLiteral("buscaDados"), QStringLiteral("Pesquisar na tabela atual")},
            {QStringLiteral("seletorLinhas"), QStringLiteral("Linhas a carregar")},
            {QStringLiteral("gradeDados"), QStringLiteral("Dados da tabela")},
            {QStringLiteral("gradeSchema"), QStringLiteral("Schema da tabela")},
            {QStringLiteral("editorSql"), QStringLiteral("Editor de consulta SQL")},
            {QStringLiteral("gradeSql"), QStringLiteral("Resultado SQL")},
            {QStringLiteral("botaoPaginaAnterior"), QStringLiteral("Página anterior")},
            {QStringLiteral("botaoProximaPagina"), QStringLiteral("Próxima página")},
            {QStringLiteral("botaoLogStatus"), QStringLiteral("Mostrar ou ocultar o log")},
            {QStringLiteral("botaoExportarTopo"), QStringLiteral("Exportar dados")},
            {QStringLiteral("modoPesquisaAvancada"), QStringLiteral("Comparação dos termos")},
            {QStringLiteral("botaoAjudaTermos"), QStringLiteral("Como a pesquisa compara")},
            {QStringLiteral("caixaTermosAvancada"), QStringLiteral("Termos para pesquisa")},
            {QStringLiteral("listaTabelasTermos"), QStringLiteral("Tabelas encontradas")},
            {QStringLiteral("gradePesquisaAvancada"),
             QStringLiteral("Linhas encontradas pelos termos")},
            {QStringLiteral("caixaNaoEncontrados"), QStringLiteral("Termos não encontrados")},
            {QStringLiteral("textoLogSessao"), QStringLiteral("Log da sessão")},
        };
        for (const auto& [nomeObj, nomeEsperado] : esperados) {
            auto* w = janela.findChild<QWidget*>(nomeObj);
            QVERIFY2(w != nullptr, qPrintable(QStringLiteral("Widget ausente: %1").arg(nomeObj)));
            QCOMPARE(w->accessibleName(), nomeEsperado);
        }
    }

    void abasLogSobreESincroniaFuncionamSemSobreposicao() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath(QStringLiteral("janela_ui.sqlite"));
        criarBancoSql(dbPath, {QStringLiteral("CREATE TABLE itens (id INTEGER, nome TEXT)"),
                               QStringLiteral("INSERT INTO itens VALUES (1, 'alfa'), (2, 'beta')")});

        mdb2sql::JanelaPrincipal janela;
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

        // Switch through all 4 tabs at 1264x761 and narrowest allowed width, verifying zero clipping/overlap.
        auto* abas = janela.findChild<QTabWidget*>(QStringLiteral("abasPrincipais"));
        QVERIFY(abas != nullptr);
        QCOMPARE(abas->count(), 4);
        const int larguraEstreita = (std::max)(720, janela.minimumSizeHint().width());
        QVERIFY2(larguraEstreita <= 900, qPrintable(QString::number(larguraEstreita)));
        const QList<QSize> tamanhos = {
            QSize(mdb2sql::tema::larguraJanelaPadrao, mdb2sql::tema::alturaJanelaPadrao),
            QSize(larguraEstreita, 700),
        };
        for (const QSize& tam : tamanhos) {
            janela.resize(tam);
            QApplication::processEvents();
            QCOMPARE(janela.width(), tam.width());
            const QRect limiteJanela = janela.rect().adjusted(-2, -2, 2, 2);
            for (int t = 0; t < abas->count(); ++t) {
                auto* acaoAba = janela.findChild<QAction*>(QStringLiteral("acaoAba_%1").arg(t));
                QVERIFY(acaoAba != nullptr);
                QVERIFY(acaoAba->shortcut().isEmpty());
                acaoAba->trigger();
                QApplication::processEvents();
                QCOMPARE(abas->currentIndex(), t);
                QList<QPair<QString, QRect>> caixas;
                for (QWidget* w : janela.findChildren<QWidget*>()) {
                    if (!w->isVisible() || w->width() <= 0 || w->height() <= 0) {
                        continue;
                    }
                    const bool ehControle = qobject_cast<QAbstractButton*>(w) != nullptr ||
                                            qobject_cast<QComboBox*>(w) != nullptr ||
                                            qobject_cast<QLineEdit*>(w) != nullptr;
                    if (!ehControle) {
                        continue;
                    }
                    // Ignore internal child buttons/edits inside composite widgets (e.g., QComboBox/QTabBar).
                    if (qobject_cast<QComboBox*>(w->parentWidget()) != nullptr ||
                        qobject_cast<QTabBar*>(w->parentWidget()) != nullptr ||
                        qobject_cast<QLineEdit*>(w->parentWidget()) != nullptr) {
                        continue;
                    }
                    const QRect r(w->mapTo(&janela, QPoint(0, 0)), w->size());
                    QVERIFY2(r.width() >= 16 && r.height() >= 16, qPrintable(w->objectName()));
                    // A tab that does not fit scrolls (wider letters, as in the Linux fonts): the control must be reachable.
                    QRect visivel = r;
                    for (QWidget* pai = w->parentWidget(); pai; pai = pai->parentWidget()) {
                        if (auto* area = qobject_cast<QScrollArea*>(pai)) {
                            area->ensureWidgetVisible(w, 0, 0);
                            visivel.moveTopLeft(w->mapTo(&janela, QPoint(0, 0)));
                            area->verticalScrollBar()->setValue(0);
                        }
                    }
                    QVERIFY2(limiteJanela.contains(visivel),
                             qPrintable(QStringLiteral("Recorte em %1 (%2,%3 %4x%5) janela %6x%7")
                                            .arg(w->objectName())
                                            .arg(r.x())
                                            .arg(r.y())
                                            .arg(r.width())
                                            .arg(r.height())
                                            .arg(tam.width())
                                            .arg(tam.height())));
                    for (const auto& [outroNome, outroRect] : caixas) {
                        const QRect inter = r.intersected(outroRect);
                        QVERIFY2(inter.isEmpty(),
                                 qPrintable(QStringLiteral("Sobreposicao %1 x %2 em %3x%4 aba=%5")
                                                .arg(w->objectName(), outroNome)
                                                .arg(tam.width())
                                                .arg(tam.height())
                                                .arg(t)));
                    }
                    caixas.append({w->objectName(), r});
                }
            }
        }

        // Verify Exibir > Linhas menu actions stay synchronized with seletorLinhas combo.
        auto* comboLinhas = janela.findChild<QComboBox*>(QStringLiteral("seletorLinhas"));
        auto* acao500 = janela.findChild<QAction*>(QStringLiteral("acaoLinhas_500"));
        auto* acao100 = janela.findChild<QAction*>(QStringLiteral("acaoLinhas_100"));
        QVERIFY(comboLinhas && acao500 && acao100);
        acao500->trigger();
        QApplication::processEvents();
        QCOMPARE(comboLinhas->currentText(), QStringLiteral("500"));
        QVERIFY(acao500->isChecked());
        comboLinhas->setCurrentText(QStringLiteral("100"));
        QApplication::processEvents();
        QVERIFY(acao100->isChecked());

        // Verify acaoExecutarTermos tracks availability of Pesquisa Avancada.
        auto* acaoTermos = janela.findChild<QAction*>(QStringLiteral("acaoExecutarTermos"));
        QVERIFY(acaoTermos != nullptr);
        QVERIFY(!acaoTermos->isEnabled());

        // Verify Ctrl+C copies selected text when an input editor has focus, and does NOT
        // overwrite clipboard with grid cell when focused input has no selection.
        auto* buscaDados = janela.findChild<QLineEdit*>(QStringLiteral("buscaDados"));
        auto* acaoCopiar = janela.findChild<QAction*>(QStringLiteral("acaoCopiarCelula"));
        QVERIFY(buscaDados && acaoCopiar);
        abas->setCurrentIndex(0);
        buscaDados->setText(QStringLiteral("termo_selecionado"));
        buscaDados->setFocus();
        buscaDados->selectAll();
        QApplication::processEvents();
        if (QClipboard* cb = QApplication::clipboard()) {
            cb->clear();
            acaoCopiar->trigger();
            QCOMPARE(cb->text(), QStringLiteral("termo_selecionado"));
            buscaDados->deselect();
            cb->setText(QStringLiteral("preservado"));
            acaoCopiar->trigger();
            QCOMPARE(cb->text(), QStringLiteral("preservado"));
        }
        buscaDados->clear();

        // Verify SQL actions stay disabled when editor is empty / no SQL ran yet, and enable on text/run.
        auto* editorSql = janela.findChild<QPlainTextEdit*>(QStringLiteral("editorSql"));
        auto* btnExecSql = janela.findChild<QPushButton*>(QStringLiteral("botaoExecutarSql"));
        QVERIFY(editorSql && btnExecSql);
        QVERIFY(!btnExecSql->isEnabled());
        editorSql->setPlainText(QStringLiteral("SELECT id, nome FROM itens ORDER BY id"));
        QApplication::processEvents();
        QVERIFY(btnExecSql->isEnabled());

        // Toggle Log via status bar button and verify menu action stays in sync.
        auto* btnLog = janela.findChild<QToolButton*>(QStringLiteral("botaoLogStatus"));
        auto* acaoLog = janela.findChild<QAction*>(QStringLiteral("acaoToggleLog"));
        auto* painelLog = janela.findChild<mdb2sql::PainelLog*>(QStringLiteral("painelLog"));
        QVERIFY(btnLog && acaoLog && painelLog);
        QVERIFY(!painelLog->isVisible());
        // While it is hidden: each error apart, and no more of them than the lines it keeps.
        painelLog->marcarLidos();
        painelLog->registrar(mdb2sql::NivelLog::Erro, QStringLiteral("exportar"));
        painelLog->registrar(mdb2sql::NivelLog::Erro, QStringLiteral("sql"));
        QVERIFY(painelLog->esquecer(mdb2sql::NivelLog::Erro, QStringLiteral("sql")) &&
                !painelLog->esquecer(mdb2sql::NivelLog::Erro, QStringLiteral("sql")));
        QCOMPARE(painelLog->naoLidos(mdb2sql::NivelLog::Erro), QStringList{QStringLiteral("exportar")});
        for (int i = 0; i < 2000; ++i) {
            painelLog->registrar(mdb2sql::NivelLog::Erro, QString::number(i));
        }
        QCOMPARE(painelLog->naoLidos(mdb2sql::NivelLog::Erro).size(), 2000);
        QCOMPARE(painelLog->naoLidos(mdb2sql::NivelLog::Erro).first(), QStringLiteral("0"));
        painelLog->limpar();
        btnLog->click();
        QApplication::processEvents();
        QVERIFY(painelLog->isVisible());
        QCOMPARE(painelLog->findChild<QPushButton*>(QStringLiteral("botaoLimparLog"))->width(),
                 painelLog->findChild<QPushButton*>(QStringLiteral("botaoCopiarLog"))->width());
        QVERIFY(acaoLog->isChecked());
        acaoLog->trigger();
        QApplication::processEvents();
        QVERIFY(!painelLog->isVisible());
        QVERIFY(!btnLog->isChecked());

        // Open Sobre dialog modelessly (non-blocking) and verify it renders and closes cleanly.
        auto* acaoSobre = janela.findChild<QAction*>(QStringLiteral("acaoSobre"));
        QVERIFY(acaoSobre != nullptr);
        acaoSobre->trigger();
        QApplication::processEvents();
        auto* sobre = janela.findChild<QDialog*>(QStringLiteral("dialogoSobre"));
        QVERIFY(sobre != nullptr);
        QVERIFY(sobre->isVisible());
        QVERIFY(!sobre->isModal());
        QCOMPARE(sobre->windowModality(), Qt::NonModal);
        auto* btnFecharSobre = sobre->findChild<QPushButton*>(QStringLiteral("botaoFecharSobre"));
        QVERIFY(btnFecharSobre != nullptr);
        // The same About as the other versions: 8 lines, a 72 px icon, 20 px margins and the button in the corner.
        QStringList linhas;
        for (const QLabel* rotulo : sobre->findChildren<QLabel*>()) {
            if (!rotulo->text().isEmpty()) {
                linhas.append(rotulo->text());
            } else {
                QCOMPARE(rotulo->geometry().topLeft(), QPoint(20, 20));
                QCOMPARE(rotulo->pixmap().deviceIndependentSize().toSize(), QSize(72, 72));
            }
        }
        QCOMPARE(linhas.size(), 8);
        QVERIFY(linhas.at(0).startsWith(QStringLiteral("MDB2SQL (C++) - 20")));
        QVERIFY(linhas.at(3).startsWith(QStringLiteral("Ferramentas: SQLite 3.")));
        QCOMPARE(sobre->rect().bottomRight() - btnFecharSobre->geometry().bottomRight(), QPoint(20, 20));
        QCOMPARE(btnFecharSobre->size(), QSize(mdb2sql::tema::larguraBotaoComum(), 29));
        btnFecharSobre->click();
        QApplication::processEvents();
    }

    // Filtering the table list hides rows; it neither closes the open table nor opens its neighbor.
    void filtroDaListaNaoTrocaATabelaAberta() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        auto* filtro = cena.janela.findChild<QLineEdit*>(QStringLiteral("filtroTabelas"));
        filtro->setText(QStringLiteral("ALFA"));
        QTest::qWait(200);
        QCOMPARE(cena.rodape(), QStringLiteral("zeta: linhas 1 a 2 de 2"));
        QVERIFY(!cena.lista()->currentIndex().isValid());
        filtro->setText(QStringLiteral("acao")); // accents do not count
        QCOMPARE(cena.lista()->model()->rowCount(), 1);
        filtro->clear();
        QCOMPARE(cena.lista()->currentIndex().data().toString(), QStringLiteral("zeta"));
        QCOMPARE(cena.rodape(), QStringLiteral("zeta: linhas 1 a 2 de 2"));
    }

    // The line under the grid and the sentence of an empty grid, with the words of the other stacks.
    void rodapeEAvisoDaGradeVazia() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        auto* busca = cena.janela.findChild<QLineEdit*>(QStringLiteral("buscaDados"));
        const auto* grade = cena.janela.findChild<QTableView*>(QStringLiteral("gradeDados"));
        busca->setText(QStringLiteral("yb"));
        QTRY_COMPARE(cena.rodape(), QStringLiteral("zeta: linha 1 de 1 encontrada"));
        busca->setText(QStringLiteral("nada disso"));
        QTRY_COMPARE(cena.rodape(), QStringLiteral("zeta: mostrando 0 de 0 linhas encontradas"));
        QCOMPARE(grade->property(mdb2sql::tema::propAvisoVazio).toString(), QStringLiteral("Nenhuma linha corresponde."));
        busca->clear();
        cena.escolher(QStringLiteral("Ação"));
        QTRY_COMPARE(cena.rodape(), QStringLiteral("Ação: mostrando 0 de 0 linhas"));
        QCOMPARE(grade->property(mdb2sql::tema::propAvisoVazio).toString(), QStringLiteral("Esta tabela não tem linhas."));
    }

    // The tip of a cell shows the stored text: "<b>ya</b>" with its tags, never a bold "ya".
    void dicaDaCelulaMostraOTextoGuardado() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        auto* grade = cena.janela.findChild<QTableView*>(QStringLiteral("gradeDados"));
        QStandardItemModel modelo(1, 1);
        const QString guardado = QStringLiteral("A & <b>ya</b>");
        modelo.setItem(0, 0, new QStandardItem(QStringLiteral("x")));
        modelo.item(0, 0)->setToolTip(guardado);
        grade->setModel(&modelo);
        const QPoint ponto = grade->visualRect(modelo.index(0, 0)).center();
        QHelpEvent evento(QEvent::ToolTip, ponto, grade->viewport()->mapToGlobal(ponto));
        QApplication::sendEvent(grade->viewport(), &evento);
        QCOMPARE(QTextDocumentFragment::fromHtml(QToolTip::text()).toPlainText(), guardado);
        QToolTip::hideText();
    }

    // Owner rule of 14/12: the list is as wide as the longest name, from 262 px to 35% of the window; a longer one scrolls.
    void listaDeTabelasSegueONomeMaisLongo() {
        JanelaAberta cena;
        cena.janela.resize(1280, 800);
        cena.abrir(QStringLiteral("zeta"));
        const QWidget* painel = cena.lista()->parentWidget();
        QTRY_COMPARE(painel->width(), 262);
        const QString longo = cena.dir.filePath(QStringLiteral("longo.sqlite"));
        const QString nome = QStringLiteral("tabela_com_um_nome_bem_comprido_").repeated(3);
        criarBancoSql(longo, {QStringLiteral("CREATE TABLE %1 (id INTEGER)").arg(nome)});
        cena.janela.abrirBanco(longo);
        QTRY_COMPARE(cena.lista()->model()->rowCount(), 1);
        QTRY_COMPARE(painel->width(), 1280 * 35 / 100);
        QVERIFY(cena.lista()->horizontalScrollBar()->maximum() > 0);
        QVERIFY(cena.lista()->columnWidth(0) >= cena.lista()->fontMetrics().horizontalAdvance(nome));
    }

    // The question shows the value and what would be written; Enter writes the largest value, Cancel is an error.
    void inteiroForaDoSqlitePerguntaAntesDeGravar() {
        QTemporaryDir dir;
        const QString banco = dir.filePath(QStringLiteral("largo.duckdb"));
        const QString destino = dir.filePath(QStringLiteral("largo.sqlite"));
        criarBancoDuck(banco, QStringLiteral("CREATE TABLE w AS SELECT 18446744073709551615::UBIGINT AS u"));
        mdb2sql::JanelaPrincipal janela;
        janela.show();
        janela.abrirBanco(banco);
        auto* salvar = janela.findChild<QAction*>(QStringLiteral("acaoSalvarSqlite"));
        const auto* status = janela.findChild<QLabel*>(QStringLiteral("mensagemStatus"));
        QTRY_VERIFY(salvar->isEnabled());
        janela.findChild<QAction*>(QStringLiteral("acaoToggleLog"))->trigger(); // hidden, the error would stay in the status bar
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        QString botao;
        QString pergunta;
        QTimer responde;
        connect(&responde, &QTimer::timeout, this, [&] {
            QWidget* caixa = QApplication::activeModalWidget();
            if (auto* arquivo = qobject_cast<QFileDialog*>(caixa)) {
                arquivo->selectFile(destino);
                QMetaObject::invokeMethod(arquivo, "accept");
            } else if (auto* aviso = qobject_cast<QDialog*>(caixa); aviso && aviso->objectName() == u"caixaPergunta") {
                if (pergunta.isEmpty()) {
                    fotografar(*aviso);
                }
                pergunta = aviso->findChild<QLabel*>(QStringLiteral("textoPergunta"))->text();
                responderPergunta(*aviso, botao);
            }
        });
        responde.start(50);
        const auto gravado = [&destino] {
            mdb2sql::CatalogoSqlite sqlite;
            return sqlite.abrir(destino)
                       ? sqlite.executarSqlSomenteLeitura(QStringLiteral("SELECT typeof(u) || u FROM w"), 1)
                             ->linhas.at(0).at(0).toString()
                       : QString();
        };
        botao = QStringLiteral("Cancelar");
        salvar->trigger();
        QTRY_VERIFY(status->text().startsWith(QStringLiteral("Exportação cancelada")));
        QVERIFY(!QFile::exists(destino));
        QVERIFY2(pergunta.contains(QStringLiteral("w.u\n18446744073709551615\u00A0\u2192\u00A09223372036854775807")),
                 qPrintable(pergunta));
        for (const auto& [escolha, valor] : {std::pair{"", "integer9223372036854775807"},
                                             std::pair{"Gravar como texto", "text18446744073709551615"}}) {
            botao = QString::fromUtf8(escolha);
            QFile::remove(destino);
            salvar->trigger();
            QTRY_VERIFY(status->text().startsWith(QStringLiteral("SQLite salvo")));
            QCOMPARE(gravado(), QString::fromLatin1(valor));
            janela.findChild<QLabel*>(QStringLiteral("mensagemStatus"))->clear();
        }
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, false);
    }

    // The window fits in 720 px, the narrow width every stack is checked at, on every tab.
    void janelaCabeEm720() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        QStringList medidas;
        for (const QWidget* w : cena.janela.findChildren<QWidget*>()) {
            const int minimo = qMax(w->minimumSizeHint().width(), w->minimumWidth());
            if (minimo > 380) {
                medidas.append(QStringLiteral("%1 %2=%3").arg(QLatin1StringView(w->metaObject()->className()), w->objectName()).arg(minimo));
            }
        }
        const int minimo = cena.janela.minimumSizeHint().width();
        QVERIFY2(minimo <= 720, qPrintable(QStringLiteral("%1: %2").arg(minimo).arg(medidas.join(QStringLiteral("; ")))));
    }

    // F5 reads the file again and keeps the table, the search and the order.
    void reabrirMantemTabelaPesquisaEOrdem() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        auto* cabecalho = cena.janela.findChild<QTableView*>(QStringLiteral("gradeDados"))->horizontalHeader();
        emit cabecalho->sectionClicked(2);
        emit cabecalho->sectionClicked(2);
        QTRY_COMPARE(cena.primeiroNome(), QStringLiteral("yb"));
        cena.janela.findChild<QLineEdit*>(QStringLiteral("buscaDados"))->setText(QStringLiteral("y"));
        QTest::qWait(400);
        cena.janela.findChild<QAction*>(QStringLiteral("acaoReabrir"))->trigger();
        QTRY_VERIFY(!cena.trabalhando());
        QTRY_COMPARE(cena.rodape(), QStringLiteral("zeta: linhas 1 a 2 de 2 encontradas"));
        QTRY_COMPARE(cena.primeiroNome(), QStringLiteral("yb"));
        QCOMPARE(cabecalho->sortIndicatorSection(), 2);
        QCOMPARE(cena.lista()->currentIndex().data().toString(), QStringLiteral("zeta"));
        QCOMPARE(cena.janela.findChild<QLineEdit*>(QStringLiteral("buscaDados"))->text(), QStringLiteral("y"));
    }

    // Clicks on a title: ascending, descending, the order of the table again.
    void terceiroCliqueVoltaAOrdemDaTabela() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        auto* cabecalho = cena.janela.findChild<QTableView*>(QStringLiteral("gradeDados"))->horizontalHeader();
        for (const char* primeiro : {"ya", "yb", "ya"}) {
            emit cabecalho->sectionClicked(2);
            QTRY_COMPARE(cena.primeiroNome(), QString::fromLatin1(primeiro));
        }
        QTRY_VERIFY(!cabecalho->isSortIndicatorShown());
    }

    // An order that fails (a row of another page that cannot be read) gives the one before back, with the rows on the screen.
    void ordemQueFalhaVoltaAAnterior() {
        JanelaAberta cena;
        cena.abrirCom({QStringLiteral("CREATE TABLE n (id INTEGER, v INTEGER)"),
                       QStringLiteral("WITH RECURSIVE s(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM s WHERE i < 300) INSERT INTO n SELECT i, i FROM s"),
                       QStringLiteral("INSERT INTO n VALUES (301, -9223372036854775808)"), QStringLiteral("CREATE TABLE outra (id INTEGER)"),
                       QStringLiteral("CREATE VIEW visao AS SELECT id, abs(v) AS a FROM n")},
                      QStringLiteral("visao"));
        const QString inicio = QStringLiteral("visao: linhas 1 a 100 de 301");
        QCOMPARE(cena.rodape(), inicio);
        auto* grade = cena.achar<QTableView>("gradeDados");
        emit grade->horizontalHeader()->sectionClicked(2);
        QTRY_COMPARE(cena.achar<QLabel>("mensagemStatus")->property("alerta").toString(), QStringLiteral("erro"));
        QCOMPARE(cena.rodape(), inicio);
        QCOMPARE(grade->model()->rowCount(), 100);
        QVERIFY(!grade->horizontalHeader()->isSortIndicatorShown());
        cena.achar<QPushButton>("botaoProximaPagina")->click();
        QTRY_COMPARE(cena.rodape(), QStringLiteral("visao: linhas 101 a 200 de 301"));
    }

    // With the Log open the error is already read, and the next query that works takes it out of the status bar all the same.
    void sqlQueFuncionaTiraOErroDaBarra() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        cena.achar<QToolButton>("botaoLogStatus")->click();
        const auto executar = [&cena](const QString& sql) {
            cena.achar<QPlainTextEdit>("editorSql")->setPlainText(sql);
            cena.achar<QPushButton>("botaoExecutarSql")->click();
        };
        const auto* status = cena.achar<QLabel>("mensagemStatus");
        const QString aberto = status->text();
        executar(QStringLiteral("SELECT nada FROM zeta"));
        QTRY_COMPARE(status->property("alerta").toString(), QStringLiteral("erro"));
        executar(QStringLiteral("SELECT 1"));
        QTRY_COMPARE(status->property("alerta").toString(), QString());
        QCOMPARE(status->text(), aberto);

        // The same when the Log was closed at the error and opened before the SQL that works.
        cena.achar<QToolButton>("botaoLogStatus")->click();
        executar(QStringLiteral("SELECT nada FROM zeta"));
        QTRY_COMPARE(status->property("alerta").toString(), QStringLiteral("erro"));
        cena.achar<QToolButton>("botaoLogStatus")->click();
        QCOMPARE(status->property("alerta").toString(), QStringLiteral("erro"));
        executar(QStringLiteral("SELECT 1"));
        QTRY_COMPARE(status->property("alerta").toString(), QString());
        QCOMPARE(status->text(), aberto);
    }

    // A long query in DuckDB does not hold the table opened after it.
    void abrirTabelaParaOSqlLongo() {
        JanelaAberta cena;
        cena.caminho = cena.dir.filePath(QStringLiteral("cena.duckdb"));
        cena.abrir(QStringLiteral("zeta"));
        cena.achar<QPlainTextEdit>("editorSql")->setPlainText(QLatin1StringView(mdb2sql::testes::kSqlLongo));
        cena.achar<QPushButton>("botaoExecutarSql")->click();
        QTest::qWait(300);
        cena.escolher(QStringLiteral("alfa"));
        QVERIFY(cena.achar<QPlainTextEdit>("textoLogSessao")->toPlainText().contains(QStringLiteral("SQL: Operação cancelada")));
        cena.achar<QPlainTextEdit>("editorSql")->setPlainText(QStringLiteral("SELECT 1 AS um"));
        cena.achar<QPushButton>("botaoExecutarSql")->click();
        QTRY_COMPARE(cena.achar<QTableView>("gradeSql")->model()->rowCount(), 1);
    }

    // A failed open keeps the previous table on screen; the long message never widens the window.
    void aberturaQueFalhaMantemATelaENaoAlargaAJanela() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        const int minimo = cena.janela.minimumSizeHint().width();
        cena.janela.abrirBanco(cena.dir.filePath(QString(180, QLatin1Char('x')) + QStringLiteral("<b>.sqlite")));
        QTRY_VERIFY(!cena.trabalhando());
        auto* mensagem = cena.janela.findChild<QLabel*>(QStringLiteral("mensagemStatus"));
        QVERIFY2(mensagem->text().startsWith(QStringLiteral("Não foi possível abrir")), qPrintable(mensagem->text()));
        QCOMPARE(mensagem->textFormat(), Qt::PlainText);
        QTest::qWait(200);
        QCOMPARE(cena.rodape(), QStringLiteral("zeta: linhas 1 a 2 de 2"));
        QCOMPARE(cena.janela.minimumSizeHint().width(), minimo);
    }

    // While a file is opening there is one job: Cancelar shows up and gives the previous file back.
    void cancelarAberturaDevolveOBancoAnterior() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        auto* cancelar = cena.janela.findChild<QToolButton*>(QStringLiteral("botaoCancelarTrabalho"));
        QVERIFY(cancelar->isHidden());
        cena.janela.abrirBanco(cena.caminho);
        QVERIFY(!cancelar->isHidden());
        QVERIFY(!cena.janela.findChild<QAction*>(QStringLiteral("acaoAbrir"))->isEnabled());
        QVERIFY(cena.achar<QShortcut>("escCancela")->isEnabled() && !cena.achar<QWidget>("barraEspera")->isHidden());
        cancelar->click();
        QVERIFY(cancelar->isHidden());
        QVERIFY(!cena.achar<QShortcut>("escCancela")->isEnabled() && cena.achar<QWidget>("barraEspera")->isHidden());
        QVERIFY(cena.janela.findChild<QLabel*>(QStringLiteral("mensagemStatus"))->text().startsWith(
            QStringLiteral("Abertura cancelada")));
        QTest::qWait(300);
        QCOMPARE(cena.rodape(), QStringLiteral("zeta: linhas 1 a 2 de 2"));
        QCOMPARE(cena.janela.findChild<QLineEdit*>(QStringLiteral("campoCaminho"))->text(),
                 QDir::toNativeSeparators(cena.caminho));
    }

    // Canceled after the new file had opened: the path on screen is the one of the data, never the previous one.
    void cancelamentoTardioMostraOCaminhoDoArquivoAberto() {
        JanelaAberta cena;
        cena.abrir(QStringLiteral("zeta"));
        const QString novo = cena.dir.filePath(QStringLiteral("novo.sqlite"));
        criarBancoSql(novo, {QStringLiteral("CREATE TABLE nova (id INTEGER)"), QStringLiteral("INSERT INTO nova VALUES (1)")});
        cena.janela.abrirBanco(novo);
        mdb2sql::testes::esperarWorker(*cena.janela.findChild<mdb2sql::ControladorBanco*>());
        cena.janela.findChild<QToolButton*>(QStringLiteral("botaoCancelarTrabalho"))->click();
        QTRY_COMPARE(cena.rodape(), QStringLiteral("nova: linha 1 de 1"));
        QCOMPARE(cena.janela.findChild<QLineEdit*>(QStringLiteral("campoCaminho"))->text(), QDir::toNativeSeparators(novo));
    }

private:
    QTemporaryDir dirConfiguracoes_;
};

QTEST_MAIN(JanelaPrincipalTests)
#include "JanelaPrincipalTests.moc"
