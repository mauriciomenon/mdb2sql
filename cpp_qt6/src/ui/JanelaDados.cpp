// The Data tab of the main window: search, rows per page, value filters, pages and order.
#include "dominio/Idioma.h"
#include "ui/JanelaPrincipal.h"

#include "dominio/Formatacao.h"
#include "ui/Caixas.h"
#include "ui/Colunas.h"
#include "ui/Grades.h"
#include "ui/LayoutFluxo.h"
#include "ui/PainelPesquisaAvancada.h"
#include "ui/RotuloElidido.h"
#include "ui/Tema.h"
#include "ui/Textos.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QTabWidget>
#include <QTableView>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <utility>

namespace mdb2sql {

    namespace {

        constexpr std::chrono::milliseconds atrasoBusca{200};
        constexpr std::chrono::milliseconds atrasoAjuste{150};

    } // namespace

    QWidget* JanelaPrincipal::criarAbaDados() {
        auto* aba = new QWidget;
        auto* layout = new QVBoxLayout(aba);
        layout->setContentsMargins(0, tema::espacoGrupo, 0, 0);
        layout->setSpacing(tema::espacoGrupo);

        // Wrapping search + rows bar matching Go/Rust/Python (never truncates search at 720 px).
        auto* controles = new LayoutFluxo(tema::espacoBarraFluxoH, tema::espacoBarraFluxoV);

        buscaDados_ = new QLineEdit;
        buscaDados_->setObjectName(QStringLiteral("buscaDados"));
        comNome(buscaDados_, "search.placeholder");
        buscaDados_->setClearButtonEnabled(true);
        buscaDados_->setMinimumWidth(tema::larguraMinBuscaDados);
        buscaDados_->setFixedHeight(tema::alturaBuscaDados);
        buscaDados_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        comDica(buscaDados_, "tip.search");
        atualizarDicaBusca();

        timerBusca_ = new QTimer(this);
        timerBusca_->setSingleShot(true);
        timerBusca_->setInterval(atrasoBusca);

        auto* grupoLinhas = new QWidget;
        auto* layoutLinhas = new QHBoxLayout(grupoLinhas);
        layoutLinhas->setContentsMargins(0, 0, 0, 0);
        layoutLinhas->setSpacing(tema::espacoCurto);
        auto* rotuloLinhas = comTexto(new QLabel, "rows.label");
        seletorLinhas_ = new tema::ComboLimpo;
        seletorLinhas_->setObjectName(QStringLiteral("seletorLinhas"));
        comNome(seletorLinhas_, "rows.name");
        comDica(seletorLinhas_, "tip.rows");
        preencherOpcoesDeLinhas(seletorLinhas_);
        traduzir(seletorLinhas_, [this] { seletorLinhas_->setItemText(seletorLinhas_->findData(kLinhasAjustadas), t("rows.fit")); });
        seletorLinhas_->setCurrentIndex(seletorLinhas_->findData(prefs_.linhas));
        timerAjuste_ = new QTimer(this);
        timerAjuste_->setSingleShot(true);
        timerAjuste_->setInterval(atrasoAjuste);
        connect(timerAjuste_, &QTimer::timeout, this, &JanelaPrincipal::ajustarPaginaAJanela);
        rotuloLinhas->setBuddy(seletorLinhas_);
        layoutLinhas->addWidget(rotuloLinhas);
        layoutLinhas->addWidget(seletorLinhas_);

        botaoColunas_ = comDica(comTexto(new QPushButton, "action.columns"), "tip.columns");
        botaoColunas_->setObjectName(QStringLiteral("botaoColunas"));
        botaoColunas_->setFixedHeight(tema::alturaControle);

        controles->addWidget(buscaDados_);
        controles->addWidget(grupoLinhas);
        controles->addWidget(botaoColunas_);
        layout->addLayout(controles);

        // Active filters strip (hidden when no filter is active).
        barraFiltros_ = new QWidget;
        barraFiltros_->setObjectName(QStringLiteral("barraFiltros"));
        barraFiltros_->setLayout(new LayoutFluxo(tema::espacoGrupo, tema::espacoCurto));
        botaoLimparFiltros_ = comTexto(new QPushButton(barraFiltros_), "action.clear_filters");
        botaoLimparFiltros_->setObjectName(QStringLiteral("botaoLimparFiltros"));
        barraFiltros_->setVisible(false);
        layout->addWidget(barraFiltros_);

        modeloDados_ = new ModeloPaginaTabela(this);
        gradeDados_ = new tema::GradeDados;
        gradeDados_->setObjectName(QStringLiteral("gradeDados"));
        comNome(gradeDados_, "a11y.data");
        gradeDados_->setModel(modeloDados_);
        configurarGradePadrao(gradeDados_);
        colunasDados_ = new ColunasDaGrade(gradeDados_, [this] { return tabelaAtual_; }, tema::paddingCelulaGradeX);
        connect(colunasDados_, &ColunasDaGrade::mudou, this, &JanelaPrincipal::contarOcultas);
        connect(botaoColunas_, &QPushButton::clicked, colunasDados_, &ColunasDaGrade::abrirCaixa);
        gradeDados_->viewport()->installEventFilter(this);
        gradeDados_->horizontalHeader()->setSectionsClickable(true);
        gradeDados_->horizontalHeader()->setSortIndicatorShown(false);
        gradeDados_->setContextMenuPolicy(Qt::CustomContextMenu);

        // Footer with row range on the left and compact ◀ ▶ pagination on the right (as Go/Rust/Python).
        auto* barraRodape = new QHBoxLayout;
        barraRodape->setContentsMargins(0, 0, 0, 0);
        barraRodape->setSpacing(tema::espacoMinimo);
        rodapeDados_ = new RotuloElidido;
        rodapeDados_->setObjectName(QStringLiteral("rodapeDados"));
        const auto fonteSetas = QFont(QLatin1StringView(tema::fonteSetas));
        botaoAnterior_ = new QPushButton(QStringLiteral("\u25C0"));
        botaoAnterior_->setFont(fonteSetas);
        botaoAnterior_->setObjectName(QStringLiteral("botaoPaginaAnterior"));
        comNome(botaoAnterior_, "page.prev");
        comDica(botaoAnterior_, "page.prev");
        botaoAnterior_->setFixedSize(tema::larguraBotaoPagina, tema::alturaBotaoPagina);
        botaoProxima_ = new QPushButton(QStringLiteral("\u25B6"));
        botaoProxima_->setFont(fonteSetas);
        botaoProxima_->setObjectName(QStringLiteral("botaoProximaPagina"));
        comNome(botaoProxima_, "page.next");
        comDica(botaoProxima_, "page.next");
        botaoProxima_->setFixedSize(tema::larguraBotaoPagina, tema::alturaBotaoPagina);
        barraRodape->addWidget(rodapeDados_, 1);
        barraRodape->addWidget(botaoAnterior_);
        barraRodape->addWidget(botaoProxima_);

        auto* gradeERodape = new QVBoxLayout;
        gradeERodape->setSpacing(tema::espacoMinimo);
        gradeERodape->addWidget(gradeDados_, 1);
        gradeERodape->addLayout(barraRodape);
        layout->addLayout(gradeERodape, 1);
        return aba;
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

    void JanelaPrincipal::abrirTabela(const QString& nome) {
        if (nome.isEmpty() || nome == tabelaAtual_) {
            return;
        }
        restaurandoVista_ = false;
        tabelaAtual_ = nome;
        atualizarDicaBusca();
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

    int JanelaPrincipal::linhasPorPagina(const QTableView* grade) const {
        const int escolha = seletorLinhas_->currentData().toInt();
        return escolha != kLinhasAjustadas
                   ? escolha
                   : std::max(1, grade->viewport()->height() / grade->verticalHeader()->defaultSectionSize());
    }

    bool JanelaPrincipal::eventFilter(QObject* alvo, QEvent* evento) {
        if (alvo == gradeDados_->viewport() && evento->type() == QEvent::Resize &&
            seletorLinhas_->currentData().toInt() == kLinhasAjustadas) {
            timerAjuste_->start();
        }
        return QMainWindow::eventFilter(alvo, evento);
    }

    // Fit to window, with the grid at another height: the page that has the first row on the screen.
    void JanelaPrincipal::ajustarPaginaAJanela() {
        const int linhas = linhasPorPagina(gradeDados_);
        if (linhas != linhasPedidas_) {
            deslocamentoAtual_ = deslocamentoAtual_ / linhas * linhas;
            solicitarPaginaAtual();
        }
    }

    ConsultaPagina JanelaPrincipal::montarConsultaAtual() const {
        ConsultaPagina req;
        req.tabela = tabelaAtual_;
        req.limite = linhasPorPagina(gradeDados_);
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
        const ConsultaPagina consulta = montarConsultaAtual();
        linhasPedidas_ = consulta.limite;
        controlador_.carregarPagina(consulta);
    }

    void JanelaPrincipal::aoPaginaCarregada(const PaginaDados& pagina) {
        totalFiltradoAtual_ = pagina.totalFiltrado;
        deslocamentoAtual_ = pagina.deslocamento;
        restaurandoVista_ = false;
        colunasDados_->trocarLinhas(std::exchange(tabelaNaGrade_, pagina.tabela) == pagina.tabela,
                                    [this, &pagina] { modeloDados_->definirPagina(pagina); });
        // By name: after F5 the column may be in another place.
        const auto ordenada = static_cast<int>(pagina.colunas.indexOf(colunaOrdem_));
        QHeaderView* cabecalho = gradeDados_->horizontalHeader();
        cabecalho->setSortIndicatorShown(ordenada >= 0);
        cabecalho->setSortIndicator(ordenada,
                                    ordemDesc_ ? Qt::DescendingOrder : Qt::AscendingOrder);
        atualizarControlesPaginacao();

        paginaFiltrada_ = !filtrosAtivos_.isEmpty() || !buscaDados_->text().trimmed().isEmpty();
        atualizarRodapeDados();
    }

    void JanelaPrincipal::atualizarDicaBusca() {
        buscaDados_->setPlaceholderText(tabelaAtual_.isEmpty() ? t("search.placeholder")
                                                               : t("search.placeholder_table").arg(tabelaAtual_));
    }

    void JanelaPrincipal::atualizarRodapeDados() {
        const PaginaDados& pagina = modeloDados_->pagina();
        if (pagina.tabela.isEmpty()) {
            return; // nothing open, or the message of an error
        }
        const qint64 n = pagina.linhas.size();
        gradeDados_->setProperty(tema::propAvisoVazio, t(paginaFiltrada_ ? "empty.no_match" : "empty.no_rows"));
        gradeDados_->viewport()->update();
        QString texto;
        if (n == 0) {
            texto = t("status.showing").arg(pagina.tabela, QStringLiteral("0"), QStringLiteral("0"));
        } else if (n == 1) {
            texto = t("page.row")
                        .arg(pagina.tabela, formatarNumeroMilhar(deslocamentoAtual_ + 1),
                             formatarNumeroMilhar(totalFiltradoAtual_));
        } else {
            texto = t("page.rows")
                        .arg(pagina.tabela, formatarNumeroMilhar(deslocamentoAtual_ + 1),
                             formatarNumeroMilhar(deslocamentoAtual_ + n),
                             formatarNumeroMilhar(totalFiltradoAtual_));
        }
        if (paginaFiltrada_) {
            texto += tn("page.found", totalFiltradoAtual_);
        }
        rodapeDados_->setText(texto);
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
        rodapeDados_->setText(t("status.table_failed").arg(tabela));
        mensagemStatus_->setText(t("status.table_error").arg(mensagem));
    }

    void JanelaPrincipal::aoCabecalhoClicado(int secao) {
        const QStringList& cols = modeloDados_->pagina().colunas;
        if (secao < 0 || secao >= static_cast<int>(cols.size())) {
            return;
        }
        const QString col = cols.at(secao);
        // Ascending, descending and, on the third click, the order of the table.
        const bool mesma = colunaOrdem_ == col;
        colunaOrdem_ = mesma && ordemDesc_ ? QString() : col;
        ordemDesc_ = mesma && !ordemDesc_;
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
        const QString textoLinha = modeloDados_->linhaComoTsv(r);
        const QString tabela = tabelaAtual_; // the page may change while the menu is open
        // Only a text has quotes: ativo = true, valor = 1.50, nome = 'A1'.
        const bool ehTexto = valorBruto.typeId() == QMetaType::QString && !modeloDados_->pagina().ehNumerica.value(c);
        const QString rotulo = ehTexto ? QStringLiteral("'%1'").arg(textoCelula) : textoCelula;

        QMenu menu(this);
        QAction* acaoFiltrar = menu.addAction(t("action.filter_value"));
        QAction* acaoCopiarCelula = menu.addAction(t("action.copy_value"));
        QAction* acaoCopiarLinha = menu.addAction(t("action.copy_row"));

        QAction* escolhida = menu.exec(gradeDados_->viewport()->mapToGlobal(pos));
        if (escolhida == acaoFiltrar && tabela == tabelaAtual_) {
            filtrosAtivos_.removeIf(
                [&coluna](const FiltroValor& f) { return f.coluna == coluna; });
            filtrosAtivos_.append({coluna, valorBruto, rotulo, ehNulo});
            deslocamentoAtual_ = 0;
            atualizarBarraFiltros();
            solicitarPaginaAtual();
        } else if (escolhida == acaoCopiarCelula) {
            QApplication::clipboard()->setText(textoCelula);
        } else if (escolhida == acaoCopiarLinha) {
            QApplication::clipboard()->setText(textoLinha);
        }
    }

    void JanelaPrincipal::atualizarBarraFiltros() {
        const bool temFiltros = !filtrosAtivos_.isEmpty();
        if (acaoLimparFiltros_) {
            acaoLimparFiltros_->setEnabled(temFiltros);
        }
        // One button per filter, a click removes it; then Clear filters.
        QLayout* linha = barraFiltros_->layout();
        while (QLayoutItem* item = linha->takeAt(0)) {
            if (item->widget() != botaoLimparFiltros_) {
                item->widget()->deleteLater();
                item->widget()->hide();
            }
            delete item;
        }
        if (temFiltros) {
            linha->addWidget(new QLabel(t(filtrosAtivos_.size() > 1 ? "filters.many" : "filters.one")));
        }
        for (const FiltroValor& f : filtrosAtivos_) {
            const QString rotulo = f.rotulo.isEmpty() ? f.valor.toString() : f.rotulo;
            const QString texto = f.ehNulo ? QStringLiteral("%1 IS NULL").arg(f.coluna)
                                           : QStringLiteral("%1 = %2").arg(f.coluna, rotulo);
            auto* botao = new QToolButton;
            botao->setProperty("filtro", true);
            botao->setText(QString(texto).replace(QLatin1Char('&'), QStringLiteral("&&")) + QStringLiteral("  \u00D7"));
            botao->setAccessibleName(t("filters.remove_name").arg(texto));
            botao->setToolTip(t("filters.remove"));
            connect(botao, &QToolButton::clicked, this, [this, coluna = f.coluna] {
                filtrosAtivos_.removeIf([&coluna](const FiltroValor& outro) { return outro.coluna == coluna; });
                deslocamentoAtual_ = 0;
                atualizarBarraFiltros();
                solicitarPaginaAtual();
            });
            linha->addWidget(botao);
        }
        linha->addWidget(botaoLimparFiltros_);
        barraFiltros_->setVisible(temFiltros);
    }

    void JanelaPrincipal::atualizarControlesPaginacao() {
        botaoAnterior_->setEnabled(!tabelaAtual_.isEmpty() && deslocamentoAtual_ > 0);
        botaoProxima_->setEnabled(!tabelaAtual_.isEmpty() &&
                                  deslocamentoAtual_ + modeloDados_->rowCount() < totalFiltradoAtual_);
    }

} // namespace mdb2sql
