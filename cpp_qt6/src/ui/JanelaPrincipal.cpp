#include "ui/JanelaPrincipal.h"

#include "ui/LayoutFluxo.h"
#include "ui/PainelLog.h"
#include "ui/PainelPesquisaAvancada.h"
#include "ui/Tema.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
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
#include <QLocale>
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

        constexpr int limiteLinhasPadrao = 100;
        constexpr int limiteLinhasSql = 1000;
        constexpr std::chrono::milliseconds atrasoBusca{200};

        QString formatarNumero(qint64 valor) {
            return QLocale(QLocale::Portuguese, QLocale::Brazil).toString(valor);
        }

        bool mesmoArquivoUi(const QString& a, const QString& b) {
            if (a.isEmpty() || b.isEmpty()) {
                return false;
            }
            const QFileInfo ia(a);
            const QFileInfo ib(b);
            const QString ca = ia.canonicalFilePath().isEmpty() ? ia.absoluteFilePath()
                                                                : ia.canonicalFilePath();
            const QString cb = ib.canonicalFilePath().isEmpty() ? ib.absoluteFilePath()
                                                                : ib.canonicalFilePath();
#ifdef Q_OS_WIN
            return ca.compare(cb, Qt::CaseInsensitive) == 0;
#else
            return ca == cb;
#endif
        }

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
            if (!mesmoArquivoUi(escolhido, final) && QFileInfo::exists(final)) {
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
        botaoAbrir_->setMinimumWidth(tema::larguraBotaoTopo);
        botaoExportar_ = new QPushButton(QStringLiteral("Exportar..."));
        botaoExportar_->setObjectName(QStringLiteral("botaoExportarTopo"));
        botaoExportar_->setAccessibleName(QStringLiteral("Exportar dados"));
        botaoExportar_->setFixedHeight(tema::alturaControle);
        botaoExportar_->setMinimumWidth(tema::larguraBotaoTopo);
        botaoExportar_->setEnabled(false);
        barraTopo->addWidget(caminho_, 1);
        barraTopo->addWidget(botaoAbrir_);
        barraTopo->addWidget(botaoExportar_);
        raiz->addWidget(faixaTopo);

        // Main splitter: table catalog on left, flat underlined tabs on right.
        abas_ = new QTabWidget;
        abas_->setObjectName(QStringLiteral("abasPrincipais"));
        abas_->setDocumentMode(true);
        abas_->tabBar()->setDrawBase(false);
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

        auto* divisor = new QSplitter;
        divisor->setHandleWidth(tema::margemLateral);
        divisor->addWidget(criarPainelTabelas());
        divisor->addWidget(abas_);
        divisor->setStretchFactor(0, 0);
        divisor->setStretchFactor(1, 1);
        divisor->setSizes({tema::larguraPainelTabelas, tema::larguraPainelDados});
        divisor->setChildrenCollapsible(false);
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
        botaoLogStatus_ = new QToolButton;
        botaoLogStatus_->setObjectName(QStringLiteral("botaoLogStatus"));
        botaoLogStatus_->setAccessibleName(QStringLiteral("Mostrar ou ocultar log"));
        botaoLogStatus_->setToolTip(QStringLiteral("Mostrar ou ocultar log"));
        botaoLogStatus_->setCheckable(true);
        botaoLogStatus_->setChecked(false);
        botaoLogStatus_->setText(QStringLiteral("\u25B4"));
        botaoLogStatus_->setFixedSize(tema::tamanhoBotaoLogStatus, tema::tamanhoBotaoLogStatus);
        mensagemStatus_ = new QLabel(QStringLiteral("Nenhum banco aberto"));
        rotuloMotorStatus_ = new QLabel;
        rotuloMotorStatus_->setObjectName(QStringLiteral("rotuloMotorStatus"));
        layoutStatus->addWidget(botaoLogStatus_);
        layoutStatus->addWidget(mensagemStatus_, 1);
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
        QAction* acaoAbrir = menuArquivo->addAction(QStringLiteral("Abrir..."), QKeySequence::Open);
        connect(acaoAbrir, &QAction::triggered, this, &JanelaPrincipal::escolherArquivo);

        acaoReabrir_ = menuArquivo->addAction(QStringLiteral("Reabrir"), QKeySequence::Refresh);
        acaoReabrir_->setObjectName(QStringLiteral("acaoReabrir"));
        acaoReabrir_->setEnabled(false);
        connect(acaoReabrir_, &QAction::triggered, this, &JanelaPrincipal::reabrirBanco);

        menuArquivo->addSeparator();
        acaoSalvarSqlite_ = menuArquivo->addAction(
            QStringLiteral("Salvar &como..."), QKeySequence(QStringLiteral("Ctrl+Shift+S")));
        acaoSalvarSqlite_->setObjectName(QStringLiteral("acaoSalvarSqlite"));
        acaoSalvarSqlite_->setEnabled(false);
        connect(acaoSalvarSqlite_, &QAction::triggered, this, &JanelaPrincipal::salvarComoSqlite);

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
                &JanelaPrincipal::exportarBancoXlsxMenu);

        acaoExportarBancoDuckDb_ =
            menuExportar_->addAction(QStringLiteral("Banco inteiro (DuckDB .duckdb)..."));
        acaoExportarBancoDuckDb_->setObjectName(QStringLiteral("acaoExportarBancoDuckDb"));
        acaoExportarBancoDuckDb_->setEnabled(false);
        connect(acaoExportarBancoDuckDb_, &QAction::triggered, this,
                &JanelaPrincipal::exportarBancoDuckDbMenu);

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
        proxyTabelas_->setSortRole(ModeloListaTabelas::OrdenacaoRole);

        listaTabelas_ = new QTreeView;
        listaTabelas_->setObjectName(QStringLiteral("listaTabelas"));
        listaTabelas_->setAccessibleName(QStringLiteral("Lista de tabelas"));
        listaTabelas_->setModel(proxyTabelas_);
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
                                                      QHeaderView::Stretch);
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
        for (const int n : {50, 100, 500, 1000}) {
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
        textoFiltros_ = new QLabel;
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
        rodapeDados_ = new QLabel;
        botaoAnterior_ = new QPushButton(QStringLiteral("\u25C0"));
        botaoAnterior_->setObjectName(QStringLiteral("botaoPaginaAnterior"));
        botaoAnterior_->setAccessibleName(QStringLiteral("Página anterior"));
        botaoAnterior_->setToolTip(QStringLiteral("Página anterior"));
        botaoAnterior_->setFixedSize(tema::larguraBotaoPagina, tema::alturaBotaoPagina);
        botaoProxima_ = new QPushButton(QStringLiteral("\u25B6"));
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
            "QHeaderView::section { padding: 3px 11px; }"));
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
        botaoExecutarSql_->setEnabled(false);
        rodapeSql_ = new QLabel;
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
        connect(botaoLogStatus_, &QToolButton::toggled, this,
                &JanelaPrincipal::definirVisibilidadeLog);
        connect(caminho_, &QLineEdit::returnPressed, this,
                [this] { abrirBanco(caminho_->text().trimmed()); });

        connect(filtroTabelas_, &QLineEdit::textChanged, this, [this](const QString& txt) {
            proxyTabelas_->setFilterRegularExpression(filtroMultiPalavraRegex(txt));
        });
        connect(listaTabelas_->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
                &JanelaPrincipal::aoTabelaSelecionada);
        connect(listaTabelas_->selectionModel(), &QItemSelectionModel::selectionChanged, this,
                [this](const QItemSelection& selecionados, const QItemSelection&) {
                    const QModelIndexList linhas = selecionados.indexes();
                    if (!linhas.isEmpty()) {
                        const QModelIndex primeiro = linhas.first().siblingAtColumn(0);
                        if (primeiro.isValid() && primeiro != listaTabelas_->currentIndex()) {
                            listaTabelas_->setCurrentIndex(primeiro);
                        } else if (primeiro.isValid() && tabelaAtual_.isEmpty()) {
                            aoTabelaSelecionada(primeiro);
                        }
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
        if (acaoAposSalvar_ != AcaoAposSalvar::Nenhuma) {
            mensagemStatus_->setText(QStringLiteral("Aguarde a conclusão do salvamento."));
            evento->ignore();
            return;
        }
        if (!confirmarDescarteConversao(AcaoAposSalvar::FecharJanela)) {
            evento->ignore();
            return;
        }
        evento->accept();
    }

    void JanelaPrincipal::dragEnterEvent(QDragEnterEvent* evento) {
        if (evento->mimeData()->hasUrls() && !evento->mimeData()->urls().isEmpty()) {
            evento->acceptProposedAction();
        }
    }

    void JanelaPrincipal::dropEvent(QDropEvent* evento) {
        const QList<QUrl> urls = evento->mimeData()->urls();
        if (!urls.isEmpty() && urls.first().isLocalFile()) {
            abrirBanco(urls.first().toLocalFile());
        }
    }

    void JanelaPrincipal::escolherArquivo() {
        const QString arquivo = QFileDialog::getOpenFileName(
            this, QStringLiteral("Abrir banco de dados"), QString(),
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

    bool JanelaPrincipal::confirmarDescarteConversao(AcaoAposSalvar acao,
                                                     const QString& caminhoAlvo) {
        if (!conversaoNaoSalva_ || caminhoEfetivo_.isEmpty()) {
            return true;
        }
        const QString nomeArq = QFileInfo(caminhoAtual_).fileName();
        QMessageBox caixa(this);
        caixa.setIcon(QMessageBox::Question);
        caixa.setWindowTitle(QStringLiteral("Banco não salvo"));
        caixa.setText(acao == AcaoAposSalvar::FecharJanela
                          ? QStringLiteral("Salvar o SQLite convertido de %1 antes de sair?")
                                .arg(nomeArq)
                          : QStringLiteral("Salvar o SQLite convertido de %1 antes de continuar?")
                                .arg(nomeArq));
        QPushButton* botaoSalvar =
            caixa.addButton(QStringLiteral("Salvar"), QMessageBox::AcceptRole);
        QPushButton* botaoDescartar =
            caixa.addButton(QStringLiteral("Descartar"), QMessageBox::DestructiveRole);
        QPushButton* botaoCancelar =
            caixa.addButton(QStringLiteral("Cancelar"), QMessageBox::RejectRole);
        caixa.setDefaultButton(botaoSalvar);
        caixa.setEscapeButton(botaoCancelar);
        caixa.exec();

        if (caixa.clickedButton() == botaoDescartar) {
            return true;
        }
        if (caixa.clickedButton() != botaoSalvar) {
            return false;
        }
        const QFileInfo info(caminhoAtual_);
        const QString sugerido = info.completeBaseName() + QStringLiteral(".sqlite");
        QString filtroEscolhido;
        const QString destino = confirmarDestinoNormalizado(
            this,
            QFileDialog::getSaveFileName(
                this, QStringLiteral("Salvar como SQLite"), sugerido,
                QStringLiteral("SQLite (*.sqlite *.db);;Todos os arquivos (*)"), &filtroEscolhido),
            filtroEscolhido);
        if (destino.isEmpty()) {
            return false;
        }
        acaoAposSalvar_ = acao;
        caminhoAposSalvar_ = caminhoAlvo;
        exportacaoEmAndamento_ = true;
        atualizarAcoesExportacao();
        mensagemStatus_->setText(QStringLiteral("Salvando SQLite em %1...").arg(destino));
        controlador_.salvarCopiaSqlite(destino);
        return false;
    }

    void JanelaPrincipal::abrirBanco(const QString& caminho) {
        if (caminho.isEmpty()) {
            return;
        }
        if (acaoAposSalvar_ != AcaoAposSalvar::Nenhuma) {
            mensagemStatus_->setText(QStringLiteral("Aguarde a conclusão do salvamento."));
            return;
        }
        if (!confirmarDescarteConversao(AcaoAposSalvar::AbrirBanco, caminho)) {
            return;
        }
        if (exportacaoEmAndamento_) {
            exportacaoEmAndamento_ = false;
            atualizarAcoesExportacao();
        }
        caminho_->setText(caminho);
        mensagemStatus_->setText(QStringLiteral("Abrindo %1...").arg(caminho));
        painelLog_->registrar(QStringLiteral("INFO"), QStringLiteral("Abrindo %1").arg(caminho));
        controlador_.abrirBanco(caminho);
    }

    void JanelaPrincipal::reabrirBanco() {
        if (!caminhoAtual_.isEmpty()) {
            abrirBanco(caminhoAtual_);
        }
    }

    void JanelaPrincipal::fecharBanco() {
        if (acaoAposSalvar_ != AcaoAposSalvar::Nenhuma) {
            mensagemStatus_->setText(QStringLiteral("Aguarde a conclusão do salvamento."));
            return;
        }
        if (!confirmarDescarteConversao(AcaoAposSalvar::FecharBanco)) {
            return;
        }
        controlador_.fecharBanco();
        caminhoAtual_.clear();
        caminhoEfetivo_.clear();
        descricaoMotor_.clear();
        conversaoNaoSalva_ = false;
        exportacaoEmAndamento_ = false;
        tabelaAtual_.clear();
        sqlEmExecucao_.clear();
        ultimaSqlExecutada_.clear();
        colunaOrdem_.clear();
        ordemDesc_ = false;
        deslocamentoAtual_ = 0;
        totalFiltradoAtual_ = 0;
        filtrosAtivos_.clear();
        modeloTabelas_->limpar();
        modeloDados_->limpar();
        modeloSchema_->limpar();
        modeloSql_->limpar();
        painelTermos_->definirBancoAberto(false);
        painelTermos_->definirTabelaAtual({});
        rodapeDados_->clear();
        rodapeSql_->clear();
        botaoExecutarSql_->setEnabled(false);
        acaoExecutarSql_->setEnabled(false);
        atualizarBarraFiltros();
        atualizarControlesPaginacao();
        atualizarAcoesExportacao();
        atualizarDicaFiltro();
        atualizarTituloJanela();
        rotuloMotorStatus_->clear();
        mensagemStatus_->setText(QStringLiteral("Banco fechado."));
        painelLog_->registrar(QStringLiteral("INFO"), QStringLiteral("Banco fechado."));
    }

    bool JanelaPrincipal::confirmarMarcadasPesquisaAvancada(const QString& titulo,
                                                            const QString& rotuloCompleto) {
        if (!painelTermos_ || !painelTermos_->temLinhasMarcadas()) {
            return true;
        }
        const auto escolha = painelTermos_->perguntarEscopoMarcadas(
            titulo, QStringLiteral("Só as marcadas da Pesquisa Avançada..."),
            rotuloCompleto);
        if (escolha == PainelPesquisaAvancada::EscolhaMarcadas::SomenteMarcadas) {
            const auto abasMarcadas = painelTermos_->paginasMarcadasTodas();
            if (abasMarcadas.size() == 1) {
                exportarTermosCsv(abasMarcadas.first().second);
            } else if (abasMarcadas.size() > 1) {
                exportarTermosMultiplasPaginas(abasMarcadas);
            }
            return false;
        }
        return escolha == PainelPesquisaAvancada::EscolhaMarcadas::ResultadoCompleto;
    }

    void JanelaPrincipal::salvarComoSqlite() {
        if (caminhoAtual_.isEmpty()) {
            return;
        }
        if (!confirmarMarcadasPesquisaAvancada(QStringLiteral("Salvar banco como"),
                                               QStringLiteral("Salvar banco completo"))) {
            return;
        }
        if (exportacaoEmAndamento_) {
            mensagemStatus_->setText(QStringLiteral("Aguarde a conclusão da exportação atual."));
            return;
        }
        const QFileInfo info(caminhoAtual_);
        const QString sugerido = info.completeBaseName() + QStringLiteral(".sqlite");
        QString filtroEscolhido;
        const QString destino = confirmarDestinoNormalizado(
            this,
            QFileDialog::getSaveFileName(
                this, QStringLiteral("Salvar banco como"), sugerido,
                QStringLiteral("SQLite (*.sqlite *.db);;"
                               "DuckDB (*.duckdb);;"
                               "Excel (*.xlsx);;"
                               "Todos os arquivos (*)"),
                &filtroEscolhido),
            filtroEscolhido);
        if (destino.isEmpty()) {
            return;
        }
        exportacaoEmAndamento_ = true;
        atualizarAcoesExportacao();
        mensagemStatus_->setText(QStringLiteral("Salvando banco em %1...").arg(destino));
        controlador_.salvarCopiaSqlite(destino);
    }

    void JanelaPrincipal::exportarTabelaAtualCsv() {
        if (tabelaAtual_.isEmpty() || exportacaoEmAndamento_) {
            return;
        }
        if (!confirmarMarcadasPesquisaAvancada(QStringLiteral("Exportar tabela atual"),
                                               QStringLiteral("Exportar tabela atual completa"))) {
            return;
        }
        const QString sugerido = tabelaAtual_ + QStringLiteral(".csv");
        QString filtroEscolhido;
        const QString destino = confirmarDestinoNormalizado(
            this,
            QFileDialog::getSaveFileName(
                this, QStringLiteral("Exportar tabela atual"), sugerido,
                QStringLiteral("CSV (*.csv);;"
                               "Excel (*.xlsx);;"
                               "DuckDB (*.duckdb);;"
                               "SQLite (*.sqlite *.db);;"
                               "Todos os arquivos (*)"),
                &filtroEscolhido),
            filtroEscolhido);
        if (destino.isEmpty()) {
            return;
        }
        exportacaoEmAndamento_ = true;
        atualizarAcoesExportacao();
        mensagemStatus_->setText(
            QStringLiteral("Exportando %1 para %2...").arg(tabelaAtual_, destino));
        controlador_.exportarTabelaCsv(montarConsultaAtual(), destino);
    }

    void JanelaPrincipal::exportarSqlAtualCsv() {
        const QString sql = ultimaSqlExecutada_.trimmed();
        if (caminhoAtual_.isEmpty() || sql.isEmpty() || exportacaoEmAndamento_) {
            return;
        }
        if (!confirmarMarcadasPesquisaAvancada(
                QStringLiteral("Exportar resultado SQL"),
                QStringLiteral("Exportar resultado SQL completo"))) {
            return;
        }
        QString filtroEscolhido;
        const QString destino = confirmarDestinoNormalizado(
            this,
            QFileDialog::getSaveFileName(
                this, QStringLiteral("Exportar resultado SQL"), QStringLiteral("consulta.csv"),
                QStringLiteral("CSV (*.csv);;"
                               "Excel (*.xlsx);;"
                               "DuckDB (*.duckdb);;"
                               "SQLite (*.sqlite *.db);;"
                               "Todos os arquivos (*)"),
                &filtroEscolhido),
            filtroEscolhido);
        if (destino.isEmpty()) {
            return;
        }
        exportacaoEmAndamento_ = true;
        atualizarAcoesExportacao();
        mensagemStatus_->setText(QStringLiteral("Exportando resultado SQL..."));
        controlador_.exportarSqlCsv(sql, destino);
    }

    void JanelaPrincipal::exportarBancoXlsxMenu() {
        if (caminhoAtual_.isEmpty() || exportacaoEmAndamento_) {
            return;
        }
        if (!confirmarMarcadasPesquisaAvancada(
                QStringLiteral("Exportar banco para Excel"),
                QStringLiteral("Exportar banco completo para Excel"))) {
            return;
        }
        const QString sugerido =
            QFileInfo(caminhoAtual_).completeBaseName() + QStringLiteral(".xlsx");
        QString filtroEscolhido;
        const QString destino = confirmarDestinoNormalizado(
            this,
            QFileDialog::getSaveFileName(
                this, QStringLiteral("Exportar banco inteiro para Excel"), sugerido,
                QStringLiteral("Excel (*.xlsx);;Todos os arquivos (*)"), &filtroEscolhido),
            filtroEscolhido, QStringLiteral("xlsx"));
        if (destino.isEmpty()) {
            return;
        }
        exportacaoEmAndamento_ = true;
        atualizarAcoesExportacao();
        mensagemStatus_->setText(QStringLiteral("Exportando banco para Excel: %1...").arg(destino));
        controlador_.exportarBancoArquivo(destino);
    }

    void JanelaPrincipal::exportarBancoDuckDbMenu() {
        if (caminhoAtual_.isEmpty() || exportacaoEmAndamento_) {
            return;
        }
        if (!confirmarMarcadasPesquisaAvancada(
                QStringLiteral("Exportar banco para DuckDB"),
                QStringLiteral("Exportar banco completo para DuckDB"))) {
            return;
        }
        const QString sugerido =
            QFileInfo(caminhoAtual_).completeBaseName() + QStringLiteral(".duckdb");
        QString filtroEscolhido;
        const QString destino = confirmarDestinoNormalizado(
            this,
            QFileDialog::getSaveFileName(
                this, QStringLiteral("Exportar banco inteiro para DuckDB"), sugerido,
                QStringLiteral("DuckDB (*.duckdb);;Todos os arquivos (*)"), &filtroEscolhido),
            filtroEscolhido, QStringLiteral("duckdb"));
        if (destino.isEmpty()) {
            return;
        }
        exportacaoEmAndamento_ = true;
        atualizarAcoesExportacao();
        mensagemStatus_->setText(
            QStringLiteral("Exportando banco para DuckDB: %1...").arg(destino));
        controlador_.exportarBancoArquivo(destino);
    }

    void JanelaPrincipal::exportarBancoPastaCsvMenu() {
        if (caminhoAtual_.isEmpty() || exportacaoEmAndamento_) {
            return;
        }
        if (!confirmarMarcadasPesquisaAvancada(
                QStringLiteral("Exportar todas as tabelas para CSV"),
                QStringLiteral("Exportar todas as tabelas do banco"))) {
            return;
        }
        const QString pasta = QFileDialog::getExistingDirectory(
            this, QStringLiteral("Escolher pasta para os arquivos CSV"));
        if (pasta.isEmpty()) {
            return;
        }
        exportacaoEmAndamento_ = true;
        atualizarAcoesExportacao();
        mensagemStatus_->setText(
            QStringLiteral("Exportando todas as tabelas para %1...").arg(pasta));
        controlador_.exportarBancoPastaCsv(pasta);
    }

    void JanelaPrincipal::exportarTermosCsv(const PaginaDados& pagina) {
        if (pagina.colunas.isEmpty() || exportacaoEmAndamento_) {
            return;
        }
        const QString base =
            pagina.tabela.isEmpty() ? QStringLiteral("pesquisa_termos") : pagina.tabela;
        QString filtroEscolhido;
        const QString destino = confirmarDestinoNormalizado(
            this,
            QFileDialog::getSaveFileName(
                this, QStringLiteral("Exportar Pesquisa Avançada"),
                base + QStringLiteral("_termos.csv"),
                QStringLiteral("CSV (*.csv);;"
                               "Excel (*.xlsx);;"
                               "DuckDB (*.duckdb);;"
                               "SQLite (*.sqlite *.db);;"
                               "Todos os arquivos (*)"),
                &filtroEscolhido),
            filtroEscolhido);
        if (destino.isEmpty()) {
            return;
        }
        exportacaoEmAndamento_ = true;
        atualizarAcoesExportacao();
        mensagemStatus_->setText(QStringLiteral("Exportando resultado da pesquisa..."));
        controlador_.exportarPaginaCsv(pagina, destino);
    }

    void JanelaPrincipal::exportarTermosMultiplasPaginas(
        const QList<QPair<QString, PaginaDados>>& abas) {
        if (abas.isEmpty() || exportacaoEmAndamento_) {
            return;
        }
        const QString base =
            caminhoAtual_.isEmpty() ? QStringLiteral("pesquisa_marcadas")
                                    : QFileInfo(caminhoAtual_).completeBaseName() +
                                          QStringLiteral("_marcadas");
        QString filtroEscolhido;
        const QString destino = confirmarDestinoNormalizado(
            this,
            QFileDialog::getSaveFileName(
                this, QStringLiteral("Exportar marcadas (%1 tabelas)").arg(abas.size()),
                base + QStringLiteral(".xlsx"),
                QStringLiteral("Excel (*.xlsx);;"
                               "DuckDB (*.duckdb);;"
                               "SQLite (*.sqlite *.db);;"
                               "Todos os arquivos (*)"),
                &filtroEscolhido),
            filtroEscolhido);
        if (destino.isEmpty()) {
            return;
        }
        exportacaoEmAndamento_ = true;
        atualizarAcoesExportacao();
        mensagemStatus_->setText(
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
            botaoLogStatus_->setText(visivel ? QStringLiteral("\u25BE") : QStringLiteral("\u25B4"));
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

        const QString ver = QCoreApplication::applicationVersion().isEmpty()
                                ? QStringLiteral("0.3.3")
                                : QCoreApplication::applicationVersion();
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
        auto* lic = new QLabel(QStringLiteral("Licença: GPL-2.0-or-later — Mauricio Menon"));
        info->addWidget(titulo);
        info->addWidget(desc);
        info->addWidget(lic);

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
        conversaoNaoSalva_ = ehConvertido;
        caminhoEfetivo_ = caminhoEfetivo;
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
        const bool mesmoBanco = mesmoArquivoUi(caminhoAtual_, caminho);
        caminhoAtual_ = caminho;
        exportacaoEmAndamento_ = false;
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
        if (!mesmoBanco) {
            filtroTabelas_->clear();
            buscaDados_->blockSignals(true);
            buscaDados_->clear();
            buscaDados_->blockSignals(false);
            timerBusca_->stop();
        }
        painelTermos_->limpar();
        painelTermos_->definirBancoAberto(true);
        painelTermos_->definirTabelaAtual({});
        rodapeDados_->clear();
        rodapeSql_->clear();

        modeloTabelas_->definirEntradas(entradas);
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
        if (proxyTabelas_->rowCount() > 0) {
            listaTabelas_->setCurrentIndex(proxyTabelas_->index(0, 0));
        }
    }

    void JanelaPrincipal::aoErroBanco(const QString& mensagem) {
        if (exportacaoEmAndamento_) {
            exportacaoEmAndamento_ = false;
            atualizarAcoesExportacao();
        }
        if (!caminhoAtual_.isEmpty()) {
            caminho_->setText(caminhoAtual_);
        }
        mensagemStatus_->setText(QStringLiteral("Erro ao abrir: %1").arg(mensagem));
        painelLog_->registrar(QStringLiteral("ERRO"), mensagem);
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

    void JanelaPrincipal::aoTabelaSelecionada(const QModelIndex& indiceProxy) {
        if (!indiceProxy.isValid()) {
            tabelaAtual_.clear();
            painelTermos_->definirTabelaAtual({});
            modeloDados_->limpar();
            modeloSchema_->limpar();
            rodapeDados_->clear();
            atualizarControlesPaginacao();
            atualizarAcoesExportacao();
            return;
        }
        const QString nome =
            indiceProxy.data(ModeloListaTabelas::NomeTabelaRole).toString();
        if (nome.isEmpty() || nome == tabelaAtual_) {
            return;
        }
        tabelaAtual_ = nome;
        painelTermos_->definirTabelaAtual(tabelaAtual_);
        colunaOrdem_.clear();
        ordemDesc_ = false;
        deslocamentoAtual_ = 0;
        filtrosAtivos_.clear();
        gradeDados_->horizontalHeader()->setSortIndicatorShown(false);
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
            req.limite = limiteLinhasPadrao;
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
        modeloDados_->definirPagina(pagina);
        tema::ajustarColunasPorTexto(gradeDados_);
        atualizarControlesPaginacao();

        const qint64 n = pagina.linhas.size();
        if (n == 0) {
            rodapeDados_->setText(QStringLiteral("%1: sem linhas").arg(pagina.tabela));
        } else {
            rodapeDados_->setText(QStringLiteral("%1: linhas %2 a %3 de %4")
                                      .arg(pagina.tabela, formatarNumero(deslocamentoAtual_ + 1),
                                           formatarNumero(deslocamentoAtual_ + n),
                                           formatarNumero(totalFiltradoAtual_)));
        }
    }

    void JanelaPrincipal::aoErroPagina(const QString& tabela, const QString& mensagem) {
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
                                        .arg(formatarNumero(n), formatarNumero(duracaoMs))
                                  : QStringLiteral("%1 linhas em %2 ms")
                                        .arg(formatarNumero(n), formatarNumero(duracaoMs)));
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
                                     .arg(rotuloTab, formatarNumero(duracaoMs)));
    }

    void JanelaPrincipal::aoExportacaoConcluida(const QString& destino, bool ok,
                                                const QString& erro) {
        exportacaoEmAndamento_ = false;
        atualizarAcoesExportacao();
        const QString fmt = rotuloFormatoDestino(destino);
        if (ok) {
            mensagemStatus_->setText(QStringLiteral("%1 exportado em %2").arg(fmt, destino));
            painelLog_->registrar(QStringLiteral("INFO"),
                                  QStringLiteral("%1 exportado: %2").arg(fmt, destino));
        } else {
            mensagemStatus_->setText(QStringLiteral("Falha na exportação (%1): %2").arg(fmt, erro));
            painelLog_->registrar(QStringLiteral("ERRO"),
                                  QStringLiteral("Falha na exportação (%1): %2").arg(fmt, erro));
        }
    }

    void JanelaPrincipal::aoCopiaSqliteSalva(const QString& destino, bool ok,
                                             const QString& erro) {
        exportacaoEmAndamento_ = false;
        atualizarAcoesExportacao();
        const AcaoAposSalvar acaoPendente = std::exchange(acaoAposSalvar_, AcaoAposSalvar::Nenhuma);
        const QString proximoCaminho = std::exchange(caminhoAposSalvar_, {});
        const QString fmt = rotuloFormatoDestino(destino);
        if (ok) {
            const QString ext = QFileInfo(destino).suffix().toLower();
            const bool salvouSqlite = (ext == QLatin1StringView("sqlite") ||
                                       ext == QLatin1StringView("sqlite3") ||
                                       ext == QLatin1StringView("db") ||
                                       ext == QLatin1StringView("s3db"));
            if (salvouSqlite) {
                conversaoNaoSalva_ = false;
            }
            mensagemStatus_->setText(QStringLiteral("%1 salvo em %2").arg(fmt, destino));
            painelLog_->registrar(QStringLiteral("INFO"),
                                  QStringLiteral("Cópia %1 salva: %2").arg(fmt, destino));
            if (acaoPendente == AcaoAposSalvar::FecharJanela) {
                close();
            } else if (acaoPendente == AcaoAposSalvar::FecharBanco) {
                fecharBanco();
            } else if (acaoPendente == AcaoAposSalvar::AbrirBanco) {
                abrirBanco(proximoCaminho);
            }
        } else {
            mensagemStatus_->setText(QStringLiteral("Erro ao salvar %1: %2").arg(fmt, erro));
            painelLog_->registrar(QStringLiteral("ERRO"),
                                  QStringLiteral("Salvar %1 falhou: %2").arg(fmt, erro));
            if (acaoPendente != AcaoAposSalvar::Nenhuma) {
                QMessageBox::warning(this, QStringLiteral("Erro ao salvar %1").arg(fmt), erro);
            }
        }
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
        gradeDados_->horizontalHeader()->setSortIndicatorShown(true);
        gradeDados_->horizontalHeader()->setSortIndicator(
            secao, ordemDesc_ ? Qt::DescendingOrder : Qt::AscendingOrder);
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
        const bool pode = aberto && !exportacaoEmAndamento_;
        if (acaoReabrir_) {
            acaoReabrir_->setEnabled(pode);
        }
        if (acaoFechar_) {
            acaoFechar_->setEnabled(aberto);
        }
        if (botaoExportar_) {
            botaoExportar_->setEnabled(pode);
        }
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
