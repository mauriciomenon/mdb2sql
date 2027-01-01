#include "ui/PainelPesquisaAvancada.h"

#include "dominio/Formatacao.h"
#include "dominio/Idioma.h"
#include "modelos/OrdemResultado.h"
#include "ui/Colunas.h"
#include "ui/DicaTermos.h"
#include "ui/DicaTexto.h"
#include "ui/LayoutFluxo.h"
#include "ui/RotuloElidido.h"
#include "ui/Tema.h"
#include "ui/Textos.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QEvent>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequence>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QShortcut>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QTableView>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <utility>

namespace mdb2sql {

    namespace {

        constexpr int kPapelNomeTabela = Qt::UserRole;

        // The three boxes share the height in equal parts until the user drags a divider.
        class DivisorCaixas final : public QSplitter {
        public:
            DivisorCaixas() : QSplitter(Qt::Vertical) {
                connect(this, &QSplitter::splitterMoved, this, [this] { arrastado_ = true; });
            }

            void adicionar(QWidget* bloco, const QWidget* caixa) {
                addWidget(bloco);
                caixas_.append(caixa);
            }

        protected:
            bool event(QEvent* evento) override {
                const bool aceito = QSplitter::event(evento);
                if (evento->type() == QEvent::Resize || evento->type() == QEvent::Show ||
                    evento->type() == QEvent::LayoutRequest) { // the last one: a bar of buttons took one more line
                    igualar();
                }
                return aceito;
            }

        private:
            void igualar() {
                if (arrastado_ || caixas_.size() != count() || caixas_.isEmpty()) {
                    return;
                }
                QList<int> alturas;
                int livre = 0;
                for (int i = 0; i < count(); ++i) {
                    livre += caixas_.at(i)->height();
                    alturas.append(widget(i)->height() - caixas_.at(i)->height());
                }
                for (int& altura : alturas) {
                    altura += livre / count();
                }
                setSizes(alturas);
            }

            QList<const QWidget*> caixas_;
            bool arrastado_ = false;
        };

    } // namespace

