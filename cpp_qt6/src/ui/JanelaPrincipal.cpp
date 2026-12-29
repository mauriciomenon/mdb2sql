#include "ui/JanelaPrincipal.h"

#include "dominio/Formatacao.h"
#include "infra/Exportador.h"
#include "ui/DicaTexto.h"
#include "ui/LayoutFluxo.h"
#include "ui/ListaTabelas.h"
#include "ui/PainelLog.h"
#include "ui/PainelPesquisaAvancada.h"
#include "ui/RotuloElidido.h"
#include "ui/Tema.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyleOptionFrame>
#include <QTabBar>
#include <QTabWidget>
#include <QTableView>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <utility>

namespace mdb2sql {

    namespace {

        constexpr int limiteLinhasSql = 1000;
        constexpr auto kFiltrosTabela = "CSV (*.csv);;Excel (*.xlsx);;DuckDB (*.duckdb);;"
                                        "SQLite (*.sqlite *.db);;Todos os arquivos (*)";
        constexpr std::chrono::milliseconds atrasoBusca{200};

        QString normalizarDestinoPorFiltro(QString destino, const QString& filtro,
                                           const QString& extPadrao = {}) {
            if (destino.isEmpty()) {
                return destino;
            }
            QString extAlvo;
            if (filtro.startsWith(QLatin1StringView("Excel"), Qt::CaseInsensitive)) {
                extAlvo = QStringLiteral("xlsx");
            } else if (filtro.startsWith(QLatin1StringView("DuckDB"), Qt::CaseInsensitive)) {
                extAlvo = QStringLiteral("duckdb");
            } else if (filtro.startsWith(QLatin1StringView("SQLite"), Qt::CaseInsensitive)) {
                extAlvo = QStringLiteral("sqlite");
            } else if (filtro.startsWith(QLatin1StringView("CSV"), Qt::CaseInsensitive)) {
                extAlvo = QStringLiteral("csv");
            }
            if (extAlvo.isEmpty()) {
                if (!extPadrao.isEmpty() && QFileInfo(destino).suffix().isEmpty()) {
                    return destino + QLatin1Char('.') + extPadrao;
                }
                return destino;
            }
            const QString extAtual = QFileInfo(destino).suffix().toLower();
            const bool ehSqliteValido =
                (extAlvo == QLatin1StringView("sqlite") &&
                 (extAtual == QLatin1StringView("sqlite") || extAtual == QLatin1StringView("db")));
            const bool ehDuckValido =
                (extAlvo == QLatin1StringView("duckdb") &&
                 (extAtual == QLatin1StringView("duckdb") || extAtual == QLatin1StringView("ddb")));
            if (extAtual == extAlvo || ehSqliteValido || ehDuckValido) {
                return destino;
            }
            if (extAtual.isEmpty()) {
                return destino + QLatin1Char('.') + extAlvo;
            }
            static const QStringList kSufixosExport = {
                QStringLiteral("csv"),    QStringLiteral("xlsx"),   QStringLiteral("duckdb"),
                QStringLiteral("ddb"),    QStringLiteral("sqlite"), QStringLiteral("db"),
            };
            if (kSufixosExport.contains(extAtual)) {
                destino.chop(extAtual.size());
                return destino + extAlvo;
            }
            return destino + QLatin1Char('.') + extAlvo;
        }

        QString confirmarDestinoNormalizado(QWidget* pai, const QString& escolhido,
                                            const QString& filtro,
                                            const QString& extPadrao = {}) {
            if (escolhido.isEmpty()) {
                return {};
            }
            const QString final = normalizarDestinoPorFiltro(escolhido, filtro, extPadrao);
            if (!mesmoCaminho(escolhido, final) && QFileInfo::exists(final)) {
                const auto resp = QMessageBox::question(
                    pai, QStringLiteral("Substituir arquivo"),
                    QStringLiteral("O arquivo %1 já existe. Deseja substituí-lo?")
                        .arg(QFileInfo(final).fileName()),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
                if (resp != QMessageBox::Yes) {
                    return {};
                }
            }
            return final;
        }

        QString rotuloFormatoDestino(const QString& destino) {
            const QFileInfo info(destino);
            if (info.isDir()) {
                return QStringLiteral("Pasta CSV");
            }
            const QString ext = info.suffix().toLower();
            if (ext == QLatin1StringView("xlsx")) {
                return QStringLiteral("XLSX");
            }
            if (ext == QLatin1StringView("duckdb") || ext == QLatin1StringView("ddb")) {
                return QStringLiteral("DuckDB");
            }
            if (ext == QLatin1StringView("sqlite") || ext == QLatin1StringView("sqlite3") ||
                ext == QLatin1StringView("db") || ext == QLatin1StringView("s3db")) {
                return QStringLiteral("SQLite");
            }
            return QStringLiteral("CSV");
        }

        void configurarGradePadrao(QTableView* grade) {
            grade->setItemDelegate(new DelegadoDicaTexto(grade));
            grade->setAlternatingRowColors(true);
            grade->setEditTriggers(QAbstractItemView::NoEditTriggers);
            grade->setSelectionBehavior(QAbstractItemView::SelectItems);
            grade->setSelectionMode(QAbstractItemView::SingleSelection);
            grade->setSortingEnabled(false);
            grade->setWordWrap(false);
            grade->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
            grade->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
            grade->verticalHeader()->setDefaultSectionSize(tema::alturaLinhaGrade);
            grade->horizontalHeader()->setFixedHeight(tema::alturaCabecalhoGrade);
            grade->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
            grade->horizontalHeader()->setHighlightSections(false);
            grade->horizontalHeader()->setMaximumSectionSize(tema::larguraMaxColuna);
            grade->horizontalHeader()->setStretchLastSection(false);
        }

        QString textoBancoAberto(const QString& caminho, int totalTabelas) {
            const QString nomeArq = QFileInfo(caminho).fileName();
            return totalTabelas == 1 ? QStringLiteral("Aberto: %1 (1 tabela)").arg(nomeArq)
                                     : QStringLiteral("Aberto: %1 (%2 tabelas)")
                                           .arg(nomeArq)
                                           .arg(totalTabelas);
        }

        // Elides long paths on the left ("...DB4.accdb") when unfocused, matching Go/Rust/Python.
        class CampoCaminho final : public QLineEdit {
        public:
            using QLineEdit::QLineEdit;

        protected:
            void paintEvent(QPaintEvent* evento) override {
                const QString txt = text();
                if (hasFocus() || txt.isEmpty()) {
                    QLineEdit::paintEvent(evento);
                    return;
                }
                QStyleOptionFrame opt;
                initStyleOption(&opt);
                const QRect r = style()->subElementRect(QStyle::SE_LineEditContents, &opt, this)
                                    .marginsRemoved(textMargins());
                if (fontMetrics().horizontalAdvance(txt) <= r.width()) {
                    QLineEdit::paintEvent(evento);
                    return;
                }
                QPainter p(this);
                style()->drawPrimitive(QStyle::PE_PanelLineEdit, &opt, &p, this);
                p.setPen(palette().color(QPalette::Text));
                const QString elidido =
                    fontMetrics().elidedText(txt, Qt::ElideLeft, std::max(0, r.width() - 4));
                p.drawText(r.adjusted(2, 0, -2, 0), Qt::AlignLeft | Qt::AlignVCenter, elidido);
            }
        };

        // Shows and hides the Log: "^" while it is hidden, "v" while it is open.
        class BotaoLog final : public QToolButton {
        public:
            using QToolButton::QToolButton;

        protected:
            void paintEvent(QPaintEvent* evento) override {
                QToolButton::paintEvent(evento);
                QPainter p(this);
                tema::desenharAngulo(p, QRectF(rect()).center(), palette().color(QPalette::ButtonText),
                                     !isChecked(), 5.0);
            }
        };

    } // namespace

