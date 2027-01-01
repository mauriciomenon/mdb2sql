#include "ui/JanelaPrincipal.h"

#include "dominio/Arquivos.h"
#include "dominio/Idioma.h"
#include "dominio/Formatacao.h"
#include "ui/BotaoAngulo.h"
#include "ui/CaixaAndamento.h"
#include "ui/Caixas.h"
#include "ui/Colunas.h"
#include "ui/ListaTabelas.h"
#include "ui/PainelLog.h"
#include "ui/PainelPesquisaAvancada.h"
#include "ui/RotuloElidido.h"
#include "ui/Tema.h"
#include "ui/Textos.h"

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
#include <QShortcut>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStatusBar>
#include <QStyleHints>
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
            return tn("status.loaded", totalTabelas).arg(QFileInfo(caminho).fileName(), formatarNumeroMilhar(totalTabelas));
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

    JanelaPrincipal::JanelaPrincipal(std::optional<tema::Modo> modo, QWidget* pai)
        : QMainWindow(pai), prefs_(lerPreferencias()), modoAtual_(modo.value_or(prefs_.modo)) {
        Idioma::instancia().definir(prefs_.lingua);
        carregarTextosDoQt();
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
        comNome(caminho_, "path.name");
        comDica(caminho_, "tip.open_path");
        caminho_->setFixedHeight(tema::alturaControle);
        comFundo(caminho_, "path.hint");
        botaoAbrir_ = comDica(comTexto(new QPushButton, "button.open"), "tip.open");
        botaoAbrir_->setObjectName(QStringLiteral("botaoAbrir"));
        botaoAbrir_->setFixedHeight(tema::alturaControle);
        botaoAbrir_->setMinimumWidth(tema::larguraBotaoComum());
        botaoExportar_ = comDica(comTexto(new QPushButton, "button.export"), "tip.export");
        botaoExportar_->setObjectName(QStringLiteral("botaoExportarTopo"));
        comNome(botaoExportar_, "export.tip_name");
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
        painelTermos_ = new PainelPesquisaAvancada;
        painelTermos_->setObjectName(QStringLiteral("painelPesquisaAvancada"));
        for (const auto& [aba, chave] : {std::pair{criarAbaDados(), "tab.data"}, {criarAbaSchema(), "tab.schema"},
                                         {criarAbaSql(), "tab.sql"}, {static_cast<QWidget*>(painelTermos_), "tab.terms"}}) {
            const int indice = abas_->addTab(aba, QString());
            traduzir(abas_, [this, indice, chave] { abas_->setTabText(indice, t(chave)); });
        }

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
        botaoLogStatus_ = new BotaoAngulo("log.toggle_tip");
        botaoLogStatus_->setObjectName(QStringLiteral("botaoLogStatus"));
        mensagemStatus_ = new RotuloElidido(t("status.empty"));
        mensagemStatus_->setObjectName(QStringLiteral("mensagemStatus"));
        rotuloMotorStatus_ = comDica(new QLabel, "status.reader_tip");
        rotuloMotorStatus_->setObjectName(QStringLiteral("rotuloMotorStatus"));
        layoutStatus->addWidget(botaoLogStatus_);
        layoutStatus->addWidget(mensagemStatus_, 1);
        botaoCancelar_ = new QToolButton;
        botaoCancelar_->setObjectName(QStringLiteral("botaoCancelarTrabalho"));
        comTexto(botaoCancelar_, "button.cancel");
        comDica(botaoCancelar_, "job.cancel_tip");
        botaoCancelar_->setFixedHeight(tema::tamanhoBotaoLogStatus);
        botaoCancelar_->hide();
        rotuloOcultas_ = new QLabel;
        rotuloOcultas_->setObjectName(QStringLiteral("rotuloOcultas"));
        rotuloOcultas_->hide();
        escCancela_ = new QShortcut(QKeySequence(Qt::Key_Escape), this);
        escCancela_->setObjectName(QStringLiteral("escCancela"));
        escCancela_->setEnabled(false);
        connect(escCancela_, &QShortcut::activated, this, &JanelaPrincipal::perguntarSeCancelaAbertura);
        barraEspera_ = criarBarraDeEspera();
        barraEspera_->setObjectName(QStringLiteral("barraEspera"));
        barraEspera_->setFixedWidth(tema::larguraBarraEspera);
        barraEspera_->hide();
        rotuloNaoLidos_ = comDica(new QLabel, "log.unread_tip");
        rotuloNaoLidos_->setObjectName(QStringLiteral("rotuloNaoLidos"));
        rotuloNaoLidos_->hide();
        layoutStatus->addWidget(barraEspera_);
        layoutStatus->addWidget(botaoCancelar_);
        layoutStatus->addWidget(rotuloNaoLidos_);
        layoutStatus->addWidget(rotuloOcultas_);
        layoutStatus->addWidget(rotuloMotorStatus_);
        layoutWrapStatus->addWidget(caixaStatus);
        raiz->addWidget(wrapStatus);

        setCentralWidget(centro);
        montarMenus();

        conectarSinais();
        painelTermos_->definirPreferencias(lerPreferenciasPesquisa());
        painelTermos_->definirLinhasNaTela([this] { return linhasPorPagina(painelTermos_->gradeResultado()); });
        painelTermos_->gradeResultado()->viewport()->installEventFilter(this);
        mostrarNulos();
        connect(abas_, &QTabWidget::currentChanged, this, &JanelaPrincipal::contarOcultas);
        connect(painelTermos_->colunas(), &ColunasDaGrade::mudou, this, &JanelaPrincipal::contarOcultas);
        for (QTableView* grade : {gradeDados_, gradeSchema_, gradeSql_, painelTermos_->gradeResultado()}) {
            grade->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(grade, &QTableView::customContextMenuRequested, this,
                    [this, grade](const QPoint& pos) { abrirMenuCelula(grade, pos); });
        }
        atualizarDicaFiltro();
        atualizarControlesPaginacao();
        atualizarAcoesExportacao();
        listaTabelas_->setFocus();
        connect(&Idioma::instancia(), &Idioma::mudou, this, &JanelaPrincipal::retraduzir);
    }

    // The texts made from the state of the window; the fixed ones follow the language by themselves (Textos.h).
    void JanelaPrincipal::retraduzir() {
        atualizarDicaFiltro();
        atualizarDicaBusca();
        atualizarBarraFiltros();
        atualizarRodapeDados();
        mostrarEsquema();
        mostrarMotor();
        mostrarNulos();
        contarOcultas();
        if (!trabalhando()) {
            mostrarArquivoAberto();
        }
    }

    void JanelaPrincipal::mostrarArquivoAberto() {
        mostrarMensagem(caminhoAtual_.isEmpty() ? t("status.empty") : textoBancoAberto(caminhoAtual_, modeloTabelas_->rowCount()),
                        NivelLog::Info);
        atualizarAlertas();
    }

    void JanelaPrincipal::conectarSinais() {
        connect(botaoAbrir_, &QPushButton::clicked, this, &JanelaPrincipal::escolherArquivo);
        connect(botaoCancelar_, &QToolButton::clicked, this, &JanelaPrincipal::cancelarTrabalho);
        connect(botaoLogStatus_, &QToolButton::toggled, this,
                &JanelaPrincipal::definirVisibilidadeLog);
        connect(painelLog_, &PainelLog::recolher, this, [this] { definirVisibilidadeLog(false); });
        connect(caminho_, &QLineEdit::returnPressed, this,
                [this] { abrirBanco(caminho_->text().trimmed()); });
        connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
            if (modoAtual_ == tema::Modo::Sistema) {
                tema::aplicar(*qApp, modoAtual_); // Windows changed between light and dark
            }
        });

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
        connect(buscaDados_, &QLineEdit::textEdited, this, [this] { voltarParaLista_->setVisible(false); });
        connect(buscaDados_, &QLineEdit::returnPressed, this, &JanelaPrincipal::procurar); // at once
        connect(timerBusca_, &QTimer::timeout, this, &JanelaPrincipal::procurar);
        connect(seletorLinhas_, &QComboBox::currentIndexChanged, this, [this](int indice) {
            if (indice >= 0 && indice < acoesLinhas_.size()) {
                acoesLinhas_.at(indice)->setChecked(true);
            }
            deslocamentoAtual_ = 0;
            solicitarPaginaAtual();
            painelTermos_->atualizarLinhasNaTela();
        });
        connect(botaoAnterior_, &QPushButton::clicked, this, [this] {
            deslocamentoAtual_ = std::max<qint64>(0, deslocamentoAtual_ - linhasPorPagina(gradeDados_));
            solicitarPaginaAtual();
        });
        connect(botaoProxima_, &QPushButton::clicked, this, [this] {
            // Right after the last row on the screen, the marked ones on top aside.
            const qint64 seguinte = deslocamentoAtual_ + modeloDados_->pagina().linhasDaConsulta;
            if (seguinte < totalFiltradoAtual_) {
                deslocamentoAtual_ = seguinte;
                solicitarPaginaAtual();
            }
        });
        connect(botaoLimparFiltros_, &QPushButton::clicked, this,
                &JanelaPrincipal::limparFiltrosAtivos);

        connect(gradeDados_->horizontalHeader(), &QHeaderView::sectionClicked, this,
                &JanelaPrincipal::aoCabecalhoClicado);
        connect(botaoExecutarSql_, &QPushButton::clicked, this,
                &JanelaPrincipal::executarConsultaSql);
        connect(editorSql_, &QPlainTextEdit::textChanged, this,
                &JanelaPrincipal::atualizarAcoesSql);
        connect(painelTermos_, &PainelPesquisaAvancada::etapasPesquisaSolicitada, this,
                [this](const QList<EtapaPesquisaTermos>& etapas, const QString& tabelaRestrita) {
                    controlador_.cancelarPesquisaTermos(); // one at a time
                    encerrarAndamento(andamentoTermos_);
                    andamentoTermos_ = new CaixaAndamento(this, t("terms.run"), t("terms.running"), [this] {
                        painelTermos_->cancelarPesquisa();
                        avisar(t("terms.cancelled"), NivelLog::Aviso);
                    });
                    controlador_.pesquisarEtapasTermos(etapas, tabelaRestrita);
                });
        connect(painelTermos_, &PainelPesquisaAvancada::pesquisaCancelada, this, [this] {
            controlador_.cancelarPesquisaTermos();
            encerrarAndamento(andamentoTermos_);
        });
        connect(&controlador_, &ControladorBanco::progressoTermos, this, [this](int atual, int total, const QString& tabela) {
            if (andamentoTermos_) {
                andamentoTermos_->avancar(atual, total,
                                          t("terms.progress").arg(formatarNumeroMilhar(atual), formatarNumeroMilhar(total), tabela));
            }
        });
        connect(painelTermos_, &PainelPesquisaAvancada::achadasSolicitadas, this, [this](const QString& tabela) {
            controlador_.lerAchadas(painelTermos_->etapasDoResultado(), tabela);
        });
        connect(&controlador_, &ControladorBanco::achadasLidas, this, [this](const PaginaDados& pagina, const QString& erro) {
            if (erro.isEmpty()) {
                painelTermos_->receberAchadas(pagina);
            } else {
                avisar(t("status.table_error").arg(erro), NivelLog::Erro);
            }
        });
        connect(painelTermos_, &PainelPesquisaAvancada::copiado, this, [this](const QString& aviso) { avisar(aviso, NivelLog::Info); });
        connect(painelLog_, &PainelLog::copiado, this, [this] { avisar(t("copied.log"), NivelLog::Info); });
        connect(&controlador_, &ControladorBanco::temporariosRemovidos, this, [this](int quantos) {
            registrar(tq("log.stale_removed", quantos), NivelLog::Info);
        });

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
        connect(&controlador_, &ControladorBanco::tabelasAchadas, this,
                &JanelaPrincipal::aoTabelasAchadas);
        connect(&controlador_, &ControladorBanco::tabelaNaoLida, this, [this](const QString& tabela, const QString& erro) {
            registrar(QStringLiteral("%1: %2").arg(tabela, erro), nivelDaNaoLida(tabela)); // the list, or the file, has no rows of it
        });
        connect(painelTermos_, &PainelPesquisaAvancada::disponibilidadePesquisaAlterada, this,
                &JanelaPrincipal::atualizarAcoesExportacao);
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
            mostrarMensagem(t("save.wait"), NivelLog::Info);
            evento->ignore();
            return;
        }
        if (aberturaEmAndamento_) {
            cancelarTrabalho(); // the previous file is back, and it may still be unsaved
        }
        if (exportacaoEmAndamento_) {
            const QString texto =
                t("export.run_text").arg(destinoEmAndamento_);
            if (perguntar(this, {.titulo = t("export.run_title"),
                                 .texto = texto,
                                 .botoes = {t("button.back"), t("button.exit")},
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
                this, {.titulo = t("converted.title"),
                       .texto = t("exit.text")
                                    .arg(QFileInfo(caminhoAtual_).completeBaseName()),
                       .botoes = {t("button.save"), t("button.back"), t("button.exit")},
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
        const QString arquivo = QFileDialog::getOpenFileName(this, t("dialog.open"), pastaDeAbrir(prefs_), t("filter.open"));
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
        mostrarEspera(true);
        avisar(t("status.loading").arg(QFileInfo(caminho).fileName()), NivelLog::Info);
        versaoPedida_ = versaoDoArquivo(caminho);
        lidoDe_ = conversaoSalva(caminho);
        controlador_.abrirBanco(caminho, lidoDe_);
    }

    void JanelaPrincipal::perguntarSeCancelaAbertura() {
        if (perguntar(this, {.titulo = t("dialog.open"),
                             .texto = t("dialog.cancel_open").arg(QFileInfo(caminho_->text()).fileName()),
                             .botoes = {t("button.yes"), t("button.no")},
                             .padrao = 1,
                             .escape = 1}) == 0 &&
            aberturaEmAndamento_) { // it may have ended while the question was open
            cancelarTrabalho();
        }
    }

    void JanelaPrincipal::cancelarTrabalho() {
        if (exportacaoEmAndamento_) {
            exportacaoCancelada_ = true;
            mostrarMensagem(t("export.cancelling"), NivelLog::Info);
            controlador_.cancelarExportacao();
            return;
        }
        if (!aberturaEmAndamento_) {
            return;
        }
        const QString texto = t("status.open_cancelled")
                                  .arg(QFileInfo(caminho_->text()).fileName());
        controlador_.cancelarAbertura();
        retomarBancoAnterior(texto, NivelLog::Aviso);
    }

    void JanelaPrincipal::retomarBancoAnterior(const QString& mensagem, NivelLog nivel) {
        aberturaEmAndamento_ = false;
        mostrarEspera(false);
        atualizarAcoesExportacao();
        if (!caminhoAtual_.isEmpty()) {
            // What the previous file was still loading ended with the failed or canceled open.
            caminho_->setText(QDir::toNativeSeparators(caminhoAtual_));
            solicitarPaginaAtual();
            if (!tabelaAtual_.isEmpty()) {
                controlador_.carregarEsquema(tabelaAtual_);
            }
            if (listaNaTela() && !achadas_) {
                procurar();
            }
            if (sqlRodando_) {
                controlador_.executarSql(sqlEmExecucao_, linhasPorPagina(gradeSql_));
            }
            painelTermos_->cancelarPesquisa();
        }
        avisar(mensagem, nivel);
    }

    void JanelaPrincipal::reabrirBanco() {
        abrirBanco(caminhoAtual_);
    }

    void JanelaPrincipal::fecharBanco() {
        if (trabalhando()) {
            return;
        }
        registrarDescarte();
        const QString fechado = t("status.closed").arg(QFileInfo(caminhoAtual_).fileName());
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
        motorAtual_.clear();
        mostrarMotor();
        avisar(fechado, NivelLog::Info);
    }

    void JanelaPrincipal::registrarDescarte() {
        if (conversaoNaoSalva_) {
            registrar(t("log.discarded").arg(QFileInfo(caminhoAtual_).fileName()), NivelLog::Info);
        }
    }

    void JanelaPrincipal::limparVista(bool mesmoArquivo) {
        tabelaAtual_.clear();

        controlador_.cancelarSql();
        sqlRodando_ = false;
        sqlEmExecucao_.clear();
        ultimaSqlExecutada_.clear();
        colunaOrdem_.clear();
        ordemDesc_ = false;
        deslocamentoAtual_ = 0;
        totalFiltradoAtual_ = 0;
        filtrosAtivos_.clear();
        mostrarEspera(false); // the page that was loading is of the file that is gone
        limparAchadas();
        limparMarcas();
        consultaNaTela_ = {};
        // F5: the hidden columns and the widths stay for the same table.
        colunasDados_->trocarLinhas(mesmoArquivo, [this] { modeloDados_->limpar(); });
        colunasSchema_->trocarLinhas(mesmoArquivo, [this] { modeloSchema_->limpar(); });
        modeloSql_->limpar();
        esquemaAtual_.clear();
        if (!mesmoArquivo) {
            tabelaNaGrade_.clear();
            tabelaNoSchema_.clear();
        }
        painelTermos_->definirTabelaAtual({});
        atualizarDicaBusca();
        rodapeDados_->clear();
        rodapeSql_->clear();
    }

    void JanelaPrincipal::mostrarMensagem(const QString& texto, NivelLog nivel) {
        const QString alerta = nivel == NivelLog::Erro    ? QStringLiteral("erro")
                               : nivel == NivelLog::Aviso ? QStringLiteral("aviso")
                                                          : QString();
        mensagemStatus_->setText(texto);
        if (mensagemStatus_->property("alerta").toString() != alerta) {
            mensagemStatus_->setProperty("alerta", alerta);
            mensagemStatus_->style()->unpolish(mensagemStatus_); // the style sheet chooses the color again
            mensagemStatus_->style()->polish(mensagemStatus_);
        }
    }

    void JanelaPrincipal::registrar(const QString& texto, NivelLog nivel) {
        painelLog_->registrar(nivel, texto);
        atualizarAlertas();
    }

    void JanelaPrincipal::avisar(const QString& texto, NivelLog nivel) {
        mostrarMensagem(texto, nivel);
        registrar(texto, nivel);
    }

    // With the Log hidden, the last unread error (or else warning) stays in the status bar, and how many there are.
    void JanelaPrincipal::atualizarAlertas() {
        const QStringList& erros = painelLog_->naoLidos(NivelLog::Erro);
        const QStringList& avisos = painelLog_->naoLidos(NivelLog::Aviso);
        const qsizetype quantos = erros.size() + avisos.size();
        rotuloNaoLidos_->setText(QStringLiteral("(%1)").arg(quantos));
        rotuloNaoLidos_->setVisible(quantos > 0);
        if (!erros.isEmpty()) {
            mostrarMensagem(erros.constLast(), NivelLog::Erro);
        } else if (!avisos.isEmpty()) {
            mostrarMensagem(avisos.constLast(), NivelLog::Aviso);
        }
    }

    void JanelaPrincipal::mostrarEspera(bool esperando) {
        timerEspera_->stop();
        escCancela_->setEnabled(aberturaEmAndamento_); // the only wait it cancels
        barraEspera_->setRange(0, 0);
        barraEspera_->setVisible(esperando || aberturaEmAndamento_);
    }

    void JanelaPrincipal::encerrarAndamento(QPointer<CaixaAndamento>& caixa) {
        if (caixa) {
            std::exchange(caixa, nullptr)->encerrar();
        }
    }

    void JanelaPrincipal::definirVisibilidadeLog(bool visivel) {
        if (painelLog_) {
            painelLog_->setVisible(visivel);
            if (visivel) {
                painelLog_->marcarLidos();
                erroSql_.clear();
            }
            atualizarAlertas();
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
        mostrarMensagem(t("status.converting")
                            .arg(QFileInfo(caminho_->text()).fileName(), QString::number(atual),
                                 QString::number(total), tabela),
                        NivelLog::Info);
        definirAndamento(barraEspera_, atual, total);
    }

    void JanelaPrincipal::aoOrigemBancoAtualizada(bool ehConvertido, const QString& caminhoEfetivo) {
        registrarDescarte(); // the converted file of the previous database is gone
        conversaoNaoSalva_ = ehConvertido;
        if (ehConvertido) {
            registrar(t("log.temporary").arg(caminhoEfetivo), NivelLog::Info);
        } else if (!lidoDe_.isEmpty() && mesmoCaminho(lidoDe_, caminhoEfetivo)) {
            const bool duckdb = formatoDoArquivo(lidoDe_) == FormatoArquivo::DuckDb;
            registrar(t("log.reused").arg(QFileInfo(caminho_->text()).fileName(),
                                          duckdb ? QStringLiteral("DuckDB") : QStringLiteral("SQLite"), QDir::toNativeSeparators(lidoDe_)),
                      NivelLog::Info);
        }
    }

    void JanelaPrincipal::aoMotorAberto(const QString& descricaoMotor) {
        motorAtual_ = descricaoMotor;
        motorConverteu_ = conversaoNaoSalva_;
        mostrarMotor();
        if (!motorAtual_.isEmpty()) {
            registrar(rotuloMotorStatus_->text(), NivelLog::Info);
        }
    }

    void JanelaPrincipal::mostrarMotor() {
        rotuloMotorStatus_->setText(
            motorAtual_.isEmpty() ? QString()
                                  : t(motorConverteu_ ? "status.reader_converted" : "status.reader").arg(motorAtual_));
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
        versaoAtual_ = versaoPedida_;
        limparVista(mesmoBanco);
        if (!mesmoBanco) {
            filtroTabelas_->clear();
            buscaDados_->blockSignals(true);
            buscaDados_->clear();
            buscaDados_->blockSignals(false);
            timerBusca_->stop();
            definirEscopo(prefs_.soTabelaAtual);
        }
        painelTermos_->limpar();
        painelTermos_->definirBancoAberto(true);

        modeloTabelas_->definirEntradas(entradas);
        ajustarNomeMaisLongo();
        listaArrastada_ = listaArrastada_ && mesmoBanco;
        ajustarLarguraLista();
        atualizarAcoesSql();
        atualizarBarraFiltros();
        atualizarAcoesExportacao();
        atualizarDicaFiltro();
        atualizarTituloJanela();

        avisar(textoBancoAberto(caminho, static_cast<int>(entradas.size())), NivelLog::Info);
        if (entradas.isEmpty()) {
            rodapeDados_->setText(t("status.no_tables"));
        }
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
        if (procurandoEmTodas()) {
            procurar(); // F5 with the list on the screen: made again from the file read now
        }
    }

    void JanelaPrincipal::aoErroBanco(const QString& mensagem) {
        retomarBancoAnterior(t("status.open_failed").arg(mensagem), NivelLog::Erro);
    }

    void JanelaPrincipal::aoTermosPesquisados(const ResultadoPesquisaTermos& resultado,
                                              qint64 duracaoMs) {
        encerrarAndamento(andamentoTermos_);
        painelTermos_->aplicarResultado(resultado, duracaoMs);
        atualizarAcoesExportacao();
        for (qsizetype i = 0; i < resultado.avisos.size(); ++i) {
            registrar(resultado.avisos.at(i), nivelDaNaoLida(resultado.tabelasDosAvisos.value(i)));
        }
    }

    // A table that cannot be read is no news when the list already shows it without a count.
    NivelLog JanelaPrincipal::nivelDaNaoLida(const QString& nome) const {
        const EntradaCatalogo* tabela = modeloTabelas_->entradaPorNome(nome);
        return tabela && tabela->estado == EstadoContagem::Erro ? NivelLog::Info : NivelLog::Aviso;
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