    PainelPesquisaAvancada::PainelPesquisaAvancada(QWidget* pai) : QWidget(pai) {
        auto* raizExterna = new QVBoxLayout(this);
        raizExterna->setContentsMargins(0, 0, 0, 0);
        raizExterna->setSpacing(0);

        auto* areaRolagem = new QScrollArea;
        areaRolagem->setFrameShape(QFrame::NoFrame);
        areaRolagem->setWidgetResizable(true);
        areaRolagem->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* conteudo = new QWidget;
        auto* raiz = new QVBoxLayout(conteudo);
        raiz->setContentsMargins(0, tema::respiroTopoTermos, 0, 0);
        raiz->setSpacing(tema::espacoCurto);

        // Two buttons in one frame, exactly one pressed.
        const auto segmentado = [this](QPushButton*& primeiro, QPushButton*& segundo, const std::array<const char*, 2>& textos,
                                       const char* nome) {
            auto* quadro = comNome(new QWidget, nome);
            auto* linha = new QHBoxLayout(quadro);
            linha->setContentsMargins(0, 0, 0, 0);
            linha->setSpacing(0);
            primeiro = comTexto(new QPushButton, textos.at(0));
            segundo = comTexto(new QPushButton, textos.at(1));
            primeiro->setProperty("segmento", QStringLiteral("esquerdo"));
            segundo->setProperty("segmento", QStringLiteral("direito"));
            auto* grupo = new QButtonGroup(this);
            for (QPushButton* botao : {primeiro, segundo}) {
                botao->setFixedHeight(tema::alturaControle);
                botao->setCheckable(true);
                grupo->addButton(botao, static_cast<int>(grupo->buttons().size()));
                linha->addWidget(botao);
            }
            primeiro->setChecked(true);
            return std::pair{quadro, grupo};
        };
        const auto botaoDaBarra = [](const char* texto, const QString& nome) {
            auto* botao = comTexto(new QPushButton, texto);
            botao->setObjectName(nome);
            botao->setFixedHeight(tema::alturaControle);
            botao->setMinimumWidth(tema::larguraBotaoComum());
            botao->setEnabled(false);
            return botao;
        };

        // How to compare, above the box; what to do with the terms, below it. Both wrap at narrow widths (e.g. 720 px).
        auto* controles = new LayoutFluxo(tema::espacoBarraFluxoH, tema::espacoCurto);
        auto* acoes = new LayoutFluxo(tema::espacoGrupo, tema::espacoCurto, true);

        const auto [quadroAlvo, grupoAlvo] =
            segmentado(botaoAlvoNova_, botaoAlvoResultado_,
                       {"terms.new_search", "terms.in_results"}, "terms.target_name");
        grupoAlvo_ = grupoAlvo;
        botaoAlvoNova_->setObjectName(QStringLiteral("botaoAlvoNovaPesquisa"));
        botaoAlvoResultado_->setObjectName(QStringLiteral("botaoAlvoNoResultado"));
        botaoAlvoResultado_->setEnabled(false);

        const auto [quadroModo, grupoModo] =
            segmentado(botaoModoExato_, botaoModoContem_, {"terms.whole", "terms.contains"},
                       "terms.matching");
        quadroModo->setObjectName(QStringLiteral("modoPesquisaAvancada"));
        botaoModoExato_->setObjectName(QStringLiteral("botaoModoExato"));
        botaoModoContem_->setObjectName(QStringLiteral("botaoModoContem"));
        connect(grupoModo, &QButtonGroup::idClicked, this, [this] { atualizarContagemTermos(); });

        auto* ajuda = new QWidget;
        ajuda->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        auto* linhaAjuda = new QHBoxLayout(ajuda);
        linhaAjuda->setContentsMargins(0, 0, 0, 0);
        linhaAjuda->setSpacing(tema::espacoCurto);
        auto* textoAjuda = comTexto(new QLabel, "terms.line_help");
        textoAjuda->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        textoAjuda->setProperty("dica", true);
        auto* botaoAjuda = new QToolButton;
        botaoAjuda->setObjectName(QStringLiteral("botaoAjudaTermos"));
        botaoAjuda->setText(QStringLiteral("?"));
        comDica(botaoAjuda, "terms.help_title");
        comNome(botaoAjuda, "terms.help_title");
        botaoAjuda->setFixedSize(tema::ladoBotaoAjuda, tema::ladoBotaoAjuda);
        connect(botaoAjuda, &QToolButton::clicked, this, [this] { mostrarAjudaPesquisa(this); });
        linhaAjuda->addWidget(textoAjuda, 1);
        linhaAjuda->addWidget(botaoAjuda);
        controles->addWidget(quadroModo);
        controles->addWidget(ajuda);
        raiz->addLayout(controles);

        botaoLimpar_ = botaoDaBarra("terms.clear", QStringLiteral("botaoLimparTermos"));
        botaoVoltar_ = botaoDaBarra("button.back", QStringLiteral("botaoVoltarTermos"));
        botaoPesquisar_ = botaoDaBarra("terms.search_button", QStringLiteral("botaoPesquisarTermos"));
        botaoPesquisar_->setProperty("destaque", true);
        rotuloContagemTermos_ = new QLabel;
        rotuloContagemTermos_->setWordWrap(true); // two lines beside the buttons at 720 px
        rotuloContagemTermos_->setMinimumWidth(tema::larguraMinContagemTermos);
        rotuloContagemTermos_->setObjectName(QStringLiteral("contagemTermosAvancada"));
        rotuloContagemTermos_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        acoes->addWidget(rotuloContagemTermos_);
        acoes->addWidget(quadroAlvo);
        acoes->addWidget(botaoLimpar_);
        acoes->addWidget(botaoVoltar_);
        acoes->addWidget(botaoPesquisar_);

        // 3 vertically stacked resizable boxes (non-collapsible, minimum height 80 px each).
        auto* divisorCaixas = new DivisorCaixas;
        divisorVertical_ = divisorCaixas;
        divisorVertical_->setObjectName(QStringLiteral("divisorVerticalTermos"));
        divisorVertical_->setChildrenCollapsible(false);
        divisorVertical_->setHandleWidth(tema::alturaDivisorTermos);

        // Box 1: Terms box + compact step strips inside its top frame.
        auto* blocoTermos = new BlocoComFluxo(acoes, tema::alturaMinCaixaTermos);
        auto* layoutTermos = new QVBoxLayout(blocoTermos);
        layoutTermos->setContentsMargins(0, 0, 0, tema::espacoCurto);
        layoutTermos->setSpacing(tema::espacoCurto);

        caixaTermos_ = new EditorTermosComEtapas;
        caixaTermos_->setObjectName(QStringLiteral("caixaTermosAvancada"));
        comNome(caixaTermos_, "terms.box");
        caixaTermos_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
        caixaTermos_->setMinimumHeight(tema::alturaMinCaixaTermos);
        caixaTermos_->document()->setDocumentMargin(0);
        dicaTermos_ = new DicaTermos(caixaTermos_);
        layoutTermos->addWidget(caixaTermos_, 1);
        layoutTermos->addLayout(acoes);
        divisorCaixas->adicionar(blocoTermos, caixaTermos_);

        // Box 2: summary, draggable List|Grid splitter, the table shown with its marks, and the actions.
        auto* barraResultado = new LayoutFluxo(tema::espacoGrupo, tema::espacoCurto, true);
        const int alturaRotulos = 2 * fontMetrics().height() + 6 * tema::espacoCurto;
        auto* blocoResultado = new BlocoComFluxo(barraResultado, tema::alturaMinGradeTermos + alturaRotulos);
        auto* layoutResultado = new QVBoxLayout(blocoResultado);
        layoutResultado->setContentsMargins(0, tema::espacoCurto, 0, tema::espacoCurto);
        layoutResultado->setSpacing(tema::espacoCurto);

        resumo_ = new QLabel;
        resumo_->setObjectName(QStringLiteral("resumoPesquisaAvancada"));
        resumo_->setTextFormat(Qt::PlainText);
        resumo_->setWordWrap(true);
        layoutResultado->addWidget(resumo_);

        infoResultado_ = new RotuloElidido;
        infoResultado_->setObjectName(QStringLiteral("infoResultadoTermos"));
        checkSoMarcadas_ = comTexto(new QCheckBox, "mark.only");
        checkSoMarcadas_->setObjectName(QStringLiteral("checkSoMarcadasTermos"));
        botaoDesmarcarTodas_ = comTexto(new QPushButton, "terms.unmark");
        botaoDesmarcarTodas_->setObjectName(QStringLiteral("botaoDesmarcarTermos"));
        auto* linhaInfo = new QHBoxLayout;
        linhaInfo->setSpacing(tema::espacoGrupo);
        linhaInfo->addWidget(infoResultado_, 1);
        linhaInfo->addWidget(checkSoMarcadas_);
        linhaInfo->addWidget(botaoDesmarcarTodas_);

        auto* botaoPreferencias = botaoDaBarra("terms.preferences", QStringLiteral("botaoPreferenciasTermos"));
        botaoPreferencias->setEnabled(true);
        connect(botaoPreferencias, &QPushButton::clicked, this, &PainelPesquisaAvancada::abrirPreferencias);
        botaoExportarCsv_ = botaoDaBarra("button.export", QStringLiteral("botaoExportarTermosCsv"));
        botaoCopiarDados_ = botaoDaBarra("terms.copy_rows", QStringLiteral("botaoCopiarTermos"));
        botaoSalvar_ = botaoDaBarra("button.save", QStringLiteral("botaoSalvarTermos"));
        botaoSalvar_->setProperty("destaque", true);
        auto* mola = new QWidget;
        mola->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        for (QWidget* item : std::initializer_list<QWidget*>{botaoPreferencias, mola, botaoExportarCsv_, botaoCopiarDados_, botaoSalvar_}) {
            barraResultado->addWidget(item);
        }

        divisorResultado_ = new QSplitter(Qt::Horizontal);
        divisorResultado_->setObjectName(QStringLiteral("divisorResultadoTermos"));
        divisorResultado_->setChildrenCollapsible(false);
        divisorResultado_->setMinimumHeight(tema::alturaMinGradeTermos);

        listaTabelasHit_ = new QListWidget;
        listaTabelasHit_->setObjectName(QStringLiteral("listaTabelasTermos"));
        comNome(listaTabelasHit_, "terms.found_tables");
        listaTabelasHit_->setMinimumWidth(tema::larguraMinListaTermos);
        listaTabelasHit_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);

        modeloResultado_ = new ModeloPaginaTabela(this);
        modeloResultado_->definirColunaMarcaHabilitada(true);
        proxyResultado_ = new OrdemResultado(this);
        proxyResultado_->setSourceModel(modeloResultado_);
        proxyResultado_->setSortRole(ModeloPaginaTabela::ValorBrutoRole);