    JanelaPrincipal::JanelaPrincipal(bool temaEscuroInicial, QWidget* pai)
        : QMainWindow(pai), temaEscuro_(temaEscuroInicial) {
        setAcceptDrops(true);
        resize(tema::larguraJanelaPadrao, tema::alturaJanelaPadrao);
        atualizarTituloJanela();

        auto* centro = new QWidget(this);
        auto* raiz = new QVBoxLayout(centro);
        raiz->setContentsMargins(0, 0, 0, 0);
        raiz->setSpacing(0);

        // Top bar with full-width bottom divider matching Go/Rust/Python.
        auto* faixaTopo = new QFrame;
        faixaTopo->setObjectName(QStringLiteral("barraTopo"));
        auto* barraTopo = new QHBoxLayout(faixaTopo);
        barraTopo->setContentsMargins(tema::margemLateral, 9, tema::margemLateral, 8);
        barraTopo->setSpacing(tema::espacoGrupo);
        caminho_ = new CampoCaminho;
        caminho_->setObjectName(QStringLiteral("campoCaminho"));
        caminho_->setAccessibleName(QStringLiteral("Caminho do banco de dados"));
        caminho_->setFixedHeight(tema::alturaControle);
        caminho_->setPlaceholderText(
            QStringLiteral("Arquivo do banco (.accdb, .mdb, .sqlite, .duckdb)"));
        botaoAbrir_ = new QPushButton(QStringLiteral("Abrir..."));
        botaoAbrir_->setObjectName(QStringLiteral("botaoAbrir"));
        botaoAbrir_->setFixedHeight(tema::alturaControle);
        botaoAbrir_->setMinimumWidth(tema::larguraBotaoComum());
        botaoExportar_ = new QPushButton(QStringLiteral("Exportar..."));
        botaoExportar_->setObjectName(QStringLiteral("botaoExportarTopo"));
        botaoExportar_->setAccessibleName(QStringLiteral("Exportar dados"));
        botaoExportar_->setFixedHeight(tema::alturaControle);
        botaoExportar_->setMinimumWidth(tema::larguraBotaoComum());
        botaoExportar_->setEnabled(false);
        barraTopo->addWidget(caminho_, 1);
        barraTopo->addWidget(botaoAbrir_);
        barraTopo->addWidget(botaoExportar_);
        raiz->addWidget(faixaTopo);

        // Main splitter: table catalog on left, flat underlined tabs on right.
        abas_ = new QTabWidget;
        abas_->setObjectName(QStringLiteral("abasPrincipais"));
        abas_->tabBar()->setDrawBase(false); // the 1 px line under the tabs is the border of the pane (Tema.h)
        abas_->addTab(criarAbaDados(), QStringLiteral("Dados"));
        abas_->addTab(criarAbaSchema(), QStringLiteral("Schema"));
        abas_->addTab(criarAbaSql(), QStringLiteral("SQL"));
        painelTermos_ = new PainelPesquisaAvancada;
        painelTermos_->setObjectName(QStringLiteral("painelPesquisaAvancada"));
        abas_->addTab(painelTermos_, QStringLiteral("Pesquisa Avançada"));

        auto* areaPrincipal = new QWidget;
        auto* layoutArea = new QVBoxLayout(areaPrincipal);
        layoutArea->setContentsMargins(tema::margemLateral, tema::espacoGrupo, tema::margemLateral,
                                       0);
        layoutArea->setSpacing(0);

        auto* divisor = divisorLista_ = new QSplitter;
        divisor->setHandleWidth(tema::margemLateral);
        divisor->addWidget(criarPainelTabelas());
        divisor->addWidget(abas_);
        divisor->setStretchFactor(0, 0);
        divisor->setStretchFactor(1, 1);
        divisor->setSizes({tema::larguraPainelTabelas, tema::larguraPainelDados});
        divisor->setChildrenCollapsible(false);
        connect(divisor, &QSplitter::splitterMoved, this, [this] { listaArrastada_ = true; });
        layoutArea->addWidget(divisor, 1);

        painelLog_ = new PainelLog;
        painelLog_->setObjectName(QStringLiteral("painelLog"));
        painelLog_->setVisible(false);

        auto* divisorVertical = new QSplitter(Qt::Vertical);
        divisorVertical->addWidget(areaPrincipal);
        divisorVertical->addWidget(painelLog_);
        divisorVertical->setStretchFactor(0, 1);
        divisorVertical->setSizes({tema::alturaConteudoPrincipal, tema::alturaPainelLog});
        divisorVertical->setChildrenCollapsible(false);

        raiz->addWidget(divisorVertical, 1);

        // Framed status bar matching Go/Rust/Python (16 px sides, 6 px bottom, message left, reader right).
        statusBar()->hide();
        auto* wrapStatus = new QWidget;
        auto* layoutWrapStatus = new QHBoxLayout(wrapStatus);
        layoutWrapStatus->setContentsMargins(tema::margemLateral, tema::espacoMinimo,
                                             tema::margemLateral, tema::espacoCurto);
        layoutWrapStatus->setSpacing(0);
        auto* caixaStatus = new QFrame;
        caixaStatus->setObjectName(QStringLiteral("barraStatus"));
        auto* layoutStatus = new QHBoxLayout(caixaStatus);
        layoutStatus->setContentsMargins(tema::paddingStatusEsq, tema::paddingStatusY,
                                         tema::paddingStatusDir, tema::paddingStatusY);
        layoutStatus->setSpacing(tema::espacoCurto);
        botaoLogStatus_ = new BotaoLog;
        botaoLogStatus_->setObjectName(QStringLiteral("botaoLogStatus"));
        botaoLogStatus_->setAccessibleName(QStringLiteral("Mostrar ou ocultar log"));
        botaoLogStatus_->setToolTip(QStringLiteral("Mostrar ou ocultar log"));
        botaoLogStatus_->setCheckable(true);
        botaoLogStatus_->setChecked(false);
        botaoLogStatus_->setFixedSize(tema::tamanhoBotaoLogStatus, tema::tamanhoBotaoLogStatus);
        mensagemStatus_ = new RotuloElidido(QStringLiteral("Nenhum banco aberto"));
        mensagemStatus_->setObjectName(QStringLiteral("mensagemStatus"));
        rotuloMotorStatus_ = new QLabel;
        rotuloMotorStatus_->setObjectName(QStringLiteral("rotuloMotorStatus"));
        layoutStatus->addWidget(botaoLogStatus_);
        layoutStatus->addWidget(mensagemStatus_, 1);
        botaoCancelar_ = new QToolButton;
        botaoCancelar_->setObjectName(QStringLiteral("botaoCancelarTrabalho"));
        botaoCancelar_->setText(QStringLiteral("Cancelar"));
        botaoCancelar_->setToolTip(QStringLiteral("Cancelar a abertura ou a exportação"));
        botaoCancelar_->setFixedHeight(tema::tamanhoBotaoLogStatus);
        botaoCancelar_->hide();
        layoutStatus->addWidget(botaoCancelar_);
        layoutStatus->addWidget(rotuloMotorStatus_);
        layoutWrapStatus->addWidget(caixaStatus);
        raiz->addWidget(wrapStatus);

        setCentralWidget(centro);
        montarMenus();

        connect(abas_, &QTabWidget::currentChanged, this, [this](int indice) {
            if (indice != abas_->indexOf(painelTermos_) && !caminhoAtual_.isEmpty() &&
                mensagemStatus_->text().startsWith(QStringLiteral("Pesquisa Avançada concluída:"))) {
                mensagemStatus_->setText(
                    textoBancoAberto(caminhoAtual_, modeloTabelas_->rowCount()));
            }
        });
        conectarSinais();
        atualizarDicaFiltro();
        atualizarControlesPaginacao();
        atualizarAcoesExportacao();
    }

    void JanelaPrincipal::montarMenus() {
        menuBar()->setFixedHeight(tema::alturaBarraMenu);

        // 1. Arquivo (matches Python/Go/Rust/Zig top-level menu structure)
        QMenu* menuArquivo = menuBar()->addMenu(QStringLiteral("&Arquivo"));
        acaoAbrir_ = menuArquivo->addAction(QStringLiteral("Abrir..."), QKeySequence::Open);
        acaoAbrir_->setObjectName(QStringLiteral("acaoAbrir"));
        connect(acaoAbrir_, &QAction::triggered, this, &JanelaPrincipal::escolherArquivo);

        acaoReabrir_ = menuArquivo->addAction(QStringLiteral("Reabrir"), QKeySequence::Refresh);
        acaoReabrir_->setObjectName(QStringLiteral("acaoReabrir"));
        acaoReabrir_->setEnabled(false);
        connect(acaoReabrir_, &QAction::triggered, this, &JanelaPrincipal::reabrirBanco);

        menuArquivo->addSeparator();
        acaoSalvarSqlite_ = menuArquivo->addAction(
            QStringLiteral("Salvar &como..."), QKeySequence(QStringLiteral("Ctrl+Shift+S")));
        acaoSalvarSqlite_->setObjectName(QStringLiteral("acaoSalvarSqlite"));
        acaoSalvarSqlite_->setEnabled(false);
        connect(acaoSalvarSqlite_, &QAction::triggered, this, &JanelaPrincipal::salvarBanco);

        menuExportar_ = menuArquivo->addMenu(QStringLiteral("Ex&portar"));
        acaoExportarTabelaCsv_ =
            menuExportar_->addAction(QStringLiteral("Tabela atual (CSV / Excel / DuckDB)..."));
        acaoExportarTabelaCsv_->setObjectName(QStringLiteral("acaoExportarTabelaCsv"));
        acaoExportarTabelaCsv_->setEnabled(false);
        connect(acaoExportarTabelaCsv_, &QAction::triggered, this,
                &JanelaPrincipal::exportarTabelaAtualCsv);

        acaoExportarSqlCsv_ =
            menuExportar_->addAction(QStringLiteral("Resultado SQL (CSV / Excel / DuckDB)..."));
        acaoExportarSqlCsv_->setObjectName(QStringLiteral("acaoExportarSqlCsv"));
        acaoExportarSqlCsv_->setEnabled(false);
        connect(acaoExportarSqlCsv_, &QAction::triggered, this,
                &JanelaPrincipal::exportarSqlAtualCsv);

        menuExportar_->addSeparator();
        acaoExportarBancoXlsx_ =
            menuExportar_->addAction(QStringLiteral("Banco inteiro (Excel .xlsx)..."));
        acaoExportarBancoXlsx_->setObjectName(QStringLiteral("acaoExportarBancoXlsx"));
        acaoExportarBancoXlsx_->setEnabled(false);
        connect(acaoExportarBancoXlsx_, &QAction::triggered, this,
                [this] { exportarBanco(QStringLiteral("Excel"), QStringLiteral("xlsx")); });

        acaoExportarBancoDuckDb_ =
            menuExportar_->addAction(QStringLiteral("Banco inteiro (DuckDB .duckdb)..."));
        acaoExportarBancoDuckDb_->setObjectName(QStringLiteral("acaoExportarBancoDuckDb"));
        acaoExportarBancoDuckDb_->setEnabled(false);
        connect(acaoExportarBancoDuckDb_, &QAction::triggered, this,
                [this] { exportarBanco(QStringLiteral("DuckDB"), QStringLiteral("duckdb")); });

        acaoExportarPastaCsv_ =
            menuExportar_->addAction(QStringLiteral("Todas as tabelas (pasta de CSVs)..."));
        acaoExportarPastaCsv_->setObjectName(QStringLiteral("acaoExportarPastaCsv"));
        acaoExportarPastaCsv_->setEnabled(false);
        connect(acaoExportarPastaCsv_, &QAction::triggered, this,
                &JanelaPrincipal::exportarBancoPastaCsvMenu);

        botaoExportar_->setMenu(menuExportar_);

        menuArquivo->addSeparator();
        acaoFechar_ = menuArquivo->addAction(QStringLiteral("&Fechar"), QKeySequence::Close);
        acaoFechar_->setObjectName(QStringLiteral("acaoFechar"));
        acaoFechar_->setEnabled(false);
        connect(acaoFechar_, &QAction::triggered, this, &JanelaPrincipal::fecharBanco);

        menuArquivo->addSeparator();
        QAction* acaoSair = menuArquivo->addAction(QStringLiteral("Sair"), QKeySequence::Quit);
        connect(acaoSair, &QAction::triggered, this, &QWidget::close);
        addAction(acaoSair);

        // 2. Editar
        QMenu* menuEditar = menuBar()->addMenu(QStringLiteral("&Editar"));
        QAction* acaoCopiarCelula =
            menuEditar->addAction(QStringLiteral("Copiar célula"), QKeySequence::Copy);
        acaoCopiarCelula->setObjectName(QStringLiteral("acaoCopiarCelula"));
        connect(acaoCopiarCelula, &QAction::triggered, this, &JanelaPrincipal::copiarCelulaAtiva);

        QAction* acaoCopiarLinha = menuEditar->addAction(QStringLiteral("Copiar linha"));
        connect(acaoCopiarLinha, &QAction::triggered, this,
                [this] { copiarLinhaAtiva(false); });

        QAction* acaoCopiarLinhaCab =
            menuEditar->addAction(QStringLiteral("Copiar linha com cabeçalho"));
        connect(acaoCopiarLinhaCab, &QAction::triggered, this,
                [this] { copiarLinhaAtiva(true); });

        QAction* acaoCopiarLog = menuEditar->addAction(QStringLiteral("Copiar log"));
        connect(acaoCopiarLog, &QAction::triggered, painelLog_, &PainelLog::copiarTudo);

        menuEditar->addSeparator();
        QAction* acaoPesquisar =
            menuEditar->addAction(QStringLiteral("Pesquisar"), QKeySequence::Find);
        connect(acaoPesquisar, &QAction::triggered, this, &JanelaPrincipal::focarBuscaDados);

        acaoLimparFiltros_ = menuEditar->addAction(QStringLiteral("Limpar filtros"));
        acaoLimparFiltros_->setObjectName(QStringLiteral("acaoLimparFiltros"));
        acaoLimparFiltros_->setEnabled(false);
        connect(acaoLimparFiltros_, &QAction::triggered, this,
                &JanelaPrincipal::limparFiltrosAtivos);

        // 3. Exibir
        QMenu* menuExibir = menuBar()->addMenu(QStringLiteral("E&xibir"));
        const QStringList nomesAbas = {
            QStringLiteral("Dados"),
            QStringLiteral("Schema"),
            QStringLiteral("SQL"),
            QStringLiteral("Pesquisa Avançada"),
        };
        for (int i = 0; i < nomesAbas.size(); ++i) {
            QAction* acaoAba = menuExibir->addAction(nomesAbas.at(i));
            acaoAba->setObjectName(QStringLiteral("acaoAba_%1").arg(i));
            connect(acaoAba, &QAction::triggered, this,
                    [this, i] { abas_->setCurrentIndex(i); });
        }

        menuExibir->addSeparator();
        QMenu* menuLinhas = menuExibir->addMenu(QStringLiteral("Linhas"));
        auto* grupoLinhas = new QActionGroup(this);
        grupoLinhas->setExclusive(true);
        acoesLinhas_.clear();
        for (int i = 0; i < seletorLinhas_->count(); ++i) {
            QAction* acaoLim = menuLinhas->addAction(seletorLinhas_->itemText(i));
            acaoLim->setObjectName(QStringLiteral("acaoLinhas_%1").arg(seletorLinhas_->itemText(i)));
            acaoLim->setCheckable(true);
            acaoLim->setChecked(i == seletorLinhas_->currentIndex());
            grupoLinhas->addAction(acaoLim);
            acoesLinhas_.append(acaoLim);
            connect(acaoLim, &QAction::triggered, this,
                    [this, i] { seletorLinhas_->setCurrentIndex(i); });
        }

        menuExibir->addSeparator();
        acaoExecutarSql_ = menuExibir->addAction(QStringLiteral("Executar SQL"));
        acaoExecutarSql_->setObjectName(QStringLiteral("acaoExecutarSql"));
        acaoExecutarSql_->setEnabled(false);
        connect(acaoExecutarSql_, &QAction::triggered, this, [this] {
            abas_->setCurrentIndex(2);
            executarConsultaSql();
        });

        acaoExecutarTermos_ =
            menuExibir->addAction(QStringLiteral("Executar Pesquisa Avançada"));
        acaoExecutarTermos_->setObjectName(QStringLiteral("acaoExecutarTermos"));
        acaoExecutarTermos_->setEnabled(painelTermos_->podeExecutarPesquisa());
        connect(painelTermos_, &PainelPesquisaAvancada::disponibilidadePesquisaAlterada,
                acaoExecutarTermos_, &QAction::setEnabled);
        connect(acaoExecutarTermos_, &QAction::triggered, this, [this] {
            abas_->setCurrentIndex(3);
            painelTermos_->executarPesquisa();
        });

        menuExibir->addSeparator();
        acaoToggleLog_ = menuExibir->addAction(QStringLiteral("&Log"));
        acaoToggleLog_->setObjectName(QStringLiteral("acaoToggleLog"));
        acaoToggleLog_->setCheckable(true);
        acaoToggleLog_->setChecked(false);
        connect(acaoToggleLog_, &QAction::toggled, this,
                &JanelaPrincipal::definirVisibilidadeLog);

        // 4. Configurações
        QMenu* menuConfig = menuBar()->addMenu(QStringLiteral("&Configurações"));
        QMenu* menuTema = menuConfig->addMenu(QStringLiteral("Tema"));
        auto* grupoTema = new QActionGroup(this);
        grupoTema->setExclusive(true);
        QAction* acaoClaro = menuTema->addAction(QStringLiteral("Tema claro"));
        acaoClaro->setCheckable(true);
        acaoClaro->setChecked(!temaEscuro_);
        grupoTema->addAction(acaoClaro);
        connect(acaoClaro, &QAction::triggered, this, [this] { alternarTema(false); });
        QAction* acaoEscuro = menuTema->addAction(QStringLiteral("Tema escuro"));
        acaoEscuro->setCheckable(true);
        acaoEscuro->setChecked(temaEscuro_);
        grupoTema->addAction(acaoEscuro);
        connect(acaoEscuro, &QAction::triggered, this, [this] { alternarTema(true); });

        // 5. Ajuda
        QMenu* menuAjuda = menuBar()->addMenu(QStringLiteral("A&juda"));
        QAction* acaoSobre = menuAjuda->addAction(QStringLiteral("&Sobre"));
        acaoSobre->setObjectName(QStringLiteral("acaoSobre"));
        connect(acaoSobre, &QAction::triggered, this, &JanelaPrincipal::mostrarSobre);
    }

