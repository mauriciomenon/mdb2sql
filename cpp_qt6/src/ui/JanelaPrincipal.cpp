#include "ui/JanelaPrincipal.h"

#include "ui/PainelLog.h"
#include "ui/PainelPesquisaAvancada.h"
#include "ui/Tema.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStatusBar>
#include <QTabWidget>
#include <QTableView>
#include <QTimer>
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
            grade->verticalHeader()->setDefaultSectionSize(tema::alturaLinhaGrade);
            grade->horizontalHeader()->setMaximumSectionSize(tema::larguraMaxColuna);
            grade->horizontalHeader()->setStretchLastSection(false);
        }

    } // namespace

    JanelaPrincipal::JanelaPrincipal(bool temaEscuroInicial, QWidget* pai)
        : QMainWindow(pai), temaEscuro_(temaEscuroInicial) {
        setAcceptDrops(true);
        resize(1160, 740);
        atualizarTituloJanela();
        montarMenus();

        auto* centro = new QWidget(this);
        auto* raiz = new QVBoxLayout(centro);
        raiz->setContentsMargins(tema::margemJanela, tema::margemJanela, tema::margemJanela,
                                 tema::espacoCurto);
        raiz->setSpacing(tema::espacoGrupo);

        // Top bar: path field, Open, Reopen.
        auto* barraTopo = new QHBoxLayout;
        barraTopo->setSpacing(tema::espacoGrupo);
        caminho_ = new QLineEdit;
        caminho_->setObjectName(QStringLiteral("campoCaminho"));
        caminho_->setPlaceholderText(
            QStringLiteral("Caminho do arquivo .accdb / .mdb / .duckdb / .sqlite / .db"));
        botaoAbrir_ = new QPushButton(QStringLiteral("Abrir..."));
        botaoAbrir_->setObjectName(QStringLiteral("botaoAbrir"));
        botaoReabrir_ = new QPushButton(QStringLiteral("Reabrir"));
        botaoReabrir_->setObjectName(QStringLiteral("botaoReabrir"));
        botaoReabrir_->setEnabled(false);
        barraTopo->addWidget(caminho_, 1);
        barraTopo->addWidget(botaoAbrir_);
        barraTopo->addWidget(botaoReabrir_);
        raiz->addLayout(barraTopo);

        // Main splitter: table catalog on left, tabs on right.
        abas_ = new QTabWidget;
        abas_->setObjectName(QStringLiteral("abasPrincipais"));
        abas_->addTab(criarAbaDados(), QStringLiteral("Dados"));
        abas_->addTab(criarAbaSchema(), QStringLiteral("Schema"));
        abas_->addTab(criarAbaSql(), QStringLiteral("SQL"));
        painelTermos_ = new PainelPesquisaAvancada;
        painelTermos_->setObjectName(QStringLiteral("painelPesquisaAvancada"));
        abas_->addTab(painelTermos_, QStringLiteral("Pesquisa Avancada"));

        auto* divisor = new QSplitter;
        divisor->addWidget(criarPainelTabelas());
        divisor->addWidget(abas_);
        divisor->setStretchFactor(1, 1);
        divisor->setSizes({tema::larguraPainelTabelas, tema::larguraPainelDados});
        divisor->setChildrenCollapsible(false);

        painelLog_ = new PainelLog;
        painelLog_->setObjectName(QStringLiteral("painelLog"));
        painelLog_->setVisible(false);

        auto* divisorVertical = new QSplitter(Qt::Vertical);
        divisorVertical->addWidget(divisor);
        divisorVertical->addWidget(painelLog_);
        divisorVertical->setStretchFactor(0, 1);
        divisorVertical->setSizes({tema::alturaConteudoPrincipal, tema::alturaPainelLog});
        divisorVertical->setChildrenCollapsible(false);

        raiz->addWidget(divisorVertical, 1);
        setCentralWidget(centro);

        // Status bar with comfortable padding.
        statusBar()->setObjectName(QStringLiteral("barraStatus"));
        statusBar()->setSizeGripEnabled(false);
        mensagemStatus_ = new QLabel(QStringLiteral("Nenhum banco aberto."));
        mensagemStatus_->setContentsMargins(tema::respiroStatusX, tema::respiroStatusY,
                                            tema::respiroStatusX, tema::respiroStatusY);
        statusBar()->addWidget(mensagemStatus_, 1);

        conectarSinais();
        atualizarDicaFiltro();
        atualizarControlesPaginacao();
        atualizarAcoesExportacao();
    }

    void JanelaPrincipal::montarMenus() {
        QMenu* menuArquivo = menuBar()->addMenu(QStringLiteral("&Arquivo"));
        QAction* acaoAbrir = menuArquivo->addAction(QStringLiteral("Abrir..."), QKeySequence::Open);
        connect(acaoAbrir, &QAction::triggered, this, &JanelaPrincipal::escolherArquivo);

        QAction* acaoReabrir =
            menuArquivo->addAction(QStringLiteral("Reabrir"), QKeySequence::Refresh);
        connect(acaoReabrir, &QAction::triggered, this, &JanelaPrincipal::reabrirBanco);

        acaoSalvarSqlite_ = menuArquivo->addAction(
            QStringLiteral("Salvar banco como..."), QKeySequence(QStringLiteral("Ctrl+Shift+S")));
        acaoSalvarSqlite_->setObjectName(QStringLiteral("acaoSalvarSqlite"));
        acaoSalvarSqlite_->setEnabled(false);
        connect(acaoSalvarSqlite_, &QAction::triggered, this, &JanelaPrincipal::salvarComoSqlite);

        QAction* acaoFechar =
            menuArquivo->addAction(QStringLiteral("Fechar banco"), QKeySequence::Close);
        connect(acaoFechar, &QAction::triggered, this, &JanelaPrincipal::fecharBanco);

        menuArquivo->addSeparator();
        QAction* acaoSair = menuArquivo->addAction(QStringLiteral("Sair"), QKeySequence::Quit);
        connect(acaoSair, &QAction::triggered, this, &QWidget::close);

        QMenu* menuExportar = menuBar()->addMenu(QStringLiteral("E&xportar"));
        acaoExportarTabelaCsv_ =
            menuExportar->addAction(QStringLiteral("Tabela atual (CSV / Excel / DuckDB)..."));
        acaoExportarTabelaCsv_->setObjectName(QStringLiteral("acaoExportarTabelaCsv"));
        acaoExportarTabelaCsv_->setEnabled(false);
        connect(acaoExportarTabelaCsv_, &QAction::triggered, this,
                &JanelaPrincipal::exportarTabelaAtualCsv);

        acaoExportarSqlCsv_ =
            menuExportar->addAction(QStringLiteral("Resultado SQL (CSV / Excel / DuckDB)..."));
        acaoExportarSqlCsv_->setObjectName(QStringLiteral("acaoExportarSqlCsv"));
        acaoExportarSqlCsv_->setEnabled(false);
        connect(acaoExportarSqlCsv_, &QAction::triggered, this,
                &JanelaPrincipal::exportarSqlAtualCsv);

        menuExportar->addSeparator();
        acaoExportarBancoXlsx_ =
            menuExportar->addAction(QStringLiteral("Banco inteiro (Excel .xlsx)..."));
        acaoExportarBancoXlsx_->setObjectName(QStringLiteral("acaoExportarBancoXlsx"));
        acaoExportarBancoXlsx_->setEnabled(false);
        connect(acaoExportarBancoXlsx_, &QAction::triggered, this,
                &JanelaPrincipal::exportarBancoXlsxMenu);

        acaoExportarBancoDuckDb_ =
            menuExportar->addAction(QStringLiteral("Banco inteiro (DuckDB .duckdb)..."));
        acaoExportarBancoDuckDb_->setObjectName(QStringLiteral("acaoExportarBancoDuckDb"));
        acaoExportarBancoDuckDb_->setEnabled(false);
        connect(acaoExportarBancoDuckDb_, &QAction::triggered, this,
                &JanelaPrincipal::exportarBancoDuckDbMenu);

        acaoExportarPastaCsv_ =
            menuExportar->addAction(QStringLiteral("Todas as tabelas (pasta de CSVs)..."));
        acaoExportarPastaCsv_->setObjectName(QStringLiteral("acaoExportarPastaCsv"));
        acaoExportarPastaCsv_->setEnabled(false);
        connect(acaoExportarPastaCsv_, &QAction::triggered, this,
                &JanelaPrincipal::exportarBancoPastaCsvMenu);

        QMenu* menuExibir = menuBar()->addMenu(QStringLiteral("&Exibir"));
        QAction* acaoClaro = menuExibir->addAction(QStringLiteral("Tema claro"));
        connect(acaoClaro, &QAction::triggered, this, [this] { alternarTema(false); });
        QAction* acaoEscuro = menuExibir->addAction(QStringLiteral("Tema escuro"));
        connect(acaoEscuro, &QAction::triggered, this, [this] { alternarTema(true); });

        menuExibir->addSeparator();
        acaoToggleLog_ = menuExibir->addAction(QStringLiteral("Painel de log"));
        acaoToggleLog_->setObjectName(QStringLiteral("acaoToggleLog"));
        acaoToggleLog_->setCheckable(true);
        acaoToggleLog_->setChecked(false);
        connect(acaoToggleLog_, &QAction::toggled, this,
                [this](bool visivel) { painelLog_->setVisible(visivel); });
    }

    QWidget* JanelaPrincipal::criarPainelTabelas() {
        auto* painel = new QWidget;
        auto* layout = new QVBoxLayout(painel);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(tema::espacoCurto);

        filtroTabelas_ = new QLineEdit;
        filtroTabelas_->setObjectName(QStringLiteral("filtroTabelas"));
        filtroTabelas_->setClearButtonEnabled(true);

        modeloTabelas_ = new ModeloListaTabelas(this);
        proxyTabelas_ = new QSortFilterProxyModel(this);
        proxyTabelas_->setSourceModel(modeloTabelas_);
        proxyTabelas_->setFilterKeyColumn(ModeloListaTabelas::ColunaNome);
        proxyTabelas_->setSortRole(ModeloListaTabelas::OrdenacaoRole);

        listaTabelas_ = new QTreeView;
        listaTabelas_->setObjectName(QStringLiteral("listaTabelas"));
        listaTabelas_->setModel(proxyTabelas_);
        listaTabelas_->setRootIsDecorated(false);
        listaTabelas_->setAlternatingRowColors(true);
        listaTabelas_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        listaTabelas_->setSelectionBehavior(QAbstractItemView::SelectRows);
        listaTabelas_->setSortingEnabled(true);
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
        layout->setContentsMargins(tema::espacoGrupo, tema::espacoGrupo, tema::espacoGrupo,
                                   tema::espacoCurto);
        layout->setSpacing(tema::espacoCurto);

        // Search + page size + pagination row.
        auto* controles = new QHBoxLayout;
        controles->setSpacing(tema::espacoGrupo);

        buscaDados_ = new QLineEdit;
        buscaDados_->setObjectName(QStringLiteral("buscaDados"));
        buscaDados_->setClearButtonEnabled(true);
        buscaDados_->setPlaceholderText(QStringLiteral("Pesquisar na tabela atual..."));

        timerBusca_ = new QTimer(this);
        timerBusca_->setSingleShot(true);
        timerBusca_->setInterval(atrasoBusca);

        auto* rotuloLinhas = new QLabel(QStringLiteral("Linhas:"));
        seletorLinhas_ = new QComboBox;
        seletorLinhas_->setObjectName(QStringLiteral("seletorLinhas"));
        for (const int n : {50, 100, 500, 1000}) {
            seletorLinhas_->addItem(QString::number(n), n);
        }
        seletorLinhas_->setCurrentIndex(1); // 100

        botaoAnterior_ = new QPushButton(QStringLiteral("Anterior"));
        botaoAnterior_->setObjectName(QStringLiteral("botaoPaginaAnterior"));
        botaoProxima_ = new QPushButton(QStringLiteral("Proxima"));
        botaoProxima_->setObjectName(QStringLiteral("botaoProximaPagina"));

        controles->addWidget(buscaDados_, 1);
        controles->addWidget(rotuloLinhas);
        controles->addWidget(seletorLinhas_);
        controles->addWidget(botaoAnterior_);
        controles->addWidget(botaoProxima_);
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
        gradeDados_->setModel(modeloDados_);
        configurarGradePadrao(gradeDados_);
        gradeDados_->horizontalHeader()->setSectionsClickable(true);
        gradeDados_->horizontalHeader()->setSortIndicatorShown(false);
        gradeDados_->setContextMenuPolicy(Qt::CustomContextMenu);

        rodapeDados_ = new QLabel;
        layout->addWidget(gradeDados_, 1);
        layout->addWidget(rodapeDados_);
        return aba;
    }

    QWidget* JanelaPrincipal::criarAbaSchema() {
        auto* aba = new QWidget;
        auto* layout = new QVBoxLayout(aba);
        layout->setContentsMargins(tema::espacoGrupo, tema::espacoGrupo, tema::espacoGrupo,
                                   tema::espacoCurto);
        layout->setSpacing(tema::espacoCurto);

        modeloSchema_ = new ModeloPaginaTabela(this);
        gradeSchema_ = new QTableView;
        gradeSchema_->setObjectName(QStringLiteral("gradeSchema"));
        gradeSchema_->setModel(modeloSchema_);
        configurarGradePadrao(gradeSchema_);
        gradeSchema_->horizontalHeader()->setStretchLastSection(true);
        layout->addWidget(gradeSchema_, 1);
        return aba;
    }

    QWidget* JanelaPrincipal::criarAbaSql() {
        auto* aba = new QWidget;
        auto* layout = new QVBoxLayout(aba);
        layout->setContentsMargins(tema::espacoGrupo, tema::espacoGrupo, tema::espacoGrupo,
                                   tema::espacoCurto);
        layout->setSpacing(tema::espacoCurto);

        editorSql_ = new QPlainTextEdit;
        editorSql_->setObjectName(QStringLiteral("editorSql"));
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
        gradeSql_->setModel(modeloSql_);
        configurarGradePadrao(gradeSql_);

        layout->addWidget(editorSql_);
        layout->addLayout(barraSql);
        layout->addWidget(gradeSql_, 1);

        auto* atalho = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Return")), editorSql_);
        connect(atalho, &QShortcut::activated, this, &JanelaPrincipal::executarConsultaSql);
        return aba;
    }

    void JanelaPrincipal::conectarSinais() {
        connect(botaoAbrir_, &QPushButton::clicked, this, &JanelaPrincipal::escolherArquivo);
        connect(botaoReabrir_, &QPushButton::clicked, this, &JanelaPrincipal::reabrirBanco);
        connect(caminho_, &QLineEdit::returnPressed, this,
                [this] { abrirBanco(caminho_->text().trimmed()); });

        connect(filtroTabelas_, &QLineEdit::textChanged, this, [this](const QString& txt) {
            proxyTabelas_->setFilterRegularExpression(filtroMultiPalavraRegex(txt));
        });
        connect(listaTabelas_->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
                &JanelaPrincipal::aoTabelaSelecionada);

        connect(buscaDados_, &QLineEdit::textChanged, this, [this] { timerBusca_->start(); });
        connect(timerBusca_, &QTimer::timeout, this, [this] {
            deslocamentoAtual_ = 0;
            solicitarPaginaAtual();
        });
        connect(seletorLinhas_, &QComboBox::currentIndexChanged, this, [this] {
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
        connect(botaoLimparFiltros_, &QPushButton::clicked, this, [this] {
            filtrosAtivos_.clear();
            deslocamentoAtual_ = 0;
            atualizarBarraFiltros();
            solicitarPaginaAtual();
        });

        connect(gradeDados_->horizontalHeader(), &QHeaderView::sectionClicked, this,
                &JanelaPrincipal::aoCabecalhoClicado);
        connect(gradeDados_, &QTableView::customContextMenuRequested, this,
                &JanelaPrincipal::abrirMenuCelula);
        connect(botaoExecutarSql_, &QPushButton::clicked, this,
                &JanelaPrincipal::executarConsultaSql);
        connect(painelTermos_, &PainelPesquisaAvancada::etapasPesquisaSolicitada, this,
                [this](const QList<EtapaPesquisaTermos>& etapas, const QString& tabelaRestrita) {
                    controlador_.pesquisarEtapasTermos(etapas, tabelaRestrita);
                });
        connect(painelTermos_, &PainelPesquisaAvancada::exportacaoCsvSolicitada, this,
                &JanelaPrincipal::exportarTermosCsv);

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
            mensagemStatus_->setText(QStringLiteral("Aguarde a conclusao do salvamento em andamento."));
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
        QMessageBox caixa(this);
        caixa.setIcon(QMessageBox::Question);
        caixa.setWindowTitle(QStringLiteral("Conversao Access nao salva"));
        caixa.setText(QStringLiteral(
            "O banco Access convertido esta em arquivo temporario e ainda nao foi salvo como SQLite."));
        caixa.setInformativeText(QStringLiteral("Deseja salvar uma copia SQLite antes de continuar?"));
        QPushButton* botaoSalvar =
            caixa.addButton(QStringLiteral("Salvar..."), QMessageBox::AcceptRole);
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
        const QString destino = QFileDialog::getSaveFileName(
            this, QStringLiteral("Salvar como SQLite"), sugerido,
            QStringLiteral("SQLite (*.sqlite *.db);;Todos os arquivos (*)"));
        if (destino.isEmpty()) {
            return false;
        }
        acaoAposSalvar_ = acao;
        caminhoAposSalvar_ = caminhoAlvo;
        mensagemStatus_->setText(QStringLiteral("Salvando SQLite em %1...").arg(destino));
        controlador_.salvarCopiaSqlite(destino);
        return false;
    }

    void JanelaPrincipal::abrirBanco(const QString& caminho) {
        if (caminho.isEmpty()) {
            return;
        }
        if (acaoAposSalvar_ != AcaoAposSalvar::Nenhuma) {
            mensagemStatus_->setText(QStringLiteral("Aguarde a conclusao do salvamento em andamento."));
            return;
        }
        if (!confirmarDescarteConversao(AcaoAposSalvar::AbrirBanco, caminho)) {
            return;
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
            mensagemStatus_->setText(QStringLiteral("Aguarde a conclusao do salvamento em andamento."));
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
        tabelaAtual_.clear();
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
        botaoReabrir_->setEnabled(false);
        botaoExecutarSql_->setEnabled(false);
        atualizarBarraFiltros();
        atualizarControlesPaginacao();
        atualizarAcoesExportacao();
        atualizarDicaFiltro();
        atualizarTituloJanela();
        mensagemStatus_->setText(QStringLiteral("Banco fechado."));
        painelLog_->registrar(QStringLiteral("INFO"), QStringLiteral("Banco fechado."));
    }

    bool JanelaPrincipal::confirmarMarcadasPesquisaAvancada(const QString& titulo,
                                                            const QString& rotuloCompleto) {
        if (!painelTermos_ || !painelTermos_->temLinhasMarcadas()) {
            return true;
        }
        const auto escolha = painelTermos_->perguntarEscopoMarcadas(
            titulo, QStringLiteral("Exportar somente marcadas da Pesquisa Avancada (CSV)..."),
            rotuloCompleto);
        if (escolha == PainelPesquisaAvancada::EscolhaMarcadas::SomenteMarcadas) {
            exportarTermosCsv(painelTermos_->paginaMarcadasPreferencial());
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
        const QFileInfo info(caminhoAtual_);
        const QString sugerido = info.completeBaseName() + QStringLiteral(".sqlite");
        const QString destino = QFileDialog::getSaveFileName(
            this, QStringLiteral("Salvar banco como"), sugerido,
            QStringLiteral("SQLite (*.sqlite *.db);;"
                           "DuckDB (*.duckdb);;"
                           "Excel (*.xlsx);;"
                           "Todos os arquivos (*)"));
        if (destino.isEmpty()) {
            return;
        }
        mensagemStatus_->setText(QStringLiteral("Salvando banco em %1...").arg(destino));
        controlador_.salvarCopiaSqlite(destino);
    }

    void JanelaPrincipal::exportarTabelaAtualCsv() {
        if (tabelaAtual_.isEmpty()) {
            return;
        }
        if (!confirmarMarcadasPesquisaAvancada(QStringLiteral("Exportar tabela atual"),
                                               QStringLiteral("Exportar tabela atual completa"))) {
            return;
        }
        const QString sugerido = tabelaAtual_ + QStringLiteral(".csv");
        const QString destino = QFileDialog::getSaveFileName(
            this, QStringLiteral("Exportar tabela atual"), sugerido,
            QStringLiteral("CSV (*.csv);;"
                           "Excel (*.xlsx);;"
                           "DuckDB (*.duckdb);;"
                           "SQLite (*.sqlite *.db);;"
                           "Todos os arquivos (*)"));
        if (destino.isEmpty()) {
            return;
        }
        mensagemStatus_->setText(
            QStringLiteral("Exportando %1 para %2...").arg(tabelaAtual_, destino));
        controlador_.exportarTabelaCsv(montarConsultaAtual(), destino);
    }

    void JanelaPrincipal::exportarSqlAtualCsv() {
        const QString sql = editorSql_->toPlainText().trimmed();
        if (caminhoAtual_.isEmpty() || sql.isEmpty()) {
            return;
        }
        if (!confirmarMarcadasPesquisaAvancada(
                QStringLiteral("Exportar resultado SQL"),
                QStringLiteral("Exportar resultado SQL completo"))) {
            return;
        }
        const QString destino = QFileDialog::getSaveFileName(
            this, QStringLiteral("Exportar resultado SQL"), QStringLiteral("consulta.csv"),
            QStringLiteral("CSV (*.csv);;"
                           "Excel (*.xlsx);;"
                           "DuckDB (*.duckdb);;"
                           "SQLite (*.sqlite *.db);;"
                           "Todos os arquivos (*)"));
        if (destino.isEmpty()) {
            return;
        }
        mensagemStatus_->setText(QStringLiteral("Exportando resultado SQL..."));
        controlador_.exportarSqlCsv(sql, destino);
    }

    void JanelaPrincipal::exportarBancoXlsxMenu() {
        if (caminhoAtual_.isEmpty()) {
            return;
        }
        if (!confirmarMarcadasPesquisaAvancada(
                QStringLiteral("Exportar banco para Excel"),
                QStringLiteral("Exportar banco completo para Excel"))) {
            return;
        }
        const QString sugerido =
            QFileInfo(caminhoAtual_).completeBaseName() + QStringLiteral(".xlsx");
        QString destino = QFileDialog::getSaveFileName(
            this, QStringLiteral("Exportar banco inteiro para Excel"), sugerido,
            QStringLiteral("Excel (*.xlsx);;Todos os arquivos (*)"));
        if (destino.isEmpty()) {
            return;
        }
        if (QFileInfo(destino).suffix().isEmpty()) {
            destino.append(QStringLiteral(".xlsx"));
        }
        mensagemStatus_->setText(QStringLiteral("Exportando banco para Excel: %1...").arg(destino));
        controlador_.exportarBancoArquivo(destino);
    }

    void JanelaPrincipal::exportarBancoDuckDbMenu() {
        if (caminhoAtual_.isEmpty()) {
            return;
        }
        if (!confirmarMarcadasPesquisaAvancada(
                QStringLiteral("Exportar banco para DuckDB"),
                QStringLiteral("Exportar banco completo para DuckDB"))) {
            return;
        }
        const QString sugerido =
            QFileInfo(caminhoAtual_).completeBaseName() + QStringLiteral(".duckdb");
        QString destino = QFileDialog::getSaveFileName(
            this, QStringLiteral("Exportar banco inteiro para DuckDB"), sugerido,
            QStringLiteral("DuckDB (*.duckdb);;Todos os arquivos (*)"));
        if (destino.isEmpty()) {
            return;
        }
        if (QFileInfo(destino).suffix().isEmpty()) {
            destino.append(QStringLiteral(".duckdb"));
        }
        mensagemStatus_->setText(
            QStringLiteral("Exportando banco para DuckDB: %1...").arg(destino));
        controlador_.exportarBancoArquivo(destino);
    }

    void JanelaPrincipal::exportarBancoPastaCsvMenu() {
        if (caminhoAtual_.isEmpty()) {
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
        mensagemStatus_->setText(
            QStringLiteral("Exportando todas as tabelas para %1...").arg(pasta));
        controlador_.exportarBancoPastaCsv(pasta);
    }

    void JanelaPrincipal::exportarTermosCsv(const PaginaDados& pagina) {
        if (pagina.colunas.isEmpty()) {
            return;
        }
        const QString base =
            pagina.tabela.isEmpty() ? QStringLiteral("pesquisa_termos") : pagina.tabela;
        const QString destino = QFileDialog::getSaveFileName(
            this, QStringLiteral("Exportar pesquisa avancada"),
            base + QStringLiteral("_termos.csv"),
            QStringLiteral("CSV (*.csv);;"
                           "Excel (*.xlsx);;"
                           "DuckDB (*.duckdb);;"
                           "SQLite (*.sqlite *.db);;"
                           "Todos os arquivos (*)"));
        if (destino.isEmpty()) {
            return;
        }
        mensagemStatus_->setText(QStringLiteral("Exportando resultado da pesquisa..."));
        controlador_.exportarPaginaCsv(pagina, destino);
    }

    void JanelaPrincipal::alternarTema(bool escuro) {
        temaEscuro_ = tema::aplicar(*qApp, escuro ? tema::Modo::Escuro : tema::Modo::Claro);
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
                QStringLiteral("Banco Access convertido em temporario: %1").arg(caminhoEfetivo));
        }
    }

    void JanelaPrincipal::aoMotorAberto(const QString& descricaoMotor) {
        descricaoMotor_ = descricaoMotor;
        painelLog_->registrar(QStringLiteral("INFO"),
                              QStringLiteral("Motor ativo: %1").arg(descricaoMotor));
        atualizarTituloJanela();
    }

    void JanelaPrincipal::aoBancoAberto(const QString& caminho,
                                        const QList<EntradaCatalogo>& entradas) {
        caminhoAtual_ = caminho;
        tabelaAtual_.clear();
        colunaOrdem_.clear();
        ordemDesc_ = false;
        deslocamentoAtual_ = 0;
        totalFiltradoAtual_ = 0;
        filtrosAtivos_.clear();
        modeloDados_->limpar();
        modeloSchema_->limpar();
        modeloSql_->limpar();
        painelTermos_->definirBancoAberto(true);
        painelTermos_->definirTabelaAtual({});
        rodapeDados_->clear();
        rodapeSql_->clear();

        modeloTabelas_->definirEntradas(entradas);
        botaoReabrir_->setEnabled(true);
        botaoExecutarSql_->setEnabled(true);
        atualizarBarraFiltros();
        atualizarAcoesExportacao();
        atualizarDicaFiltro();
        atualizarTituloJanela();

        mensagemStatus_->setText(
            QStringLiteral("%1 tabelas/visoes em %2 (contando linhas...)").arg(entradas.size()).arg(caminho));
        painelLog_->registrar(
            QStringLiteral("INFO"),
            QStringLiteral("Aberto %1 (%2 tabelas/visoes)").arg(caminho).arg(entradas.size()));
        if (proxyTabelas_->rowCount() > 0) {
            listaTabelas_->setCurrentIndex(proxyTabelas_->index(0, 0));
        }
    }

    void JanelaPrincipal::aoErroBanco(const QString& mensagem) {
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
        gradeDados_->resizeColumnsToContents();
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
        PaginaDados pag;
        pag.tabela = tabela;
        pag.colunas = {QStringLiteral("Coluna"), QStringLiteral("Tipo"), QStringLiteral("Nao nulo"),
                       QStringLiteral("Chave primaria")};
        pag.ehNumerica = {false, false, false, true};
        for (const ColunaEsquema& c : colunas) {
            pag.linhas.append({c.nome, c.tipo,
                               c.naoNulo ? QStringLiteral("Sim") : QStringLiteral("Nao"),
                               c.chavePrimaria > 0 ? QVariant(c.chavePrimaria) : QVariant()});
        }
        pag.totalFiltrado = pag.linhas.size();
        modeloSchema_->definirPagina(std::move(pag));
        gradeSchema_->resizeColumnsToContents();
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
        rodapeSql_->setText(QStringLiteral("Executando..."));
        controlador_.executarSql(sql, limiteLinhasSql);
    }

    void JanelaPrincipal::aoSqlExecutado(const PaginaDados& pagina, qint64 duracaoMs) {
        const qint64 n = pagina.linhas.size();
        const bool trunc = pagina.truncado;
        modeloSql_->definirPagina(pagina);
        gradeSql_->resizeColumnsToContents();
        rodapeSql_->setText(trunc ? QStringLiteral("%1 linhas (limite atingido) em %2 ms")
                                        .arg(formatarNumero(n), formatarNumero(duracaoMs))
                                  : QStringLiteral("%1 linhas em %2 ms")
                                        .arg(formatarNumero(n), formatarNumero(duracaoMs)));
    }

    void JanelaPrincipal::aoErroSql(const QString& mensagem) {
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
        mensagemStatus_->setText(
            QStringLiteral("Pesquisa avancada concluida: %1 tabela(s) em %2 ms.")
                .arg(resultado.tabelas.size())
                .arg(formatarNumero(duracaoMs)));
    }

    void JanelaPrincipal::aoExportacaoConcluida(const QString& destino, bool ok,
                                                const QString& erro) {
        const QString fmt = rotuloFormatoDestino(destino);
        if (ok) {
            mensagemStatus_->setText(QStringLiteral("%1 exportado em %2").arg(fmt, destino));
            painelLog_->registrar(QStringLiteral("INFO"),
                                  QStringLiteral("%1 exportado: %2").arg(fmt, destino));
        } else {
            mensagemStatus_->setText(QStringLiteral("Erro ao exportar %1: %2").arg(fmt, erro));
            painelLog_->registrar(QStringLiteral("ERRO"),
                                  QStringLiteral("Exportacao %1 falhou: %2").arg(fmt, erro));
        }
    }

    void JanelaPrincipal::aoCopiaSqliteSalva(const QString& destino, bool ok,
                                             const QString& erro) {
        const AcaoAposSalvar acaoPendente = std::exchange(acaoAposSalvar_, AcaoAposSalvar::Nenhuma);
        const QString proximoCaminho = std::exchange(caminhoAposSalvar_, {});
        const QString fmt = rotuloFormatoDestino(destino);
        if (ok) {
            conversaoNaoSalva_ = false;
            mensagemStatus_->setText(QStringLiteral("%1 salvo em %2").arg(fmt, destino));
            painelLog_->registrar(QStringLiteral("INFO"),
                                  QStringLiteral("Copia %1 salva: %2").arg(fmt, destino));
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
        QAction* acaoCopiarCelula = menu.addAction(QStringLiteral("Copiar celula"));
        QAction* acaoCopiarLinha = menu.addAction(QStringLiteral("Copiar linha (TSV)"));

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
        if (filtrosAtivos_.isEmpty()) {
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

    void JanelaPrincipal::atualizarAcoesExportacao() {
        const bool aberto = !caminhoAtual_.isEmpty();
        acaoSalvarSqlite_->setEnabled(aberto);
        acaoExportarTabelaCsv_->setEnabled(aberto && !tabelaAtual_.isEmpty());
        acaoExportarSqlCsv_->setEnabled(aberto);
        acaoExportarBancoXlsx_->setEnabled(aberto);
        acaoExportarBancoDuckDb_->setEnabled(aberto);
        acaoExportarPastaCsv_->setEnabled(aberto);
    }

    void JanelaPrincipal::atualizarTituloJanela() {
        if (caminhoAtual_.isEmpty()) {
            setWindowTitle(QStringLiteral("mdb2sql - C++/Qt6"));
        } else if (descricaoMotor_.isEmpty()) {
            setWindowTitle(QStringLiteral("%1 - mdb2sql - C++/Qt6")
                               .arg(QFileInfo(caminhoAtual_).fileName()));
        } else {
            setWindowTitle(QStringLiteral("%1 [%2] - mdb2sql - C++/Qt6")
                               .arg(QFileInfo(caminhoAtual_).fileName(), descricaoMotor_));
        }
    }

} // namespace mdb2sql