        gradeResultado_ = new QTableView;
        gradeResultado_->setObjectName(QStringLiteral("gradePesquisaAvancada"));
        comNome(gradeResultado_, "a11y.terms");
        gradeResultado_->setMinimumWidth(tema::larguraMinGradeTermos);
        gradeResultado_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
        gradeResultado_->setModel(proxyResultado_);
        gradeResultado_->setItemDelegate(new DelegadoDicaTexto(gradeResultado_));
        gradeResultado_->setAlternatingRowColors(true);
        gradeResultado_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        gradeResultado_->setSelectionBehavior(QAbstractItemView::SelectRows);
        gradeResultado_->setSelectionMode(QAbstractItemView::SingleSelection);
        gradeResultado_->setSortingEnabled(true);
        gradeResultado_->setWordWrap(false);
        gradeResultado_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        gradeResultado_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        gradeResultado_->verticalHeader()->setDefaultSectionSize(tema::alturaLinhaGrade);
        gradeResultado_->horizontalHeader()->setFixedHeight(tema::alturaCabecalhoGrade);
        gradeResultado_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        gradeResultado_->horizontalHeader()->setHighlightSections(false);
        gradeResultado_->horizontalHeader()->setMaximumSectionSize(tema::larguraMaxColuna);
        gradeResultado_->horizontalHeader()->setStretchLastSection(false);

        colunas_ = new ColunasDaGrade(gradeResultado_, [this] { return modeloResultado_->pagina().tabela; },
                                      tema::paddingCelulaGradeX);

        divisorResultado_->addWidget(listaTabelasHit_);
        divisorResultado_->addWidget(gradeResultado_);
        divisorResultado_->setStretchFactor(0, 0);
        divisorResultado_->setStretchFactor(1, 1);
        divisorResultado_->setHandleWidth(1);
        divisorResultado_->setSizes({tema::larguraListaTermos, tema::larguraGradeTermos});
        layoutResultado->addWidget(divisorResultado_, 1);
        layoutResultado->addLayout(linhaInfo);
        layoutResultado->addLayout(barraResultado);
        divisorCaixas->adicionar(blocoResultado, divisorResultado_);

        // Box 3: Not found terms across all active steps in order.
        auto* blocoNaoEncontrados = new QWidget;
        auto* layoutNaoEnc = new QVBoxLayout(blocoNaoEncontrados);
        layoutNaoEnc->setContentsMargins(0, tema::espacoCurto, 0, 0);
        layoutNaoEnc->setSpacing(tema::espacoCurto);

        rotuloTituloNaoEncontrados_ = new QLabel;
        rotuloTituloNaoEncontrados_->setObjectName(QStringLiteral("tituloNaoEncontrados"));
        caixaNaoEncontrados_ = new QPlainTextEdit;
        caixaNaoEncontrados_->setObjectName(QStringLiteral("caixaNaoEncontrados"));
        comNome(caixaNaoEncontrados_, "terms.not_found_box");
        caixaNaoEncontrados_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
        caixaNaoEncontrados_->setMinimumHeight(tema::alturaMinCaixaTermos);
        caixaNaoEncontrados_->document()->setDocumentMargin(0);
        caixaNaoEncontrados_->setReadOnly(true);
        botaoCopiarNaoEncontrados_ = botaoDaBarra("display.copy", QStringLiteral("botaoCopiarNaoEncontrados"));
        comNome(botaoCopiarNaoEncontrados_, "terms.not_found_copy");
        botaoCopiarNaoEncontrados_->setProperty("destaque", true);
        connect(botaoCopiarNaoEncontrados_, &QPushButton::clicked, this, [this] {
            copiarTexto(caixaNaoEncontrados_->toPlainText(), tq("copied.terms", ultimoResultado_.naoEncontrados.size()));
        });
        connect(caixaNaoEncontrados_, &QPlainTextEdit::textChanged, this, [this] {
            botaoCopiarNaoEncontrados_->setEnabled(!caixaNaoEncontrados_->toPlainText().isEmpty());
        });
        layoutNaoEnc->addWidget(rotuloTituloNaoEncontrados_);
        layoutNaoEnc->addWidget(caixaNaoEncontrados_, 1);
        layoutNaoEnc->addWidget(botaoCopiarNaoEncontrados_, 0, Qt::AlignRight);
        blocoNaoEncontrados->setMinimumHeight(layoutNaoEnc->minimumSize().height());
        divisorCaixas->adicionar(blocoNaoEncontrados, caixaNaoEncontrados_);

        for (int i = 0; i < divisorVertical_->count(); ++i) {
            divisorVertical_->setStretchFactor(i, 1);
        }
        raiz->addWidget(divisorVertical_, 1);
        areaRolagem->setWidget(conteudo);
        raizExterna->addWidget(areaRolagem, 1);

        // Shortcuts & signal wiring.
        auto* atalhoEspaco =
            new QShortcut(QKeySequence(Qt::Key_Space), gradeResultado_, nullptr, nullptr,
                          Qt::WidgetWithChildrenShortcut);
        connect(atalhoEspaco, &QShortcut::activated, this,
                &PainelPesquisaAvancada::alternarMarcaLinhaAtual);

        connect(grupoAlvo_, &QButtonGroup::idClicked, this,
                [this](int id) { aoAlvoAlterado(id == 1); });
        connect(caixaTermos_, &QPlainTextEdit::textChanged, this, [this] {
            atualizarContagemTermos();
            atualizarEstadoBotoes();
        });
        connect(caixaTermos_->barraEtapas(), &BarraEtapasTermos::editarEtapaSolicitado, this,
                &PainelPesquisaAvancada::editarEtapa);
        connect(caixaTermos_->barraEtapas(), &BarraEtapasTermos::removerEtapaSolicitado, this,
                &PainelPesquisaAvancada::removerEtapa);
        connect(caixaTermos_, &EditorTermosComEtapas::pesquisaEnterSolicitada, this,
                &PainelPesquisaAvancada::executarPesquisa);
        connect(gradeResultado_->horizontalHeader(), &QHeaderView::sectionClicked, this,
                [this](int secao) {
                    if (secao == 0 && modeloResultado_->colunaMarcaHabilitada()) {
                        const int colOrd = proxyResultado_->sortColumn();
                        if (colOrd > 0) {
                            gradeResultado_->horizontalHeader()->setSortIndicator(
                                colOrd, proxyResultado_->sortOrder());
                        } else {
                            gradeResultado_->horizontalHeader()->setSortIndicator(
                                -1, Qt::AscendingOrder);
                        }
                    }
                });