    QWidget* JanelaPrincipal::criarPainelTabelas() {
        auto* painel = new QWidget;
        painel->setMinimumWidth(tema::larguraMinPainelTabelas);
        auto* layout = new QVBoxLayout(painel);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(tema::espacoGrupo);

        filtroTabelas_ = new QLineEdit;
        filtroTabelas_->setObjectName(QStringLiteral("filtroTabelas"));
        filtroTabelas_->setAccessibleName(QStringLiteral("Filtrar tabelas"));
        filtroTabelas_->setFixedHeight(tema::alturaControle);
        filtroTabelas_->setClearButtonEnabled(true);

        modeloTabelas_ = new ModeloListaTabelas(this);
        proxyTabelas_ = new QSortFilterProxyModel(this);
        proxyTabelas_->setSourceModel(modeloTabelas_);
        proxyTabelas_->setFilterKeyColumn(ModeloListaTabelas::ColunaNome);
        proxyTabelas_->setFilterRole(ModeloListaTabelas::FiltroRole);
        proxyTabelas_->setSortRole(ModeloListaTabelas::OrdenacaoRole);

        listaTabelas_ = new ListaTabelas;
        listaTabelas_->setObjectName(QStringLiteral("listaTabelas"));
        listaTabelas_->setAccessibleName(QStringLiteral("Lista de tabelas"));
        listaTabelas_->setModel(proxyTabelas_);
        listaTabelas_->setItemDelegate(new DelegadoDicaTexto(listaTabelas_));
        listaTabelas_->setRootIsDecorated(false);
        listaTabelas_->setAlternatingRowColors(true);
        listaTabelas_->setUniformRowHeights(true);
        listaTabelas_->setTextElideMode(Qt::ElideNone);
        listaTabelas_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        listaTabelas_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        listaTabelas_->setSelectionBehavior(QAbstractItemView::SelectRows);
        listaTabelas_->setSortingEnabled(true);
        listaTabelas_->sortByColumn(ModeloListaTabelas::ColunaNome, Qt::AscendingOrder);
        listaTabelas_->header()->setSortIndicatorShown(false);
        connect(listaTabelas_->header(), &QHeaderView::sectionClicked, this,
                [this](int) { listaTabelas_->header()->setSortIndicatorShown(true); });
        listaTabelas_->header()->setFixedHeight(tema::alturaCabecalhoGrade);
        listaTabelas_->header()->setHighlightSections(false);
        listaTabelas_->header()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        listaTabelas_->header()->setStretchLastSection(false);
        listaTabelas_->header()->setSectionResizeMode(ModeloListaTabelas::ColunaNome,
                                                      QHeaderView::Fixed);
        listaTabelas_->header()->setSectionResizeMode(ModeloListaTabelas::ColunaLinhas,
                                                      QHeaderView::ResizeToContents);

        layout->addWidget(filtroTabelas_);
        layout->addWidget(listaTabelas_, 1);
        return painel;
    }

    QWidget* JanelaPrincipal::criarAbaDados() {
        auto* aba = new QWidget;
        auto* layout = new QVBoxLayout(aba);
        layout->setContentsMargins(0, tema::espacoGrupo, 0, 0);
        layout->setSpacing(tema::espacoGrupo);

        // Wrapping search + rows bar matching Go/Rust/Python (never truncates search at 720 px).
        auto* controles = new LayoutFluxo(tema::espacoBarraFluxoH, tema::espacoBarraFluxoV);

        buscaDados_ = new QLineEdit;
        buscaDados_->setObjectName(QStringLiteral("buscaDados"));
        buscaDados_->setAccessibleName(QStringLiteral("Pesquisar na tabela atual"));
        buscaDados_->setClearButtonEnabled(true);
        buscaDados_->setMinimumWidth(tema::larguraMinBuscaDados);
        buscaDados_->setFixedHeight(tema::alturaBuscaDados);
        buscaDados_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        buscaDados_->setPlaceholderText(QStringLiteral("Pesquisar na tabela atual..."));

        timerBusca_ = new QTimer(this);
        timerBusca_->setSingleShot(true);
        timerBusca_->setInterval(atrasoBusca);

        auto* grupoLinhas = new QWidget;
        auto* layoutLinhas = new QHBoxLayout(grupoLinhas);
        layoutLinhas->setContentsMargins(0, 0, 0, 0);
        layoutLinhas->setSpacing(tema::espacoCurto);
        auto* rotuloLinhas = new QLabel(QStringLiteral("Linhas:"));
        seletorLinhas_ = new tema::ComboLimpo;
        seletorLinhas_->setObjectName(QStringLiteral("seletorLinhas"));
        seletorLinhas_->setAccessibleName(QStringLiteral("Linhas por página"));
        seletorLinhas_->setFixedHeight(tema::alturaControle);
        for (const int n : kOpcoesTamanhoPagina) {
            seletorLinhas_->addItem(QString::number(n), n);
        }
        seletorLinhas_->setCurrentIndex(1); // 100
        layoutLinhas->addWidget(rotuloLinhas);
        layoutLinhas->addWidget(seletorLinhas_);

        controles->addWidget(buscaDados_);
        controles->addWidget(grupoLinhas);
        layout->addLayout(controles);

        // Active filters strip (hidden when no filter is active).
        barraFiltros_ = new QWidget;
        auto* layoutFiltros = new QHBoxLayout(barraFiltros_);
        layoutFiltros->setContentsMargins(0, 0, 0, 0);
        layoutFiltros->setSpacing(tema::espacoGrupo);
        textoFiltros_ = new RotuloElidido;
        botaoLimparFiltros_ = new QPushButton(QStringLiteral("Limpar filtros"));
        botaoLimparFiltros_->setObjectName(QStringLiteral("botaoLimparFiltros"));
        layoutFiltros->addWidget(textoFiltros_, 1);
        layoutFiltros->addWidget(botaoLimparFiltros_);
        barraFiltros_->setVisible(false);
        layout->addWidget(barraFiltros_);

        modeloDados_ = new ModeloPaginaTabela(this);
        gradeDados_ = new QTableView;
        gradeDados_->setObjectName(QStringLiteral("gradeDados"));
        gradeDados_->setAccessibleName(QStringLiteral("Tabela de dados"));
        gradeDados_->setModel(modeloDados_);
        configurarGradePadrao(gradeDados_);
        gradeDados_->horizontalHeader()->setSectionsClickable(true);
        gradeDados_->horizontalHeader()->setSortIndicatorShown(false);
        gradeDados_->setContextMenuPolicy(Qt::CustomContextMenu);

        // Footer with row range on the left and compact ◀ ▶ pagination on the right (as Go/Rust/Python).
        auto* barraRodape = new QHBoxLayout;
        barraRodape->setContentsMargins(0, 0, 0, 0);
        barraRodape->setSpacing(tema::espacoMinimo);
        rodapeDados_ = new RotuloElidido;
        rodapeDados_->setObjectName(QStringLiteral("rodapeDados"));
        const QFont fonteSetas(QLatin1StringView(tema::fonteSetas));
        botaoAnterior_ = new QPushButton(QStringLiteral("\u25C0"));
        botaoAnterior_->setFont(fonteSetas);
        botaoAnterior_->setObjectName(QStringLiteral("botaoPaginaAnterior"));
        botaoAnterior_->setAccessibleName(QStringLiteral("Página anterior"));
        botaoAnterior_->setToolTip(QStringLiteral("Página anterior"));
        botaoAnterior_->setFixedSize(tema::larguraBotaoPagina, tema::alturaBotaoPagina);
        botaoProxima_ = new QPushButton(QStringLiteral("\u25B6"));
        botaoProxima_->setFont(fonteSetas);
        botaoProxima_->setObjectName(QStringLiteral("botaoProximaPagina"));
        botaoProxima_->setAccessibleName(QStringLiteral("Próxima página"));
        botaoProxima_->setToolTip(QStringLiteral("Próxima página"));
        botaoProxima_->setFixedSize(tema::larguraBotaoPagina, tema::alturaBotaoPagina);
        barraRodape->addWidget(rodapeDados_, 1);
        barraRodape->addWidget(botaoAnterior_);
        barraRodape->addWidget(botaoProxima_);

        layout->addWidget(gradeDados_, 1);
        layout->addLayout(barraRodape);
        return aba;
    }

