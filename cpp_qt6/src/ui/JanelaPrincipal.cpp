#include "ui/JanelaPrincipal.h"

#include "infra/Exportador.h"
#include "ui/BotaoAngulo.h"
#include "ui/Caixas.h"
#include "ui/ListaTabelas.h"
#include "ui/PainelLog.h"
#include "ui/PainelPesquisaAvancada.h"
#include "ui/RotuloElidido.h"
#include "ui/Tema.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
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
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <utility>

namespace mdb2sql {

    namespace {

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
        barraTopo->setContentsMargins(tema::margemLateral, 10, tema::margemLateral, tema::espacoGrupo);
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
        layoutArea->setContentsMargins(tema::margemLateral, tema::espacoCurto, tema::margemLateral, 0);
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
        layoutStatus->setSpacing(tema::espacoStatus);
        botaoLogStatus_ = new BotaoAngulo(QStringLiteral("Mostrar ou ocultar log"));
        botaoLogStatus_->setObjectName(QStringLiteral("botaoLogStatus"));
        mensagemStatus_ = new RotuloElidido(kNenhumBancoAberto.toString());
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

        conectarSinais();
        atualizarDicaFiltro();
        atualizarControlesPaginacao();
        atualizarAcoesExportacao();
        listaTabelas_->setFocus();
    }

    void JanelaPrincipal::conectarSinais() {
        connect(botaoAbrir_, &QPushButton::clicked, this, &JanelaPrincipal::escolherArquivo);
        connect(botaoCancelar_, &QToolButton::clicked, this, &JanelaPrincipal::cancelarTrabalho);
        connect(botaoLogStatus_, &QToolButton::toggled, this,
                &JanelaPrincipal::definirVisibilidadeLog);
        connect(painelLog_, &PainelLog::recolher, this, [this] { definirVisibilidadeLog(false); });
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
        if (aberturaEmAndamento_) {
            cancelarTrabalho(); // the previous file is back, and it may still be unsaved
        }
        if (exportacaoEmAndamento_) {
            const QString texto =
                QStringLiteral("Sair cancela a exportação de %1.").arg(destinoEmAndamento_);
            if (perguntar(this, {.titulo = QStringLiteral("Exportação em andamento"),
                                 .texto = texto,
                                 .botoes = {QStringLiteral("Voltar"), QStringLiteral("Sair")},
                                 .larguraDeSaida = true}) != 1) {
                evento->ignore();
                return;
            }
            if (exportacaoEmAndamento_) { // it may have ended while the question was open
                cancelarTrabalho();
                if (conversaoNaoSalva_) { // the next question can only save after the export stops
                    fecharAposCancelar_ = true;
                    evento->ignore();
                    return;
                }
            }
        }
        // Only the exit asks about the converted Access file; canceling the save dialog asks again.
        while (conversaoNaoSalva_) {
            const int resposta = perguntar(
                this, {.titulo = QStringLiteral("Banco não salvo"),
                       .texto = QStringLiteral("Salvar o SQLite convertido de %1 antes de sair?")
                                    .arg(QFileInfo(caminhoAtual_).completeBaseName()),
                       .botoes = {QStringLiteral("Salvar"), QStringLiteral("Voltar"), QStringLiteral("Sair")},
                       .padrao = 2,
                       .escape = 1,
                       .botoesAEsquerda = 1,
                       .larguraDeSaida = true});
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
        const QString texto = QStringLiteral("Abrindo: %1").arg(QFileInfo(caminho).fileName());
        mensagemStatus_->setText(texto);
        painelLog_->registrar(QStringLiteral("INFO"), texto);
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
        const QString fechado = QStringLiteral("%1 fechado").arg(QFileInfo(caminhoAtual_).fileName());
        controlador_.fecharBanco();
        caminhoAtual_.clear();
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
        mensagemStatus_->setText(fechado);
        painelLog_->registrar(QStringLiteral("INFO"), fechado);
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
        buscaDados_->setPlaceholderText(QStringLiteral("Pesquisar na tabela atual"));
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

    void JanelaPrincipal::mostrarSobre() {
        if (dialogoSobre_) {
            dialogoSobre_->raise();
            dialogoSobre_->activateWindow();
            return;
        }
        auto* dialogo = criarSobre(this);
        dialogoSobre_ = dialogo;
        dialogo->show();
        dialogo->raise();
        dialogo->activateWindow();
    }

    void JanelaPrincipal::aoProgressoConversao(int atual, int total, const QString& tabela) {
        mensagemStatus_->setText(QStringLiteral("Convertendo %1: tabela %2 de %3 (%4)")
                                     .arg(QFileInfo(caminho_->text()).fileName())
                                     .arg(atual)
                                     .arg(total)
                                     .arg(tabela));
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
        if (descricaoMotor.isEmpty()) {
            rotuloMotorStatus_->clear();
            return;
        }
        const QString texto = QStringLiteral("Aberto via %1").arg(descricaoMotor) +
                              (conversaoNaoSalva_ ? QStringLiteral(", convertido para SQLite") : QString());
        rotuloMotorStatus_->setText(texto);
        painelLog_->registrar(QStringLiteral("INFO"), texto);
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
        caminho_->setText(QDir::toNativeSeparators(caminho)); // a late cancel had put the previous path back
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

        const QString aberto = textoBancoAberto(caminho, static_cast<int>(entradas.size()));
        mensagemStatus_->setText(aberto);
        painelLog_->registrar(QStringLiteral("INFO"), aberto);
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

    void JanelaPrincipal::aoTermosPesquisados(const ResultadoPesquisaTermos& resultado,
                                              qint64 duracaoMs) {
        painelTermos_->aplicarResultado(resultado, duracaoMs);
        for (const QString& aviso : resultado.avisos) {
            painelLog_->registrar(QStringLiteral("AVISO"), aviso);
        }
    }

    void JanelaPrincipal::atualizarTituloJanela() {
        const QString ver = QCoreApplication::applicationVersion();
        const QString marca = ver.isEmpty()
                                  ? QStringLiteral("mdb2sql - C++")
                                  : QStringLiteral("mdb2sql %1 - C++").arg(ver);
        setWindowTitle(caminhoAtual_.isEmpty()
                           ? marca
                           : QStringLiteral("%1 - %2").arg(QFileInfo(caminhoAtual_).fileName(), marca));
    }

} // namespace mdb2sql