        connect(botaoLimpar_, &QPushButton::clicked, this, [this] {
            limpar();
            caixaTermos_->clear();
        });
        connect(botaoVoltar_, &QPushButton::clicked, this, &PainelPesquisaAvancada::voltarEtapa);
        connect(botaoPesquisar_, &QPushButton::clicked, this,
                &PainelPesquisaAvancada::iniciarPesquisa);

        connect(listaTabelasHit_, &QListWidget::currentRowChanged, this,
                &PainelPesquisaAvancada::aoTabelaResultadoSelecionada);
        connect(modeloResultado_, &ModeloPaginaTabela::marcasAlteradas, this,
                &PainelPesquisaAvancada::aoMarcasModeloAlteradas);
        connect(checkSoMarcadas_, &QCheckBox::toggled, this,
                [this] { aoTabelaResultadoSelecionada(listaTabelasHit_->currentRow()); });
        connect(botaoDesmarcarTodas_, &QPushButton::clicked, this,
                &PainelPesquisaAvancada::desmarcarTodas);
        connect(botaoCopiarDados_, &QPushButton::clicked, this,
                &PainelPesquisaAvancada::copiarDadosResultado);
        connect(botaoSalvar_, &QPushButton::clicked, this, [this] { pedirRelatorio(QStringLiteral("xlsx")); }); // straight to Excel