    QWidget* JanelaPrincipal::criarAbaSchema() {
        auto* aba = new QWidget;
        auto* layout = new QVBoxLayout(aba);
        layout->setContentsMargins(0, tema::espacoGrupo, 0, 0);
        layout->setSpacing(tema::espacoGrupo);

        modeloSchema_ = new ModeloPaginaTabela(this);
        gradeSchema_ = new QTableView;
        gradeSchema_->setObjectName(QStringLiteral("gradeSchema"));
        gradeSchema_->setAccessibleName(QStringLiteral("Estrutura da tabela"));
        gradeSchema_->setModel(modeloSchema_);
        configurarGradePadrao(gradeSchema_);
        gradeSchema_->setStyleSheet(QStringLiteral(
            "QTableView::item { padding: 0 11px; }"
            "QHeaderView::section { padding: 3px 14px; }"));
        layout->addWidget(gradeSchema_, 1);
        return aba;
    }

    QWidget* JanelaPrincipal::criarAbaSql() {
        auto* aba = new QWidget;
        auto* layout = new QVBoxLayout(aba);
        layout->setContentsMargins(0, tema::espacoGrupo, 0, 0);
        layout->setSpacing(tema::espacoGrupo);

        editorSql_ = new QPlainTextEdit;
        editorSql_->setObjectName(QStringLiteral("editorSql"));
        editorSql_->setAccessibleName(QStringLiteral("Editor de consulta SQL"));
        editorSql_->setPlaceholderText(
            QStringLiteral("SELECT * FROM tabela LIMIT 100   (somente leitura; Ctrl+Enter executa)"));
        editorSql_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        editorSql_->setMaximumHeight(150);

        auto* barraSql = new QHBoxLayout;
        barraSql->setSpacing(tema::espacoGrupo);
        botaoExecutarSql_ = new QPushButton(QStringLiteral("Executar SQL"));
        botaoExecutarSql_->setObjectName(QStringLiteral("botaoExecutarSql"));
        botaoExecutarSql_->setFixedHeight(tema::alturaControle);
        botaoExecutarSql_->setMinimumWidth(tema::larguraBotaoComum());
        botaoExecutarSql_->setEnabled(false);
        rodapeSql_ = new RotuloElidido;
        barraSql->addWidget(botaoExecutarSql_);
        barraSql->addWidget(rodapeSql_, 1);

        modeloSql_ = new ModeloPaginaTabela(this);
        gradeSql_ = new QTableView;
        gradeSql_->setObjectName(QStringLiteral("gradeSql"));
        gradeSql_->setAccessibleName(QStringLiteral("Resultado SQL"));
        gradeSql_->setModel(modeloSql_);
        configurarGradePadrao(gradeSql_);

        layout->addWidget(editorSql_);
        layout->addLayout(barraSql);
        layout->addWidget(gradeSql_, 1);

        auto* atalhoRet = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Return")), editorSql_,
                                        nullptr, nullptr, Qt::WidgetShortcut);
        connect(atalhoRet, &QShortcut::activated, this, &JanelaPrincipal::executarConsultaSql);
        auto* atalhoEnt = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Enter")), editorSql_,
                                        nullptr, nullptr, Qt::WidgetShortcut);
        connect(atalhoEnt, &QShortcut::activated, this, &JanelaPrincipal::executarConsultaSql);
        return aba;
    }

    void JanelaPrincipal::conectarSinais() {
        connect(botaoAbrir_, &QPushButton::clicked, this, &JanelaPrincipal::escolherArquivo);
        connect(botaoCancelar_, &QToolButton::clicked, this, &JanelaPrincipal::cancelarTrabalho);
        connect(botaoLogStatus_, &QToolButton::toggled, this,
                &JanelaPrincipal::definirVisibilidadeLog);
        connect(caminho_, &QLineEdit::returnPressed, this,
                [this] { abrirBanco(caminho_->text().trimmed()); });

        connect(filtroTabelas_, &QLineEdit::textChanged, this, [this](const QString& txt) {
            // Hiding the open table in the list neither closes it nor opens its neighbor.
            sincronizandoLista_ = true;
            proxyTabelas_->setFilterRegularExpression(filtroMultiPalavraRegex(txt));
            sincronizandoLista_ = false;
            marcarNaLista(tabelaAtual_);
        });
        connect(listaTabelas_->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
                [this](const QModelIndex& atual) {
                    if (!sincronizandoLista_ && atual.isValid()) {
                        abrirTabela(atual.data(ModeloListaTabelas::NomeTabelaRole).toString());
                    }
                });
        connect(listaTabelas_->selectionModel(), &QItemSelectionModel::selectionChanged, this,
                [this](const QItemSelection& selecionados, const QItemSelection&) {
                    // UI Automation selects a row without making it current: follow the selection.
                    const QModelIndexList linhas = selecionados.indexes();
                    if (!sincronizandoLista_ && !linhas.isEmpty()) {
                        listaTabelas_->setCurrentIndex(linhas.first().siblingAtColumn(0));
                    }
                });

        connect(buscaDados_, &QLineEdit::textChanged, this, [this] { timerBusca_->start(); });
        connect(timerBusca_, &QTimer::timeout, this, [this] {
            deslocamentoAtual_ = 0;
            solicitarPaginaAtual();
        });
        connect(seletorLinhas_, &QComboBox::currentIndexChanged, this, [this](int indice) {
            if (indice >= 0 && indice < acoesLinhas_.size()) {
                acoesLinhas_.at(indice)->setChecked(true);
            }
            deslocamentoAtual_ = 0;
            solicitarPaginaAtual();
        });
        connect(botaoAnterior_, &QPushButton::clicked, this, [this] {
            const int lim = seletorLinhas_->currentData().toInt();
            deslocamentoAtual_ = std::max<qint64>(0, deslocamentoAtual_ - lim);
            solicitarPaginaAtual();
        });
        connect(botaoProxima_, &QPushButton::clicked, this, [this] {
            const int lim = seletorLinhas_->currentData().toInt();
            if (deslocamentoAtual_ + lim < totalFiltradoAtual_) {
                deslocamentoAtual_ += lim;
                solicitarPaginaAtual();
            }
        });
        connect(botaoLimparFiltros_, &QPushButton::clicked, this,
                &JanelaPrincipal::limparFiltrosAtivos);

        connect(gradeDados_->horizontalHeader(), &QHeaderView::sectionClicked, this,
                &JanelaPrincipal::aoCabecalhoClicado);
        connect(gradeDados_, &QTableView::customContextMenuRequested, this,
                &JanelaPrincipal::abrirMenuCelula);
        connect(botaoExecutarSql_, &QPushButton::clicked, this,
                &JanelaPrincipal::executarConsultaSql);
        connect(editorSql_, &QPlainTextEdit::textChanged, this,
                &JanelaPrincipal::atualizarAcoesSql);
        connect(painelTermos_, &PainelPesquisaAvancada::etapasPesquisaSolicitada, this,
                [this](const QList<EtapaPesquisaTermos>& etapas, const QString& tabelaRestrita) {
                    controlador_.pesquisarEtapasTermos(etapas, tabelaRestrita);
                });
        connect(painelTermos_, &PainelPesquisaAvancada::pesquisaCancelada, this,
                [this] { controlador_.cancelarPesquisaTermos(); });
        connect(painelTermos_, &PainelPesquisaAvancada::exportacaoTabelaSolicitada, this,
                &JanelaPrincipal::exportarTermosTabela);
        connect(painelTermos_, &PainelPesquisaAvancada::exportacaoCsvSolicitada, this,
                &JanelaPrincipal::exportarTermosCsv);
        connect(painelTermos_, &PainelPesquisaAvancada::exportacaoMultiplasPaginasSolicitada, this,
                &JanelaPrincipal::exportarTermosMultiplasPaginas);

        // Async signals from worker controller.
        connect(&controlador_, &ControladorBanco::progressoConversao, this,
                &JanelaPrincipal::aoProgressoConversao);
        connect(&controlador_, &ControladorBanco::progressoExportacao, this,
                &JanelaPrincipal::aoProgressoExportacao);
        connect(&controlador_, &ControladorBanco::origemBancoAtualizada, this,
                &JanelaPrincipal::aoOrigemBancoAtualizada);
        connect(&controlador_, &ControladorBanco::motorAberto, this,
                &JanelaPrincipal::aoMotorAberto);
        connect(&controlador_, &ControladorBanco::bancoAberto, this,
                &JanelaPrincipal::aoBancoAberto);
        connect(&controlador_, &ControladorBanco::erroBanco, this, &JanelaPrincipal::aoErroBanco);
        connect(&controlador_, &ControladorBanco::contagemAtualizada, this,
                &JanelaPrincipal::aoContagemAtualizada);
        connect(&controlador_, &ControladorBanco::contagensConcluidas, this,
                &JanelaPrincipal::aoContagensConcluidas);
        connect(&controlador_, &ControladorBanco::paginaCarregada, this,
                &JanelaPrincipal::aoPaginaCarregada);
        connect(&controlador_, &ControladorBanco::erroPagina, this, &JanelaPrincipal::aoErroPagina);
        connect(&controlador_, &ControladorBanco::esquemaCarregado, this,
                &JanelaPrincipal::aoEsquemaCarregado);
        connect(&controlador_, &ControladorBanco::erroEsquema, this,
                &JanelaPrincipal::aoErroEsquema);
        connect(&controlador_, &ControladorBanco::sqlExecutado, this,
                &JanelaPrincipal::aoSqlExecutado);
        connect(&controlador_, &ControladorBanco::erroSql, this, &JanelaPrincipal::aoErroSql);
        connect(&controlador_, &ControladorBanco::termosPesquisados, this,
                &JanelaPrincipal::aoTermosPesquisados);
        connect(&controlador_, &ControladorBanco::exportacaoConcluida, this,
                &JanelaPrincipal::aoExportacaoConcluida);
        connect(&controlador_, &ControladorBanco::copiaSqliteSalva, this,
                &JanelaPrincipal::aoCopiaSqliteSalva);
    }

    void JanelaPrincipal::closeEvent(QCloseEvent* evento) {
        if (fecharAposSalvar_) {
            mensagemStatus_->setText(QStringLiteral("Aguarde a conclusão do salvamento."));
            evento->ignore();
            return;
        }
        if (exportacaoEmAndamento_) {
            const QString texto =
                QStringLiteral("Sair cancela a exportação de %1.").arg(destinoEmAndamento_);
            if (perguntar(QStringLiteral("Exportação em andamento"), texto,
                          {QStringLiteral("Voltar"), QStringLiteral("Sair")}, 0, 0) != 1) {
                evento->ignore();
                return;
            }
            controlador_.cancelarExportacao();
        }
        // Only the exit asks about the converted Access file; canceling the save dialog asks again.
        while (conversaoNaoSalva_) {
            const int resposta = perguntar(
                QStringLiteral("Banco não salvo"),
                QStringLiteral("Salvar o SQLite convertido de %1 antes de sair?")
                    .arg(QFileInfo(caminhoAtual_).completeBaseName()),
                {QStringLiteral("Salvar"), QStringLiteral("Voltar"), QStringLiteral("Sair")}, 2, 1);
            if (resposta == 2) {
                break;
            }
            fecharAposSalvar_ = resposta == 0 && salvarBanco();
            if (resposta == 1 || fecharAposSalvar_) {
                evento->ignore();
                return;
            }
        }
        evento->accept();
    }

    bool JanelaPrincipal::encerrarTrabalho(std::chrono::milliseconds prazo) {
        return controlador_.encerrar(QDeadlineTimer(prazo));
    }

    void JanelaPrincipal::resizeEvent(QResizeEvent* evento) {
        QMainWindow::resizeEvent(evento);
        divisorLista_->widget(0)->setMaximumWidth(width() * tema::porcentoMaxArrastePainel / 100);
        ajustarLarguraLista();
    }

    // As wide as the longest name, from 262 px to 35% of the window, until the user drags the divider.
    void JanelaPrincipal::ajustarLarguraLista() {
        if (listaArrastada_) {
            return;
        }
        const int maximo = std::max(tema::larguraPainelTabelas, width() * tema::porcentoMaxPainelTabelas / 100);
        const int largura = std::clamp(listaTabelas_->larguraNecessaria(), tema::larguraPainelTabelas, maximo);
        divisorLista_->setSizes({largura, divisorLista_->width() - largura - divisorLista_->handleWidth()});
    }

    void JanelaPrincipal::dragEnterEvent(QDragEnterEvent* evento) {
        if (!trabalhando() && evento->mimeData()->hasUrls() &&
            !evento->mimeData()->urls().isEmpty()) {
            evento->acceptProposedAction();
        }
    }

    void JanelaPrincipal::dropEvent(QDropEvent* evento) {
        const QList<QUrl> urls = evento->mimeData()->urls();
        if (!urls.isEmpty() && urls.first().isLocalFile()) {
            abrirBanco(urls.first().toLocalFile());
        }
    }

    int JanelaPrincipal::perguntar(const QString& titulo, const QString& texto,
                                   const QStringList& botoes, int padrao, int escape) {
        QMessageBox caixa(QMessageBox::NoIcon, titulo, texto, QMessageBox::NoButton, this);
        caixa.setTextFormat(Qt::PlainText);
        QList<QPushButton*> criados;
        int largura = tema::larguraBotaoComum();
        for (const QString& rotulo : botoes) {
            criados.append(caixa.addButton(rotulo, QMessageBox::ActionRole));
            largura = std::max(largura, fontMetrics().horizontalAdvance(rotulo) + 2 * tema::respiroBotaoX);
        }
        for (QPushButton* botao : criados) {
            botao->setFixedSize(largura, tema::alturaControle);
        }
        caixa.layout()->setContentsMargins(tema::margemCaixa, tema::margemCaixa, tema::margemCaixa,
                                           tema::margemCaixa);
        caixa.setDefaultButton(criados.at(padrao));
        caixa.setEscapeButton(criados.at(escape));
        caixa.exec();
        for (int i = 0; i < criados.size(); ++i) {
            if (caixa.clickedButton() == criados.at(i)) {
                return i;
            }
        }
        return escape;
    }

    void JanelaPrincipal::escolherArquivo() {
        const QString downloads =
            QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        const QString arquivo = QFileDialog::getOpenFileName(
            this, QStringLiteral("Abrir banco de dados"),
            QFileInfo(downloads).isDir() ? downloads : QDir::homePath(),
            QStringLiteral(
                "Bancos suportados (*.accdb *.mdb *.duckdb *.ddb *.sqlite *.sqlite3 *.db *.db3);;"
                "Access (*.accdb *.mdb);;"
                "DuckDB (*.duckdb *.ddb);;"
                "SQLite (*.sqlite *.sqlite3 *.db *.db3);;"
                "Todos os arquivos (*)"));
        if (!arquivo.isEmpty()) {
            abrirBanco(arquivo);
        }
    }

    bool JanelaPrincipal::trabalhando() const {
        return aberturaEmAndamento_ || exportacaoEmAndamento_;
    }

    void JanelaPrincipal::abrirBanco(const QString& caminho) {
        if (caminho.isEmpty() || trabalhando()) {
            return;
        }
        aberturaEmAndamento_ = true;
        caminho_->setText(QDir::toNativeSeparators(caminho));
        atualizarAcoesExportacao();
        mensagemStatus_->setText(QStringLiteral("Abrindo %1...").arg(caminho));
        painelLog_->registrar(QStringLiteral("INFO"), QStringLiteral("Abrindo %1").arg(caminho));
        controlador_.abrirBanco(caminho);
    }

    void JanelaPrincipal::cancelarTrabalho() {
        if (exportacaoEmAndamento_) {
            exportacaoCancelada_ = true;
            mensagemStatus_->setText(QStringLiteral("Cancelando..."));
            controlador_.cancelarExportacao();
            return;
        }
        if (!aberturaEmAndamento_) {
            return;
        }
        const QString texto = QStringLiteral("Abertura cancelada: %1")
                                  .arg(QFileInfo(caminho_->text()).fileName());
        controlador_.cancelarAbertura();
        retomarBancoAnterior(texto, QStringLiteral("AVISO"));
    }

    void JanelaPrincipal::retomarBancoAnterior(const QString& mensagem, const QString& nivel) {
        aberturaEmAndamento_ = false;
        atualizarAcoesExportacao();
        if (!caminhoAtual_.isEmpty()) {
            // What the previous file was still loading ended with the failed or canceled open.
            caminho_->setText(QDir::toNativeSeparators(caminhoAtual_));
            solicitarPaginaAtual();
            if (!tabelaAtual_.isEmpty()) {
                controlador_.carregarEsquema(tabelaAtual_);
            }
        }
        mensagemStatus_->setText(mensagem);
        painelLog_->registrar(nivel, mensagem);
    }

    void JanelaPrincipal::reabrirBanco() {
        abrirBanco(caminhoAtual_);
    }

    void JanelaPrincipal::fecharBanco() {
        if (trabalhando()) {
            return;
        }
        registrarDescarte();
        controlador_.fecharBanco();
        caminhoAtual_.clear();
        descricaoMotor_.clear();
        conversaoNaoSalva_ = false;
        limparVista();
        modeloTabelas_->limpar();
        painelTermos_->definirBancoAberto(false);
        atualizarAcoesSql();
        atualizarBarraFiltros();
        atualizarControlesPaginacao();
        atualizarAcoesExportacao();
        atualizarDicaFiltro();
        atualizarTituloJanela();
        caminho_->clear();
        rotuloMotorStatus_->clear();
        mensagemStatus_->setText(QStringLiteral("Banco fechado."));
        painelLog_->registrar(QStringLiteral("INFO"), QStringLiteral("Banco fechado."));
    }

    void JanelaPrincipal::registrarDescarte() {
        if (conversaoNaoSalva_) {
            painelLog_->registrar(QStringLiteral("INFO"),
                                  QStringLiteral("SQLite convertido de %1 descartado")
                                      .arg(QFileInfo(caminhoAtual_).fileName()));
        }
    }

    void JanelaPrincipal::limparVista() {
        tabelaAtual_.clear();
        sqlEmExecucao_.clear();
        ultimaSqlExecutada_.clear();
        colunaOrdem_.clear();
        ordemDesc_ = false;
        deslocamentoAtual_ = 0;
        totalFiltradoAtual_ = 0;
        filtrosAtivos_.clear();
        modeloDados_->limpar();
        modeloSchema_->limpar();
        modeloSql_->limpar();
        painelTermos_->definirTabelaAtual({});
        rodapeDados_->clear();
        rodapeSql_->clear();
    }

    QString JanelaPrincipal::pedirDestino(const QString& titulo, const QString& nomeSugerido,
                                          const QString& filtros, const QString& extPadrao) {
        // The save dialog starts in the folder of the open file, as in the other stacks.
        const QString sugestao = QFileInfo(caminhoAtual_).absoluteDir().filePath(nomeSugerido);
        QString filtroEscolhido;
        const QString escolhido =
            QFileDialog::getSaveFileName(this, titulo, sugestao, filtros, &filtroEscolhido);
        return confirmarDestinoNormalizado(this, escolhido, filtroEscolhido, extPadrao);
    }

    void JanelaPrincipal::iniciarExportacao(const QString& destino, const QString& mensagem) {
        exportacaoEmAndamento_ = true;
        exportacaoCancelada_ = false;
        destinoEmAndamento_ = QFileInfo(destino).fileName();
        atualizarAcoesExportacao();
        mensagemStatus_->setText(mensagem);
    }

    bool JanelaPrincipal::salvarBanco() {
        if (caminhoAtual_.isEmpty() || trabalhando()) {
            return false;
        }
        const QString destino =
            pedirDestino(QStringLiteral("Salvar banco como"),
                         QFileInfo(caminhoAtual_).completeBaseName() + QStringLiteral(".sqlite"),
                         QStringLiteral("SQLite (*.sqlite *.db);;"
                                        "DuckDB (*.duckdb);;"
                                        "Excel (*.xlsx);;"
                                        "Todos os arquivos (*)"));
        if (destino.isEmpty()) {
            return false;
        }
        iniciarExportacao(destino, QStringLiteral("Salvando banco em %1...").arg(destino));
        controlador_.salvarCopiaSqlite(destino);
        return true;
    }

    void JanelaPrincipal::exportarTabelaAtualCsv() {
        if (tabelaAtual_.isEmpty() || trabalhando()) {
            return;
        }
        ConsultaPagina consulta = montarConsultaAtual();
        if (!consulta.busca.trimmed().isEmpty() || !consulta.filtros.isEmpty()) {
            const QString n = formatarNumeroMilhar(totalFiltradoAtual_);
            const bool uma = totalFiltradoAtual_ == 1;
            const int resposta = perguntar(
                QStringLiteral("Exportar"),
                (uma ? QStringLiteral("Exportar a tabela inteira ou só a %1 linha encontrada?")
                     : QStringLiteral("Exportar a tabela inteira ou só as %1 linhas encontradas?"))
                    .arg(n),
                {QStringLiteral("Tabela inteira"),
                 (uma ? QStringLiteral("Só a %1 linha encontrada")
                      : QStringLiteral("Só as %1 linhas encontradas"))
                     .arg(n),
                 QStringLiteral("Cancelar")},
                0, 2);
            if (resposta == 2) {
                return;
            }
            if (resposta == 0) {
                consulta.busca.clear();
                consulta.filtros.clear();
            }
        }
        const QString destino = pedirDestino(QStringLiteral("Exportar tabela atual"),
                                             nomesArquivosCsv({tabelaAtual_}).constFirst(),
                                             QString::fromUtf8(kFiltrosTabela));
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino,
                          QStringLiteral("Exportando %1 para %2...").arg(tabelaAtual_, destino));
        controlador_.exportarTabelaCsv(consulta, destino);
    }

    void JanelaPrincipal::exportarSqlAtualCsv() {
        const QString sql = ultimaSqlExecutada_.trimmed();
        if (caminhoAtual_.isEmpty() || sql.isEmpty() || trabalhando()) {
            return;
        }
        const QString destino =
            pedirDestino(QStringLiteral("Exportar resultado SQL"), QStringLiteral("consulta.csv"),
                         QString::fromUtf8(kFiltrosTabela));
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino, QStringLiteral("Exportando resultado SQL..."));
        controlador_.exportarSqlCsv(sql, destino);
    }

    void JanelaPrincipal::exportarBanco(const QString& formato, const QString& extensao) {
        if (caminhoAtual_.isEmpty() || trabalhando()) {
            return;
        }
        const QString destino = pedirDestino(
            QStringLiteral("Exportar banco inteiro para %1").arg(formato),
            QFileInfo(caminhoAtual_).completeBaseName() + QLatin1Char('.') + extensao,
            QStringLiteral("%1 (*.%2);;Todos os arquivos (*)").arg(formato, extensao), extensao);
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino,
                          QStringLiteral("Exportando banco para %1: %2...").arg(formato, destino));
        controlador_.exportarBancoArquivo(destino);
    }

    void JanelaPrincipal::exportarBancoPastaCsvMenu() {
        if (caminhoAtual_.isEmpty() || trabalhando()) {
            return;
        }
        const QString pasta = QFileDialog::getExistingDirectory(
            this, QStringLiteral("Escolher pasta para os arquivos CSV"),
            QFileInfo(caminhoAtual_).absolutePath());
        if (pasta.isEmpty()) {
            return;
        }
        QStringList tabelas;
        for (const EntradaCatalogo& entrada : modeloTabelas_->entradas()) {
            tabelas.append(entrada.nome);
        }
        const QStringList arquivos = nomesArquivosCsv(tabelas);
        const auto existentes =
            std::count_if(arquivos.cbegin(), arquivos.cend(), [&pasta](const QString& nome) {
                return QFileInfo::exists(QDir(pasta).filePath(nome));
            });
        if (existentes > 0 &&
            perguntar(QStringLiteral("Exportar"),
                      existentes == 1
                          ? QStringLiteral("1 arquivo já existe nesta pasta. Substituir?")
                          : QStringLiteral("%1 arquivos já existem nesta pasta. Substituir?")
                                .arg(existentes),
                      {QStringLiteral("Sim"), QStringLiteral("Não")}, 1, 1) != 0) {
            return;
        }
        iniciarExportacao(pasta,
                          QStringLiteral("Exportando todas as tabelas para %1...").arg(pasta));
        controlador_.exportarBancoPastaCsv(pasta);
    }

    void JanelaPrincipal::exportarTermosTabela(const QString& tabela) {
        const QString destino = pedirDestinoTermos(tabela);
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino, QStringLiteral("Exportando resultado da pesquisa..."));
        controlador_.exportarTermosTabela(painelTermos_->etapasAtivas(), tabela, destino);
    }

    void JanelaPrincipal::exportarTermosCsv(const PaginaDados& pagina) {
        const QString destino =
            pagina.colunas.isEmpty() ? QString() : pedirDestinoTermos(pagina.tabela);
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino, QStringLiteral("Exportando resultado da pesquisa..."));
        controlador_.exportarPaginaCsv(pagina, destino);
    }

    QString JanelaPrincipal::pedirDestinoTermos(const QString& tabela) {
        if (trabalhando()) {
            return {};
        }
        const QString base = tabela.isEmpty() ? QStringLiteral("pesquisa") : tabela;
        return pedirDestino(QStringLiteral("Exportar Pesquisa Avançada"),
                            nomesArquivosCsv({base + QStringLiteral("_termos")}).constFirst(),
                            QString::fromUtf8(kFiltrosTabela));
    }

    void JanelaPrincipal::exportarTermosMultiplasPaginas(
        const QList<QPair<QString, PaginaDados>>& abas) {
        if (abas.isEmpty() || trabalhando()) {
            return;
        }
        const QString destino =
            pedirDestino(QStringLiteral("Exportar marcadas (%1 tabelas)").arg(abas.size()),
                         QFileInfo(caminhoAtual_).completeBaseName() +
                             QStringLiteral("_marcadas.xlsx"),
                         QStringLiteral("Excel (*.xlsx);;"
                                        "DuckDB (*.duckdb);;"
                                        "SQLite (*.sqlite *.db);;"
                                        "Todos os arquivos (*)"));
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino,
                          QStringLiteral("Exportando %1 tabelas marcadas...").arg(abas.size()));
        controlador_.exportarPaginasXlsx(abas, destino);
    }

    void JanelaPrincipal::alternarTema(bool escuro) {
        temaEscuro_ = tema::aplicar(*qApp, escuro ? tema::Modo::Escuro : tema::Modo::Claro);
    }

    void JanelaPrincipal::definirVisibilidadeLog(bool visivel) {
        if (painelLog_) {
            painelLog_->setVisible(visivel);
        }
        if (acaoToggleLog_ && acaoToggleLog_->isChecked() != visivel) {
            acaoToggleLog_->setChecked(visivel);
        }
        if (botaoLogStatus_) {
            if (botaoLogStatus_->isChecked() != visivel) {
                botaoLogStatus_->setChecked(visivel);
            }
        }
    }

    bool JanelaPrincipal::obterSelecaoGradeAtiva(const ModeloPaginaTabela** modelo,
                                                 QModelIndex* indice) const {
        const int aba = abas_->currentIndex();
        if (aba == 3) {
            return painelTermos_ && painelTermos_->obterSelecaoResultado(modelo, indice);
        }
        const QTableView* grade = nullptr;
        const ModeloPaginaTabela* alvo = nullptr;
        if (aba == 0) {
            grade = gradeDados_;
            alvo = modeloDados_;
        } else if (aba == 1) {
            grade = gradeSchema_;
            alvo = modeloSchema_;
        } else if (aba == 2) {
            grade = gradeSql_;
            alvo = modeloSql_;
        }
        if (!grade || !alvo) {
            return false;
        }
        const QModelIndex idx = grade->currentIndex();
        if (!idx.isValid()) {
            return false;
        }
        if (modelo) {
            *modelo = alvo;
        }
        if (indice) {
            *indice = idx;
        }
        return true;
    }

    void JanelaPrincipal::copiarCelulaAtiva() const {
        if (QWidget* foco = QApplication::focusWidget()) {
            if (auto* ed = qobject_cast<QLineEdit*>(foco)) {
                if (ed->hasSelectedText()) {
                    ed->copy();
                }
                return;
            }
            if (auto* pe = qobject_cast<QPlainTextEdit*>(foco)) {
                if (pe->textCursor().hasSelection()) {
                    pe->copy();
                }
                return;
            }
        }
        const ModeloPaginaTabela* modelo = nullptr;
        QModelIndex idx;
        if (!obterSelecaoGradeAtiva(&modelo, &idx) || !modelo) {
            return;
        }
        const int colDados = modelo->colunaMarcaHabilitada() ? (idx.column() - 1) : idx.column();
        if (colDados < 0) {
            return;
        }
        if (QClipboard* cb = QApplication::clipboard()) {
            cb->setText(modelo->textoCelulaBruto(idx.row(), colDados));
        }
    }

    void JanelaPrincipal::copiarLinhaAtiva(bool comCabecalho) const {
        const ModeloPaginaTabela* modelo = nullptr;
        QModelIndex idx;
        if (!obterSelecaoGradeAtiva(&modelo, &idx) || !modelo) {
            return;
        }
        QString texto = modelo->linhaComoTsv(idx.row());
        if (comCabecalho) {
            texto = modelo->cabecalhoComoTsv() + QLatin1Char('\n') + texto;
        }
        if (QClipboard* cb = QApplication::clipboard()) {
            cb->setText(texto);
        }
    }

    void JanelaPrincipal::focarBuscaDados() {
        abas_->setCurrentIndex(0);
        buscaDados_->setFocus();
        buscaDados_->selectAll();
    }

    void JanelaPrincipal::limparFiltrosAtivos() {
        if (filtrosAtivos_.isEmpty()) {
            return;
        }
        filtrosAtivos_.clear();
        deslocamentoAtual_ = 0;
        atualizarBarraFiltros();
        solicitarPaginaAtual();
    }

    void JanelaPrincipal::mostrarSobre() {
        if (dialogoSobre_) {
            dialogoSobre_->raise();
            dialogoSobre_->activateWindow();
            return;
        }
        auto* dialogo = new QDialog(this);
        dialogoSobre_ = dialogo;
        dialogo->setObjectName(QStringLiteral("dialogoSobre"));
        dialogo->setAttribute(Qt::WA_DeleteOnClose);
        dialogo->setWindowTitle(QStringLiteral("Sobre mdb2sql"));
        dialogo->setMinimumWidth(tema::larguraMinDialogoSobre);

        auto* raiz = new QVBoxLayout(dialogo);
        raiz->setContentsMargins(tema::margemLateral, tema::margemLateral, tema::margemLateral,
                                 tema::margemLateral);
        raiz->setSpacing(tema::espacoGrupo);

        auto* cab = new QHBoxLayout;
        cab->setSpacing(tema::espacoBarraFluxoH);
        auto* iconeLbl = new QLabel;
        QIcon icone = QApplication::windowIcon();
        if (icone.isNull()) {
            icone = QIcon(QStringLiteral(":/recursos/mdb2sql.png"));
        }
        iconeLbl->setPixmap(icone.pixmap(tema::tamanhoIconeSobre, tema::tamanhoIconeSobre));
        iconeLbl->setFixedSize(tema::tamanhoIconeSobre, tema::tamanhoIconeSobre);

        const QString ver = QCoreApplication::applicationVersion();
        auto* info = new QVBoxLayout;
        info->setSpacing(tema::espacoMinimo);
        auto* titulo = new QLabel(QStringLiteral("mdb2sql %1 — C++ + Qt 6").arg(ver));
        QFont fonteTitulo = titulo->font();
        fonteTitulo.setBold(true);
        titulo->setFont(fonteTitulo);
        auto* desc = new QLabel(
            QStringLiteral("Visualizador somente leitura e exportador para Access (.accdb/.mdb), "
                           "SQLite e DuckDB."));
        desc->setWordWrap(true);
        info->addWidget(titulo);
        info->addWidget(desc);
        const QStringList linhas = {
            QStringLiteral("Versão %1 - commit %2").arg(ver, QStringLiteral(MDB2SQL_COMMIT)),
            QStringLiteral("Autor: Mauricio Menon"),
            QStringLiteral("Licença: GPLv2"),
        };
        for (const QString& linha : linhas) {
            info->addWidget(new QLabel(linha));
        }

        cab->addWidget(iconeLbl, 0, Qt::AlignTop);
        cab->addLayout(info, 1);
        raiz->addLayout(cab);

        auto* botoes = new QHBoxLayout;
        botoes->setSpacing(tema::espacoGrupo);
        auto* btnGh = new QPushButton(QStringLiteral("GitHub"));
        btnGh->setObjectName(QStringLiteral("botaoSobreGitHub"));
        connect(btnGh, &QPushButton::clicked, dialogo, [] {
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/mauriciomenon/mdb2sql")));
        });
        auto* btnGl = new QPushButton(QStringLiteral("GitLab"));
        btnGl->setObjectName(QStringLiteral("botaoSobreGitLab"));
        connect(btnGl, &QPushButton::clicked, dialogo, [] {
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://gitlab.com/mauricio.menon/mdb2sql")));
        });
        auto* btnFechar = new QPushButton(QStringLiteral("Fechar"));
        btnFechar->setObjectName(QStringLiteral("botaoFecharSobre"));
        btnFechar->setDefault(true);
        connect(btnFechar, &QPushButton::clicked, dialogo, &QDialog::accept);
        botoes->addWidget(btnGh);
        botoes->addWidget(btnGl);
        botoes->addStretch(1);
        botoes->addWidget(btnFechar);
        raiz->addLayout(botoes);

        dialogo->show();
        dialogo->raise();
        dialogo->activateWindow();
    }

    void JanelaPrincipal::aoProgressoConversao(int atual, int total, const QString& tabela) {
        mensagemStatus_->setText(
            QStringLiteral("Convertendo Access (%1/%2): %3...").arg(atual).arg(total).arg(tabela));
    }

    void JanelaPrincipal::aoProgressoExportacao(int atual, int total, const QString& item) {
        mensagemStatus_->setText(
            QStringLiteral("Exportando (%1/%2): %3...").arg(atual).arg(total).arg(item));
    }

    void JanelaPrincipal::aoOrigemBancoAtualizada(bool ehConvertido, const QString& caminhoEfetivo) {
        registrarDescarte(); // the converted file of the previous database is gone
        conversaoNaoSalva_ = ehConvertido;
        if (ehConvertido) {
            painelLog_->registrar(
                QStringLiteral("INFO"),
                QStringLiteral("Banco Access convertido em temporário: %1").arg(caminhoEfetivo));
        }
    }

    void JanelaPrincipal::aoMotorAberto(const QString& descricaoMotor) {
        descricaoMotor_ = descricaoMotor;
        if (descricaoMotor.isEmpty()) {
            rotuloMotorStatus_->clear();
        } else if (conversaoNaoSalva_) {
            rotuloMotorStatus_->setText(
                QStringLiteral("Aberto via %1, convertido para SQLite").arg(descricaoMotor));
        } else {
            rotuloMotorStatus_->setText(QStringLiteral("Aberto via %1").arg(descricaoMotor));
        }
        painelLog_->registrar(QStringLiteral("INFO"),
                              QStringLiteral("Motor ativo: %1").arg(descricaoMotor));
        atualizarTituloJanela();
    }

    void JanelaPrincipal::aoBancoAberto(const QString& caminho,
                                        const QList<EntradaCatalogo>& entradas) {
        const bool mesmoBanco = mesmoCaminho(caminhoAtual_, caminho);
        // F5 keeps the table, its filters and its order; the page goes back to the first.
        const QString tabelaAnterior = mesmoBanco ? tabelaAtual_ : QString();
        const QList<FiltroValor> filtrosAnteriores = filtrosAtivos_;
        const QString ordemAnterior = colunaOrdem_;
        const bool ordemDescAnterior = ordemDesc_;
        caminhoAtual_ = caminho;
        aberturaEmAndamento_ = false;
        limparVista();
        if (!mesmoBanco) {
            filtroTabelas_->clear();
            buscaDados_->blockSignals(true);
            buscaDados_->clear();
            buscaDados_->blockSignals(false);
            timerBusca_->stop();
        }
        painelTermos_->limpar();
        painelTermos_->definirBancoAberto(true);

        modeloTabelas_->definirEntradas(entradas);
        int nomeMaisLongo = 0;
        for (const EntradaCatalogo& e : entradas) {
            nomeMaisLongo = std::max(nomeMaisLongo, listaTabelas_->fontMetrics().horizontalAdvance(e.nome));
        }
        listaTabelas_->definirNomeMaisLongo(nomeMaisLongo + tema::respiroNomeTabela);
        listaArrastada_ = listaArrastada_ && mesmoBanco;
        ajustarLarguraLista();
        atualizarAcoesSql();
        atualizarBarraFiltros();
        atualizarAcoesExportacao();
        atualizarDicaFiltro();
        atualizarTituloJanela();

        const QString nomeArq = QFileInfo(caminho).fileName();
        mensagemStatus_->setText(
            QStringLiteral("Aberto: %1 (%2 tabelas, contando linhas...)")
                .arg(nomeArq)
                .arg(entradas.size()));
        painelLog_->registrar(
            QStringLiteral("INFO"),
            QStringLiteral("Aberto %1 (%2 tabelas)").arg(caminho).arg(entradas.size()));
        if (modeloTabelas_->entradaPorNome(tabelaAnterior)) {
            abrirTabela(tabelaAnterior);
            filtrosAtivos_ = filtrosAnteriores;
            colunaOrdem_ = ordemAnterior;
            ordemDesc_ = ordemDescAnterior;
            restaurandoVista_ = true;
            atualizarBarraFiltros();
            solicitarPaginaAtual();
            marcarNaLista(tabelaAnterior);
        } else if (proxyTabelas_->rowCount() > 0) {
            listaTabelas_->setCurrentIndex(proxyTabelas_->index(0, 0));
        }
    }

    void JanelaPrincipal::aoErroBanco(const QString& mensagem) {
        retomarBancoAnterior(QStringLiteral("Não foi possível abrir o arquivo: %1").arg(mensagem),
                             QStringLiteral("ERRO"));
    }

    void JanelaPrincipal::aoContagemAtualizada(const QString& tabela, bool ok, qint64 linhas,
                                               const QString& erro) {
        modeloTabelas_->atualizarContagem(tabela, ok, linhas, erro);
        if (!ok && !erro.isEmpty()) {
            painelLog_->registrar(
                QStringLiteral("AVISO"),
                QStringLiteral("Falha ao contar '%1': %2").arg(tabela, erro));
        }
    }

    void JanelaPrincipal::aoContagensConcluidas() {
        if (!caminhoAtual_.isEmpty() &&
            mensagemStatus_->text().contains(QStringLiteral("contando linhas..."))) {
            mensagemStatus_->setText(textoBancoAberto(caminhoAtual_, modeloTabelas_->rowCount()));
        }
    }

    void JanelaPrincipal::marcarNaLista(const QString& nome) {
        QModelIndex alvo;
        for (int linha = 0; !nome.isEmpty() && linha < proxyTabelas_->rowCount(); ++linha) {
            const QModelIndex idx = proxyTabelas_->index(linha, 0);
            if (idx.data(ModeloListaTabelas::NomeTabelaRole).toString() == nome) {
                alvo = idx;
                break;
            }
        }
        sincronizandoLista_ = true;
        if (alvo.isValid()) {
            listaTabelas_->setCurrentIndex(alvo);
        } else {
            listaTabelas_->selectionModel()->clear();
        }
        sincronizandoLista_ = false;
    }

    void JanelaPrincipal::abrirTabela(const QString& nome) {
        if (nome.isEmpty() || nome == tabelaAtual_) {
            return;
        }
        restaurandoVista_ = false;
        tabelaAtual_ = nome;
        painelTermos_->definirTabelaAtual(tabelaAtual_);
        colunaOrdem_.clear();
        ordemDesc_ = false;
        deslocamentoAtual_ = 0;
        filtrosAtivos_.clear();
        atualizarBarraFiltros();
        atualizarAcoesExportacao();
        solicitarPaginaAtual();
        controlador_.carregarEsquema(tabelaAtual_);
    }

    ConsultaPagina JanelaPrincipal::montarConsultaAtual() const {
        ConsultaPagina req;
        req.tabela = tabelaAtual_;
        req.limite = seletorLinhas_->currentData().toInt();
        if (req.limite <= 0) {
            req.limite = kLimitePaginaPadrao;
        }
        req.deslocamento = deslocamentoAtual_;
        req.busca = buscaDados_->text();
        req.colunaOrdem = colunaOrdem_;
        req.ordemDesc = ordemDesc_;
        req.filtros = filtrosAtivos_;
        return req;
    }

    void JanelaPrincipal::solicitarPaginaAtual() {
        if (tabelaAtual_.isEmpty()) {
            return;
        }
        controlador_.carregarPagina(montarConsultaAtual());
    }

    void JanelaPrincipal::aoPaginaCarregada(const PaginaDados& pagina) {
        totalFiltradoAtual_ = pagina.totalFiltrado;
        deslocamentoAtual_ = pagina.deslocamento;
        restaurandoVista_ = false;
        modeloDados_->definirPagina(pagina);
        tema::ajustarColunasPorTexto(gradeDados_);
        // By name: after F5 the column may be in another place.
        const auto ordenada = static_cast<int>(pagina.colunas.indexOf(colunaOrdem_));
        QHeaderView* cabecalho = gradeDados_->horizontalHeader();
        cabecalho->setSortIndicatorShown(ordenada >= 0);
        cabecalho->setSortIndicator(ordenada,
                                    ordemDesc_ ? Qt::DescendingOrder : Qt::AscendingOrder);
        atualizarControlesPaginacao();

        const qint64 n = pagina.linhas.size();
        if (n == 0) {
            rodapeDados_->setText(QStringLiteral("%1: sem linhas").arg(pagina.tabela));
        } else {
            rodapeDados_->setText(QStringLiteral("%1: linhas %2 a %3 de %4")
                                      .arg(pagina.tabela, formatarNumeroMilhar(deslocamentoAtual_ + 1),
                                           formatarNumeroMilhar(deslocamentoAtual_ + n),
                                           formatarNumeroMilhar(totalFiltradoAtual_)));
        }
    }

    void JanelaPrincipal::aoErroPagina(const QString& tabela, const QString& mensagem) {
        if (std::exchange(restaurandoVista_, false) &&
            (!filtrosAtivos_.isEmpty() || !colunaOrdem_.isEmpty())) {
            // F5 on a file that lost the filtered or sorted column: the table opens without them.
            filtrosAtivos_.clear();
            colunaOrdem_.clear();
            atualizarBarraFiltros();
            solicitarPaginaAtual();
            return;
        }
        modeloDados_->limpar();
        totalFiltradoAtual_ = 0;
        atualizarControlesPaginacao();
        rodapeDados_->setText(QStringLiteral("Erro em %1: %2").arg(tabela, mensagem));
        mensagemStatus_->setText(QStringLiteral("Erro ao ler %1: %2").arg(tabela, mensagem));
    }

    void JanelaPrincipal::aoEsquemaCarregado(const QString& tabela,
                                             const QList<ColunaEsquema>& colunas) {
        const bool temPk = std::any_of(colunas.cbegin(), colunas.cend(),
                                       [](const ColunaEsquema& c) { return c.chavePrimaria > 0; });
        PaginaDados pag;
        pag.tabela = tabela;
        pag.colunas = {QStringLiteral("Coluna"), QStringLiteral("Tipo"),
                       QStringLiteral("Aceita nulo")};
        pag.ehNumerica = {false, false, false};
        if (temPk) {
            pag.colunas.append(QStringLiteral("Chave primária"));
            pag.ehNumerica.append(true);
        }
        for (const ColunaEsquema& c : colunas) {
            QVariantList linha{c.nome, c.tipo,
                               c.naoNulo ? QStringLiteral("Não") : QStringLiteral("Sim")};
            if (temPk) {
                linha.append(c.chavePrimaria > 0 ? QVariant(c.chavePrimaria) : QVariant());
            }
            pag.linhas.append(std::move(linha));
        }
        pag.totalFiltrado = pag.linhas.size();
        modeloSchema_->definirPagina(std::move(pag));
        tema::ajustarColunasPorTexto(gradeSchema_, 0, tema::paddingCelulaSchemaX);
    }

    void JanelaPrincipal::aoErroEsquema(const QString& tabela, const QString& mensagem) {
        modeloSchema_->limpar();
        mensagemStatus_->setText(QStringLiteral("Schema %1: %2").arg(tabela, mensagem));
    }

    void JanelaPrincipal::executarConsultaSql() {
        const QString sql = editorSql_->toPlainText().trimmed();
        if (caminhoAtual_.isEmpty() || sql.isEmpty()) {
            return;
        }
        sqlEmExecucao_ = sql;
        rodapeSql_->setText(QStringLiteral("Executando..."));
        controlador_.executarSql(sql, limiteLinhasSql);
    }

    void JanelaPrincipal::aoSqlExecutado(const PaginaDados& pagina, qint64 duracaoMs) {
        ultimaSqlExecutada_ = sqlEmExecucao_;
        atualizarAcoesExportacao();
        const qint64 n = pagina.linhas.size();
        const bool trunc = pagina.truncado;
        modeloSql_->definirPagina(pagina);
        tema::ajustarColunasPorTexto(gradeSql_);
        rodapeSql_->setText(trunc ? QStringLiteral("%1 linhas (limite atingido) em %2 ms")
                                        .arg(formatarNumeroMilhar(n), formatarNumeroMilhar(duracaoMs))
                                  : QStringLiteral("%1 linhas em %2 ms")
                                        .arg(formatarNumeroMilhar(n), formatarNumeroMilhar(duracaoMs)));
    }

    void JanelaPrincipal::aoErroSql(const QString& mensagem) {
        ultimaSqlExecutada_.clear();
        atualizarAcoesExportacao();
        modeloSql_->limpar();
        rodapeSql_->setText(QStringLiteral("Erro: %1").arg(mensagem));
        mensagemStatus_->setText(QStringLiteral("SQL: %1").arg(mensagem));
        painelLog_->registrar(QStringLiteral("ERRO"), QStringLiteral("SQL: %1").arg(mensagem));
    }

    void JanelaPrincipal::aoTermosPesquisados(const ResultadoPesquisaTermos& resultado,
                                              qint64 duracaoMs) {
        painelTermos_->aplicarResultado(resultado, duracaoMs);
        for (const QString& aviso : resultado.avisos) {
            painelLog_->registrar(QStringLiteral("AVISO"), aviso);
        }
        const qsizetype qtdTab = resultado.tabelas.size();
        const QString rotuloTab = qtdTab == 1 ? QStringLiteral("1 tabela")
                                              : QStringLiteral("%1 tabelas").arg(qtdTab);
        mensagemStatus_->setText(QStringLiteral("Pesquisa Avançada concluída: %1 em %2 ms")
                                     .arg(rotuloTab, formatarNumeroMilhar(duracaoMs)));
    }

    bool JanelaPrincipal::regravarComEscolha(const QString& destino) {
        constexpr qsizetype kColunasMostradas = 5;
        const QList<InteiroLargo> largos = controlador_.inteirosSemEscolha();
        if (largos.isEmpty() || exportacaoCancelada_) {
            return false;
        }
        qint64 quantos = 0;
        QStringList linhas;
        for (const InteiroLargo& largo : largos) {
            quantos += largo.quantos;
            if (linhas.size() < kColunasMostradas) {
                // No-break spaces: a value and its limit stay on one line.
                linhas.append(QStringLiteral("%1.%2\n%3\u00A0\u2192\u00A0%4")
                                  .arg(largo.tabela, largo.coluna, largo.valor)
                                  .arg(limiteInt64(largo.valor)));
            }
        }
        if (const qsizetype resto = largos.size() - kColunasMostradas; resto > 0) {
            linhas.append(resto == 1 ? QStringLiteral("e mais 1 coluna")
                                     : QStringLiteral("e mais %1 colunas").arg(resto));
        }
        const QString frase =
            quantos == 1 ? QStringLiteral("O SQLite aceita inteiros de até 64 bits. 1 valor não cabe:")
                         : QStringLiteral("O SQLite aceita inteiros de até 64 bits. %1 valores não cabem:")
                               .arg(formatarNumeroMilhar(quantos));
        const int resposta = perguntar(
            QStringLiteral("Inteiro fora do limite do SQLite"),
            frase + QStringLiteral("\n\n") + linhas.join(QLatin1Char('\n')),
            {QStringLiteral("Gravar o maior valor"), QStringLiteral("Gravar como texto"),
             QStringLiteral("Cancelar")},
            0, 2);
        if (resposta == 2) {
            exportacaoCancelada_ = true;
            return false;
        }
        iniciarExportacao(destino, QStringLiteral("Salvando banco em %1...").arg(destino));
        controlador_.repetirExportacao(resposta == 0 ? EscolhaInteiro::MaiorValor
                                                     : EscolhaInteiro::Texto);
        return true;
    }

    void JanelaPrincipal::aoExportacaoConcluida(const QString& destino, bool ok,
                                                const QString& erro) {
        if (!ok && regravarComEscolha(destino)) {
            return;
        }
        concluirExportacao(QStringLiteral("exportado"), destino, ok, erro);
    }

    void JanelaPrincipal::aoCopiaSqliteSalva(const QString& destino, bool ok,
                                             const QString& erro) {
        if (!ok && regravarComEscolha(destino)) {
            return;
        }
        conversaoNaoSalva_ = conversaoNaoSalva_ && !ok; // saved in any of the formats
        concluirExportacao(QStringLiteral("salvo"), destino, ok, erro);
        if (std::exchange(fecharAposSalvar_, false) && ok) {
            close();
        }
    }

    void JanelaPrincipal::concluirExportacao(const QString& verbo, const QString& destino, bool ok,
                                             const QString& erro) {
        exportacaoEmAndamento_ = false;
        atualizarAcoesExportacao();
        const QString fmt = rotuloFormatoDestino(destino);
        QString texto = QStringLiteral("%1 %2 em %3").arg(fmt, verbo, destino);
        QString nivel = QStringLiteral("INFO");
        if (!ok && std::exchange(exportacaoCancelada_, false)) {
            texto = QStringLiteral("Exportação cancelada: %1 não foi gravado").arg(destinoEmAndamento_);
            // Canceled in the question about the integers: an error, not the wish of the user (owner, 28/12).
            nivel = controlador_.inteirosSemEscolha().isEmpty() ? QStringLiteral("AVISO")
                                                                : QStringLiteral("ERRO");
        } else if (!ok) {
            texto = QStringLiteral("Falha na exportação (%1): %2").arg(fmt, erro);
            nivel = QStringLiteral("ERRO");
        } else if (!erro.isEmpty()) {
            texto += QStringLiteral(" (%1)").arg(erro); // a notice, such as cells cut at Excel's limit
            nivel = QStringLiteral("AVISO");
        }
        mensagemStatus_->setText(texto);
        painelLog_->registrar(nivel, texto);
    }

    void JanelaPrincipal::aoCabecalhoClicado(int secao) {
        const QStringList& cols = modeloDados_->pagina().colunas;
        if (secao < 0 || secao >= static_cast<int>(cols.size())) {
            return;
        }
        const QString col = cols.at(secao);
        if (colunaOrdem_ == col) {
            ordemDesc_ = !ordemDesc_;
        } else {
            colunaOrdem_ = col;
            ordemDesc_ = false;
        }
        deslocamentoAtual_ = 0;
        solicitarPaginaAtual();
    }

    void JanelaPrincipal::abrirMenuCelula(const QPoint& pos) {
        const QModelIndex idx = gradeDados_->indexAt(pos);
        if (!idx.isValid()) {
            return;
        }
        const int r = idx.row();
        const int c = idx.column();
        const QStringList& cols = modeloDados_->pagina().colunas;
        if (c < 0 || c >= static_cast<int>(cols.size())) {
            return;
        }
        const QString coluna = cols.at(c);
        const bool ehNulo = idx.data(ModeloPaginaTabela::EhNuloRole).toBool();
        const QVariant valorBruto = idx.data(ModeloPaginaTabela::ValorBrutoRole);
        const QString textoCelula = modeloDados_->textoCelulaBruto(r, c);

        QMenu menu(this);
        QAction* acaoFiltrar = menu.addAction(
            ehNulo ? QStringLiteral("Filtrar: %1 IS NULL").arg(coluna)
                   : QStringLiteral("Filtrar por este valor"));
        QAction* acaoCopiarCelula = menu.addAction(QStringLiteral("Copiar valor"));
        QAction* acaoCopiarLinha = menu.addAction(QStringLiteral("Copiar linha"));

        QAction* escolhida = menu.exec(gradeDados_->viewport()->mapToGlobal(pos));
        if (escolhida == acaoFiltrar) {
            filtrosAtivos_.removeIf(
                [&coluna](const FiltroValor& f) { return f.coluna == coluna; });
            filtrosAtivos_.append({coluna, valorBruto, textoCelula, ehNulo});
            deslocamentoAtual_ = 0;
            atualizarBarraFiltros();
            solicitarPaginaAtual();
        } else if (escolhida == acaoCopiarCelula) {
            QApplication::clipboard()->setText(textoCelula);
        } else if (escolhida == acaoCopiarLinha) {
            QApplication::clipboard()->setText(modeloDados_->linhaComoTsv(r));
        }
    }

    void JanelaPrincipal::atualizarBarraFiltros() {
        const bool temFiltros = !filtrosAtivos_.isEmpty();
        if (acaoLimparFiltros_) {
            acaoLimparFiltros_->setEnabled(temFiltros);
        }
        if (!temFiltros) {
            barraFiltros_->setVisible(false);
            textoFiltros_->clear();
            return;
        }
        QStringList partes;
        for (const FiltroValor& f : filtrosAtivos_) {
            const QString rotulo = f.rotulo.isEmpty() ? f.valor.toString() : f.rotulo;
            partes.append(f.ehNulo ? QStringLiteral("%1 IS NULL").arg(f.coluna)
                                   : QStringLiteral("%1 = '%2'").arg(f.coluna, rotulo));
        }
        textoFiltros_->setText(QStringLiteral("Filtros: %1").arg(partes.join(QStringLiteral("  |  "))));
        barraFiltros_->setVisible(true);
    }

    void JanelaPrincipal::atualizarControlesPaginacao() {
        const int lim = std::max(1, seletorLinhas_->currentData().toInt());
        botaoAnterior_->setEnabled(!tabelaAtual_.isEmpty() && deslocamentoAtual_ > 0);
        botaoProxima_->setEnabled(!tabelaAtual_.isEmpty() &&
                                  deslocamentoAtual_ + lim < totalFiltradoAtual_);
    }

    void JanelaPrincipal::atualizarDicaFiltro() {
        filtroTabelas_->setPlaceholderText(
            QStringLiteral("Filtrar %1 tabelas").arg(modeloTabelas_->rowCount()));
    }

    void JanelaPrincipal::atualizarAcoesSql() {
        const bool podeSql =
            !caminhoAtual_.isEmpty() && editorSql_ && !editorSql_->toPlainText().trimmed().isEmpty();
        if (botaoExecutarSql_) {
            botaoExecutarSql_->setEnabled(podeSql);
        }
        if (acaoExecutarSql_) {
            acaoExecutarSql_->setEnabled(podeSql);
        }
    }

    void JanelaPrincipal::atualizarAcoesExportacao() {
        const bool aberto = !caminhoAtual_.isEmpty();
        const bool livre = !trabalhando();
        const bool pode = aberto && livre;
        acaoAbrir_->setEnabled(livre);
        botaoAbrir_->setEnabled(livre);
        caminho_->setEnabled(livre);
        botaoCancelar_->setVisible(!livre);
        acaoReabrir_->setEnabled(pode);
        acaoFechar_->setEnabled(pode);
        botaoExportar_->setEnabled(pode);
        acaoSalvarSqlite_->setEnabled(pode);
        acaoExportarTabelaCsv_->setEnabled(pode && !tabelaAtual_.isEmpty());
        acaoExportarSqlCsv_->setEnabled(pode && !ultimaSqlExecutada_.isEmpty());
        acaoExportarBancoXlsx_->setEnabled(pode);
        acaoExportarBancoDuckDb_->setEnabled(pode);
        acaoExportarPastaCsv_->setEnabled(pode);
    }

    void JanelaPrincipal::atualizarTituloJanela() {
        const QString ver = QCoreApplication::applicationVersion();
        const QString marca = ver.isEmpty()
                                  ? QStringLiteral("mdb2sql - C++/Qt6")
                                  : QStringLiteral("mdb2sql %1 - C++/Qt6").arg(ver);
        if (caminhoAtual_.isEmpty()) {
            setWindowTitle(marca);
        } else if (descricaoMotor_.isEmpty()) {
            setWindowTitle(
                QStringLiteral("%1 - %2").arg(QFileInfo(caminhoAtual_).fileName(), marca));
        } else {
            setWindowTitle(QStringLiteral("%1 [%2] - %3")
                               .arg(QFileInfo(caminhoAtual_).fileName(), descricaoMotor_, marca));
        }
    }

} // namespace mdb2sql