        mostrarTitulos();
        atualizarContagemTermos();
        atualizarEstadoBotoes();
        connect(&Idioma::instancia(), &Idioma::mudou, this, &PainelPesquisaAvancada::retraduzir);
    }

    OpcoesTermos PainelPesquisaAvancada::lerOpcoesAtuais() const {
        OpcoesTermos op = preferencias_.opcoes;
        op.contem = botaoModoContem_->isChecked();
        return op;
    }

    void PainelPesquisaAvancada::aplicarOpcoesNosControles(const OpcoesTermos& op) {
        preferencias_.opcoes = op;
        (op.contem ? botaoModoContem_ : botaoModoExato_)->setChecked(true);
        atualizarContagemTermos();
        atualizarEstadoBotoes();
    }

    void PainelPesquisaAvancada::abrirPreferencias() {
        PreferenciasPesquisa novas = preferencias_;
        novas.opcoes = lerOpcoesAtuais();
        if (editarPreferenciasPesquisa(this, novas)) {
            definirPreferencias(novas);
        }
    }

    void PainelPesquisaAvancada::definirPreferencias(const PreferenciasPesquisa& preferencias) {
        preferencias_ = preferencias;
        aplicarOpcoesNosControles(preferencias.opcoes);
    }

    void PainelPesquisaAvancada::definirContem(bool contem) {
        OpcoesTermos opcoes = lerOpcoesAtuais();
        opcoes.contem = contem;
        aplicarOpcoesNosControles(opcoes);
    }

    void PainelPesquisaAvancada::definirAlvoNoResultado(bool noResultado) {
        if (noResultado) {
            botaoAlvoResultado_->setChecked(true);
        } else {
            botaoAlvoNova_->setChecked(true);
        }
    }

    void PainelPesquisaAvancada::aoAlvoAlterado(bool noResultado) {
        if (noResultado) {
            if (etapasAtivas_.isEmpty()) {
                definirAlvoNoResultado(false);
                return;
            }
            if (etapasAtivas_.size() == 1 &&
                caixaTermos_->toPlainText() == textoSincronizadoEtapa1_) {
                caixaTermos_->clear();
            }
        } else if (etapasAtivas_.size() == 1 && caixaTermos_->toPlainText().isEmpty()) {
            caixaTermos_->setPlainText(textoSincronizadoEtapa1_);
        }
        sincronizarBarraEtapas();
        caixaTermos_->setFocus();
    }

    void PainelPesquisaAvancada::sincronizarBarraEtapas() {
        const bool noResultado = botaoAlvoResultado_->isChecked();
        const QList<EtapaPesquisaTermos> visiveis =
            (noResultado || etapasAtivas_.size() > 1) ? etapasAtivas_ : QList<EtapaPesquisaTermos>{};
        caixaTermos_->definirEtapas(visiveis);
        atualizarContagemTermos();
        atualizarEstadoBotoes();
    }

    // Every line of the box, also the blank, "-" and repeated ones; the line break at the end opens no line.
    void PainelPesquisaAvancada::atualizarContagemTermos() {
        const QString texto = caixaTermos_->toPlainText();
        const qsizetype linhas = texto.isEmpty() ? 0 : texto.count(QLatin1Char('\n')) + (texto.endsWith(QLatin1Char('\n')) ? 0 : 1);
        const bool contem = botaoModoContem_->isChecked();
        rotuloContagemTermos_->setText(t("terms.mode").arg(tq("terms.lines", linhas), t(contem ? "terms.contains" : "terms.whole"),
                                                           t(preferencias_.soTabelaAtual ? "scope.table" : "scope.all")));
        dicaTermos_->definirContem(contem);
        dicaTermos_->setVisible(texto.isEmpty() && caixaTermos_->barraEtapas()->quantidadeEtapas() == 0);
    }

    // "medicoes: mostrando 1 de 1 linha, 1 marcada", under the grid.
    void PainelPesquisaAvancada::atualizarInfoResultado() {
        const ResultadoTabelaTermos* hit = tabelaResultadoAtual();
        if (!hit) {
            infoResultado_->clear();
            return;
        }
        const qint64 marcadas = marcasPorTabela_.value(hit->tabela).size();
        const qint64 naTela = modeloResultado_->pagina().linhas.size();
        const qint64 total = checkSoMarcadas_->isChecked() ? std::max(naTela, marcadas) : hit->linhasEncontradas;
        QString texto =
            tn("status.showing", total).arg(hit->tabela, formatarNumeroMilhar(naTela), formatarNumeroMilhar(total));
        if (marcadas > 0) {
            texto += tq("mark.count", marcadas);
        }
        infoResultado_->setText(texto);
    }

    void PainelPesquisaAvancada::atualizarControlesDeMarcas() {
        const bool temMarcas = temMarcasNaTela();
        if (!temMarcas && checkSoMarcadas_->isChecked()) {
            checkSoMarcadas_->setChecked(false);
        }
        checkSoMarcadas_->setVisible(temMarcas);
        botaoDesmarcarTodas_->setVisible(temMarcas);
    }

    void PainelPesquisaAvancada::atualizarEstadoBotoes() {
        const ListaTermosParseada lista =
            parsearListaTermos(caixaTermos_->toPlainText(), lerOpcoesAtuais());
        const bool temEtapas = !etapasAtivas_.isEmpty();
        const bool temMarcas = temLinhasMarcadas();

        botaoAlvoResultado_->setEnabled(bancoAberto_ && temEtapas);
        if (!temEtapas && botaoAlvoResultado_->isChecked()) {
            definirAlvoNoResultado(false);
        }
        const bool podePesquisar = bancoAberto_ && !pesquisando_ && !lista.termosOriginais.isEmpty(); // one at a time
        botaoPesquisar_->setEnabled(podePesquisar);
        emit disponibilidadePesquisaAlterada(podePesquisar);
        // One step in Nova pesquisa: there is nothing to go back to (the text of the step is already in the box).
        botaoVoltar_->setEnabled(bancoAberto_ && temEtapas &&
                                 (etapasAtivas_.size() > 1 || botaoAlvoResultado_->isChecked()));
        botaoLimpar_->setEnabled(!caixaTermos_->toPlainText().isEmpty() || temEtapas || temMarcas);

        atualizarControlesDeMarcas();
        atualizarInfoResultado();

        const bool temPaginaVisivel = !modeloResultado_->pagina().colunas.isEmpty() &&
                                      !modeloResultado_->pagina().linhas.isEmpty();
        botaoCopiarDados_->setEnabled(temPaginaVisivel);
        botaoExportarCsv_->setEnabled(temRelatorio());
        botaoSalvar_->setEnabled(temRelatorio());
    }

    void PainelPesquisaAvancada::definirBancoAberto(bool aberto) {
        bancoAberto_ = aberto;
        if (!aberto) {
            limpar();
        }
        atualizarEstadoBotoes();
    }

    void PainelPesquisaAvancada::definirTabelaAtual(const QString& tabela) {
        tabelaAtual_ = tabela;
    }

    bool PainelPesquisaAvancada::podeExecutarPesquisa() const {
        return botaoPesquisar_ && botaoPesquisar_->isEnabled();
    }

    void PainelPesquisaAvancada::executarPesquisa() {
        if (podeExecutarPesquisa()) {
            iniciarPesquisa();
        }
    }

    bool PainelPesquisaAvancada::obterSelecaoResultado(const ModeloPaginaTabela** modelo,
                                                       QModelIndex* indiceFonte) const {
        if (!gradeResultado_ || !modeloResultado_) {
            return false;
        }
        QModelIndex idx = gradeResultado_->currentIndex();
        if (!idx.isValid()) {
            return false;
        }
        if (proxyResultado_) {
            idx = proxyResultado_->mapToSource(idx);
        }
        if (!idx.isValid()) {
            return false;
        }
        if (modelo) {
            *modelo = modeloResultado_;
        }
        if (indiceFonte) {
            *indiceFonte = idx;
        }
        return true;
    }

    void PainelPesquisaAvancada::limpar() {
        emit pesquisaCancelada();
        if (caixaTermos_->toPlainText().isEmpty() && !etapasAtivas_.isEmpty()) {
            // F5 or another file: the pasted list became a step and would be lost with it.
            caixaTermos_->setPlainText(etapasAtivas_.first().texto);
        }
        etapasAtivas_.clear();
        historico_.clear();
        textoSincronizadoEtapa1_.clear();
        tabelaRestritaAtiva_.clear();
        ultimaDuracaoMs_ = 0;
        definirAlvoNoResultado(false);
        caixaTermos_->definirEtapas({});
        limparResultado();
        atualizarEstadoBotoes();
    }

    void PainelPesquisaAvancada::limparMarcas() {
        marcasPorTabela_.clear();
        const QSignalBlocker calada(checkSoMarcadas_);
        checkSoMarcadas_->setChecked(false);
    }

    void PainelPesquisaAvancada::limparResultado() {
        limparMarcas();
        copiaPedida_.clear();
        tabelaMostrada_.clear(); // the next file may have a table of the same name
        ultimoResultado_ = ResultadoPesquisaTermos{};
        listaTabelasHit_->clear();
        modeloResultado_->definirMarcas({});
        modeloResultado_->limpar();
        pesquisando_ = false;
        mostrarTitulos();
        caixaNaoEncontrados_->clear();
    }

    void PainelPesquisaAvancada::cancelarPesquisa() {
        if (!pesquisando_) {
            return;
        }
        if (!historico_.isEmpty()) {
            voltarEtapa(); // the step goes back to the box
        } else if (etapasAtivas_.size() == 1 && !botaoAlvoResultado_->isChecked()) {
            limpar(); // a new search: its terms are still in the box
        } else { // a step was edited or removed: the result on the screen is the one of the steps before
            emit pesquisaCancelada();
            limparResultado();
            atualizarEstadoBotoes();
        }
    }

    // The two titles made from the result: what was found and how many terms were not.
    void PainelPesquisaAvancada::mostrarTitulos() {
        resumo_->setText(pesquisando_                       ? t("terms.running")
                         : ultimoResultado_.termosBuscados.isEmpty() ? tq("terms.found_title", 0)
                                                             : resumoDoResultado(ultimoResultado_));
        rotuloTituloNaoEncontrados_->setText(tq("terms.not_found", ultimoResultado_.naoEncontrados.size()));
    }

    void PainelPesquisaAvancada::retraduzir() {
        mostrarTitulos();
        atualizarContagemTermos();
        atualizarInfoResultado();
        const ResultadoTabelaTermos* hit = tabelaResultadoAtual();
        reconstruirListaTabelas(hit ? hit->tabela : QString()); // the thousands separator
        caixaTermos_->barraEtapas()->update();
        dicaTermos_->update();
    }

    void PainelPesquisaAvancada::dispararEtapas(const QList<EtapaPesquisaTermos>& etapas,
                                                const QString& restrita) {
        pesquisando_ = true;
        copiaPedida_.clear();
        resumo_->setText(t("terms.running"));
        atualizarEstadoBotoes();
        emit etapasPesquisaSolicitada(etapas, restrita);
    }

    void PainelPesquisaAvancada::iniciarPesquisa() {
        const OpcoesTermos op = lerOpcoesAtuais();
        const QString texto = caixaTermos_->toPlainText();
        const ListaTermosParseada lista = parsearListaTermos(texto, op);
        if (pesquisando_ || lista.termosOriginais.isEmpty()) {
            return;
        }

        const bool noResultado = botaoAlvoResultado_->isChecked() && !etapasAtivas_.isEmpty();
        QString restrita = tabelaRestritaAtiva_;
        if (!noResultado) {
            const bool apenasAtual = preferencias_.soTabelaAtual;
            if (apenasAtual && tabelaAtual_.isEmpty()) {
                resumo_->setText(
                    t("terms.choose_table"));
                return;
            }
            restrita = apenasAtual ? tabelaAtual_ : QString();
            historico_.clear();
            limparMarcas();
        } else {
            historico_.append({etapasAtivas_, tabelaRestritaAtiva_, ultimoResultado_,
                               ultimaDuracaoMs_});
        }

        QList<EtapaPesquisaTermos> novasEtapas = noResultado ? etapasAtivas_ : QList<EtapaPesquisaTermos>{};
        novasEtapas.append({texto, op});
        etapasAtivas_ = novasEtapas;
        tabelaRestritaAtiva_ = restrita;
        if (etapasAtivas_.size() == 1) {
            textoSincronizadoEtapa1_ = texto;
        }
        if (noResultado) {
            caixaTermos_->clear();
        }
        sincronizarBarraEtapas();
        dispararEtapas(etapasAtivas_, tabelaRestritaAtiva_);
    }

    void PainelPesquisaAvancada::voltarEtapa() {
        if (etapasAtivas_.isEmpty()) {
            return;
        }
        if (etapasAtivas_.size() == 1) { // out of No resultado: the step goes back to the box and its result stays
            aplicarOpcoesNosControles(etapasAtivas_.first().opcoes);
            definirAlvoNoResultado(false);
            caixaTermos_->setPlainText(etapasAtivas_.first().texto);
            sincronizarBarraEtapas();
            return;
        }
        const EtapaPesquisaTermos removida = etapasAtivas_.takeLast();
        aplicarOpcoesNosControles(removida.opcoes);
        caixaTermos_->setPlainText(removida.texto);

        definirAlvoNoResultado(true);
        if (!historico_.isEmpty()) {
            emit pesquisaCancelada();
            const SnapshotEtapa anterior = historico_.takeLast();
            etapasAtivas_ = anterior.etapas;
            tabelaRestritaAtiva_ = anterior.tabelaRestrita;
            sincronizarBarraEtapas();
            aplicarResultado(anterior.resultado, anterior.duracaoMs);
            return;
        }
        sincronizarBarraEtapas();
        dispararEtapas(etapasAtivas_, tabelaRestritaAtiva_);
    }

    void PainelPesquisaAvancada::editarEtapa(int indice) {
        if (indice < 0 || indice >= static_cast<int>(etapasAtivas_.size())) {
            return;
        }
        const EtapaPesquisaTermos alvo = etapasAtivas_.at(indice);
        etapasAtivas_.removeAt(indice); // the steps after it stay: their pasted lists live only here
        historico_.clear();

        aplicarOpcoesNosControles(alvo.opcoes);
        caixaTermos_->setPlainText(alvo.texto);

        if (etapasAtivas_.isEmpty()) {
            emit pesquisaCancelada();
            definirAlvoNoResultado(false);
            textoSincronizadoEtapa1_.clear();
            limparResultado();
            resumo_->setText(t("terms.edit_first"));
            sincronizarBarraEtapas();
            caixaTermos_->setFocus();
            return;
        }

        definirAlvoNoResultado(true);
        sincronizarBarraEtapas();
        dispararEtapas(etapasAtivas_, tabelaRestritaAtiva_);
        caixaTermos_->setFocus();
    }

    void PainelPesquisaAvancada::removerEtapa(int indice) {
        if (indice < 0 || indice >= static_cast<int>(etapasAtivas_.size())) {
            return;
        }
        etapasAtivas_.removeAt(indice);
        historico_.clear();
        if (etapasAtivas_.isEmpty()) {
            limpar();
            return;
        }
        if (etapasAtivas_.size() == 1) {
            textoSincronizadoEtapa1_ = etapasAtivas_.first().texto;
            if (!botaoAlvoResultado_->isChecked() && caixaTermos_->toPlainText().isEmpty()) {
                caixaTermos_->setPlainText(textoSincronizadoEtapa1_);
            }
        }
        sincronizarBarraEtapas();
        dispararEtapas(etapasAtivas_, tabelaRestritaAtiva_);
    }

    // Only the marks of rows the new result still has.
    void PainelPesquisaAvancada::podarMarcas(const ResultadoPesquisaTermos& resultado) {
        QHash<QString, QSet<qint64>> sobreviventes;
        for (const ResultadoTabelaTermos& hit : resultado.tabelas) {
            QSet<qint64> marcas = marcasPorTabela_.value(hit.tabela);
            marcas.intersect(hit.chavesEncontradas);
            if (!marcas.isEmpty()) {
                sobreviventes.insert(hit.tabela, std::move(marcas));
            }
        }
        if (sobreviventes.isEmpty()) {
            limparMarcas();
        } else {
            marcasPorTabela_ = std::move(sobreviventes);
        }
    }

    QString PainelPesquisaAvancada::resumoDoResultado(const ResultadoPesquisaTermos& resultado) const {
        const qsizetype buscados = resultado.termosBuscados.size();
        const qsizetype achados = buscados - resultado.naoEncontrados.size();
        qint64 linhas = 0;
        for (const ResultadoTabelaTermos& hit : resultado.tabelas) {
            linhas += hit.linhasEncontradas;
        }
        QString texto = t("terms.summary")
                            .arg(tn("terms.found", buscados).arg(formatarNumeroMilhar(achados), formatarNumeroMilhar(buscados)),
                                 tq("terms.rows", linhas), tq("terms.tables", resultado.tabelas.size()));
        if (!tabelaRestritaAtiva_.isEmpty()) { // where it searched: a term never looks absent from the whole file
            texto = t("terms.summary_only").arg(texto, tabelaRestritaAtiva_);
        }
        QStringList modos; // of each step: "Exato → Contém"
        for (const EtapaPesquisaTermos& etapa : etapasAtivas_) {
            modos.append(t(etapa.opcoes.contem ? "terms.contains" : "terms.whole"));
        }
        return t("terms.summary_mode").arg(texto, modos.join(QStringLiteral(" \u2192 ")));
    }

    void PainelPesquisaAvancada::aplicarResultado(const ResultadoPesquisaTermos& resultado,
                                                  qint64 duracaoMs) {
        const auto* antes = tabelaResultadoAtual();
        const QString tabelaAnterior = antes ? antes->tabela : QString();

        ultimoResultado_ = resultado;
        ultimaDuracaoMs_ = duracaoMs;
        if (!resultado.etapas.isEmpty()) {
            etapasAtivas_ = resultado.etapas;
            if (etapasAtivas_.size() == 1 && textoSincronizadoEtapa1_.isEmpty()) {
                textoSincronizadoEtapa1_ = etapasAtivas_.first().texto;
            }
        }

        podarMarcas(resultado);
        pesquisando_ = false;
        mostrarTitulos();
        caixaNaoEncontrados_->setPlainText(resultado.naoEncontrados.join(QChar(0x0A)));

        sincronizarBarraEtapas();
        reconstruirListaTabelas(tabelaAnterior);
        atualizarEstadoBotoes();
    }

    void PainelPesquisaAvancada::reconstruirListaTabelas(const QString& preservarTabela) {
        listaTabelasHit_->blockSignals(true);
        listaTabelasHit_->clear();

        int indiceSelecionar = -1;
        for (const ResultadoTabelaTermos& hit : ultimoResultado_.tabelas) {
            auto* item = new QListWidgetItem(
                t("search.found_item").arg(hit.tabela, formatarNumeroMilhar(hit.linhasEncontradas)));
            item->setData(kPapelNomeTabela, hit.tabela);
            listaTabelasHit_->addItem(item);
            if (hit.tabela == preservarTabela) {
                indiceSelecionar = listaTabelasHit_->count() - 1;
            }
        }
        if (indiceSelecionar < 0 && listaTabelasHit_->count() > 0) {
            indiceSelecionar = 0;
        }
        listaTabelasHit_->setCurrentRow(indiceSelecionar);
        listaTabelasHit_->blockSignals(false);
        aoTabelaResultadoSelecionada(indiceSelecionar);
    }

    const ResultadoTabelaTermos* PainelPesquisaAvancada::tabelaResultadoAtual() const {
        const QListWidgetItem* item = listaTabelasHit_->currentItem();
        if (!item) {
            return nullptr;
        }
        const QString nome = item->data(kPapelNomeTabela).toString();
        for (const ResultadoTabelaTermos& hit : ultimoResultado_.tabelas) {
            if (hit.tabela == nome) {
                return &hit;
            }
        }
        return nullptr;
    }

    void PainelPesquisaAvancada::definirLinhasNaTela(std::function<int()> quantas) {
        linhasNaTela_ = std::move(quantas);
    }

    void PainelPesquisaAvancada::atualizarLinhasNaTela() {
        const ResultadoTabelaTermos* hit = tabelaResultadoAtual();
        if (hit && paginaNaTela(*hit).linhas.size() != modeloResultado_->pagina().linhas.size()) {
            aoTabelaResultadoSelecionada(listaTabelasHit_->currentRow());
        }
    }

    // The rows found or, with "Only marked", the marked ones, up to the number of Rows.
    PaginaDados PainelPesquisaAvancada::paginaNaTela(const ResultadoTabelaTermos& achada) const {
        PaginaDados pagina = checkSoMarcadas_->isChecked()
                                 ? filtrarPaginaMarcada(achada.pagina, marcasPorTabela_.value(achada.tabela))
                                 : achada.pagina;
        if (linhasNaTela_) {
            const qsizetype quantas = std::clamp<qsizetype>(linhasNaTela_(), 1, std::max<qsizetype>(1, pagina.linhas.size()));
            if (quantas < pagina.linhas.size()) {
                pagina.linhas.resize(quantas);
                pagina.chavesLinhas.resize(quantas);
            }
        }
        return pagina;
    }

    void PainelPesquisaAvancada::aoTabelaResultadoSelecionada(int linha) {
        const ResultadoTabelaTermos* hit = linha < 0 ? nullptr : tabelaResultadoAtual();
        if (!hit) {
            modeloResultado_->definirMarcas({});
            modeloResultado_->limpar();
            atualizarEstadoBotoes();
            return;
        }
        const QSet<qint64> marcasTab = marcasPorTabela_.value(hit->tabela);
        if (marcasTab.isEmpty()) { // "Only marked" is of the table it was pressed in
            const QSignalBlocker calada(checkSoMarcadas_);
            checkSoMarcadas_->setChecked(false);
        }
        const PaginaDados pagExibida = paginaNaTela(*hit);
        proxyResultado_->sort(-1);
        gradeResultado_->horizontalHeader()->setSortIndicatorShown(false);
        colunas_->trocarLinhas(std::exchange(tabelaMostrada_, hit->tabela) == hit->tabela, [this, &marcasTab, &pagExibida] {
            modeloResultado_->definirMarcas(marcasTab);
            modeloResultado_->definirPagina(pagExibida);
        });
        atualizarEstadoBotoes();
    }

    void PainelPesquisaAvancada::aoMarcasModeloAlteradas() {
        const ResultadoTabelaTermos* hit = tabelaResultadoAtual();
        if (!hit) {
            return;
        }
        const QSet<qint64> novas = modeloResultado_->marcas();
        if (novas.isEmpty()) {
            marcasPorTabela_.remove(hit->tabela);
        } else {
            marcasPorTabela_.insert(hit->tabela, novas);
        }
        atualizarEstadoBotoes(); // the row stays on the screen; without any mark, "Only marked" goes off
    }

    void PainelPesquisaAvancada::alternarMarcaLinhaAtual() {
        if (proxyResultado_->rowCount() == 0) {
            return;
        }
        QModelIndex idxProxy = gradeResultado_->currentIndex();
        const QModelIndexList sel = gradeResultado_->selectionModel()->selectedIndexes();
        if (!sel.isEmpty() && !sel.contains(idxProxy)) {
            idxProxy = sel.first();
        }
        if (!idxProxy.isValid()) {
            return;
        }
        const QModelIndex idxFonte = proxyResultado_->mapToSource(idxProxy);
        if (idxFonte.isValid()) {
            modeloResultado_->alternarMarcaLinha(idxFonte.row());
        }
    }

    void PainelPesquisaAvancada::desmarcarTodas() {
        modeloResultado_->definirMarcas({});
        aoMarcasModeloAlteradas();
    }

    bool PainelPesquisaAvancada::temMarcasNaTela() const {
        const ResultadoTabelaTermos* hit = tabelaResultadoAtual();
        return hit && !marcasPorTabela_.value(hit->tabela).isEmpty();
    }

    bool PainelPesquisaAvancada::temLinhasMarcadas() const {
        return totalLinhasMarcadas() > 0;
    }

    int PainelPesquisaAvancada::totalLinhasMarcadas() const {
        int total = 0;
        for (auto it = marcasPorTabela_.cbegin(); it != marcasPorTabela_.cend(); ++it) {
            total += static_cast<int>(it.value().size());
        }
        return total;
    }

    QSet<qint64> PainelPesquisaAvancada::marcasDaTabela(const QString& tabela) const {
        return marcasPorTabela_.value(tabela);
    }

    QHash<QString, PaginaDados> PainelPesquisaAvancada::paginasInteiras() const {
        QHash<QString, PaginaDados> paginas;
        for (const ResultadoTabelaTermos& hit : ultimoResultado_.tabelas) {
            if (!hit.truncado) {
                paginas.insert(hit.tabela, hit.pagina);
            }
        }
        return paginas;
    }

    QList<QPair<QString, PaginaDados>> PainelPesquisaAvancada::paginasMarcadasTodas() const {
        QList<QPair<QString, PaginaDados>> abas;
        for (const ResultadoTabelaTermos& hit : ultimoResultado_.tabelas) {
            const QSet<qint64> m = marcasPorTabela_.value(hit.tabela);
            if (!m.isEmpty()) {
                PaginaDados filtrada = filtrarPaginaMarcada(hit.pagina, m);
                if (!filtrada.linhas.isEmpty()) {
                    abas.append({hit.tabela, std::move(filtrada)});
                }
            }
        }
        return abas;
    }

    PainelPesquisaAvancada::EscolhaMarcadas
    PainelPesquisaAvancada::perguntarEscopoMarcadas(const char* titulo, const char* pergunta, qint64 marcadas) {
        ++contadorPerguntasMarcadas_;
        if (escolhaMarcadasTeste_.has_value()) {
            return *escolhaMarcadasTeste_;
        }
        // Enter takes every row: it never leaves one out.
        const int resposta = perguntar(this, {.titulo = t(titulo),
                                              .texto = tq(pergunta, marcadas),
                                              .botoes = {t("terms.all_found"), tq("terms.marked_rows", marcadas),
                                                         t("button.cancel")},
                                              .escape = 2});
        constexpr std::array escolhas = {EscolhaMarcadas::ResultadoCompleto, EscolhaMarcadas::SomenteMarcadas,
                                         EscolhaMarcadas::Cancelar};
        return escolhas.at(static_cast<std::size_t>(resposta));
    }

    void PainelPesquisaAvancada::definirEscolhaMarcadasParaTeste(
        std::optional<EscolhaMarcadas> escolha) {
        escolhaMarcadasTeste_ = escolha;
    }

    int PainelPesquisaAvancada::perguntasMarcadasExibidas() const {
        return contadorPerguntasMarcadas_;
    }

    void PainelPesquisaAvancada::copiarDadosResultado() {
        const ResultadoTabelaTermos* hit = tabelaResultadoAtual();
        if (!hit || hit->pagina.colunas.isEmpty()) {
            return;
        }
        const ResultadoTabelaTermos achada = *hit; // another result may come while the question is open
        if (const QSet<qint64> marcas = marcasPorTabela_.value(achada.tabela); !marcas.isEmpty()) {
            switch (perguntarEscopoMarcadas("display.copy", "terms.ask_copy", marcas.size())) {
            case EscolhaMarcadas::Cancelar:
                return;
            case EscolhaMarcadas::SomenteMarcadas:
                copiarPagina(filtrarPaginaMarcada(achada.pagina, marcas));
                return;
            case EscolhaMarcadas::ResultadoCompleto:
                break;
            }
        }
        if (achada.truncado) {
            copiaPedida_ = achada.tabela;
            emit achadasSolicitadas(achada.tabela);
        } else {
            copiarPagina(achada.pagina);
        }
    }

    void PainelPesquisaAvancada::receberAchadas(const PaginaDados& pagina) {
        if (!copiaPedida_.isEmpty() && pagina.tabela == copiaPedida_) {
            copiarPagina(pagina);
        }
    }

    void PainelPesquisaAvancada::copiarPagina(PaginaDados pagina) {
        const qsizetype linhas = pagina.linhas.size();
        ModeloPaginaTabela temp;
        temp.definirPagina(std::move(pagina));
        copiarTexto(temp.paginaComoTsv(true), tq("copied.hits", linhas));
    }

    void PainelPesquisaAvancada::copiarTexto(const QString& texto, const QString& aviso) {
        copiaPedida_.clear();
        QApplication::clipboard()->setText(texto);
        emit copiado(aviso);
    }

    void PainelPesquisaAvancada::pedirRelatorio(const QString& extensao) {
        QList<QPair<QString, PaginaDados>> marcadas = paginasMarcadasTodas();
        if (!marcadas.isEmpty()) {
            switch (perguntarEscopoMarcadas("export.title", "terms.ask_export", totalLinhasMarcadas())) {
            case EscolhaMarcadas::Cancelar:
                return;
            case EscolhaMarcadas::ResultadoCompleto:
                marcadas.clear();
                break;
            case EscolhaMarcadas::SomenteMarcadas:
                break;
            }
        }
        if (temRelatorio()) { // the question may have been open for a while
            emit relatorioSolicitado(extensao, marcadas);
        }
    }

    QStringList PainelPesquisaAvancada::tabelasEncontradas() const {
        QStringList nomes;
        for (const ResultadoTabelaTermos& hit : ultimoResultado_.tabelas) {
            nomes.append(hit.tabela);
        }
        return nomes;
    }

    void PainelPesquisaAvancada::definirMenuExportar(QMenu* menu) {
        botaoExportarCsv_->setMenu(menu);
    }

    EditorTermosComEtapas* PainelPesquisaAvancada::editorTermos() const {
        return caixaTermos_;
    }

    QPlainTextEdit* PainelPesquisaAvancada::caixaNaoEncontrados() const {
        return caixaNaoEncontrados_;
    }

    QSplitter* PainelPesquisaAvancada::divisorVertical() const {
        return divisorVertical_;
    }

    QSplitter* PainelPesquisaAvancada::divisorResultado() const {
        return divisorResultado_;
    }

    ColunasDaGrade* PainelPesquisaAvancada::colunas() const {
        return colunas_;
    }

    QTableView* PainelPesquisaAvancada::gradeResultado() const {
        return gradeResultado_;
    }

    ModeloPaginaTabela* PainelPesquisaAvancada::modeloResultado() const {
        return modeloResultado_;
    }

    const QList<EtapaPesquisaTermos>& PainelPesquisaAvancada::etapasAtivas() const {
        return etapasAtivas_;
    }

} // namespace mdb2sql
