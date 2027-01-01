// The Data tab of the main window: search, rows per page, value filters, pages and order.
#include "dominio/Idioma.h"
#include "ui/JanelaPrincipal.h"

#include "dominio/Formatacao.h"
#include "ui/Caixas.h"
#include "ui/Colunas.h"
#include "ui/Grades.h"
#include "ui/LayoutFluxo.h"
#include "ui/PainelLog.h"
#include "ui/PainelPesquisaAvancada.h"
#include "ui/RotuloElidido.h"
#include "ui/Tema.h"
#include "ui/Textos.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QStackedWidget>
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
        constexpr std::chrono::milliseconds atrasoEspera{1000};
        constexpr int sobraDaBusca = 40; // the sides of the search box and its clear button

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
        buscaDados_->setFixedHeight(tema::alturaBuscaDados);
        buscaDados_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        comDica(buscaDados_, "tip.search");
        QWidget* escopo = criarEscopo();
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
        timerEspera_ = new QTimer(this);
        timerEspera_->setSingleShot(true);
        timerEspera_->setInterval(atrasoEspera);
        connect(timerEspera_, &QTimer::timeout, this, [this] {
            mostrarEspera(true);
            if (!listaNaTela()) {
                rodapeDados_->setText(t("status.loading_table").arg(consultaPedida_.tabela));
            }
        });
        rotuloLinhas->setBuddy(seletorLinhas_);
        layoutLinhas->addWidget(rotuloLinhas);
        layoutLinhas->addWidget(seletorLinhas_);

        botaoColunas_ = comDica(comTexto(new QPushButton, "action.columns"), "tip.columns");
        botaoColunas_->setObjectName(QStringLiteral("botaoColunas"));
        botaoColunas_->setFixedHeight(tema::alturaControle);

        controles->addWidget(buscaDados_);
        controles->addWidget(escopo);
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
        modeloDados_->definirColunaMarcaHabilitada(true);
        connect(modeloDados_, &ModeloPaginaTabela::marcasAlteradas, this, &JanelaPrincipal::aoMarcasMudarem);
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
        pilhaDados_ = new QStackedWidget;
        pilhaDados_->addWidget(gradeDados_);
        pilhaDados_->addWidget(criarListaDeAchadas());

        // Footer with row range on the left; "Only marked" and the compact ◀ ▶ pagination on the right (as Go/Rust/Python).
        auto* barraRodape = new QHBoxLayout;
        barraRodape->setContentsMargins(0, 0, 0, 0);
        barraRodape->setSpacing(tema::espacoMinimo);
        rodapeDados_ = new RotuloElidido;
        rodapeDados_->setObjectName(QStringLiteral("rodapeDados"));
        caixaSoMarcadas_ = comTexto(new QCheckBox, "mark.only");
        caixaSoMarcadas_->setObjectName(QStringLiteral("caixaSoMarcadas"));
        caixaSoMarcadas_->hide();
        connect(caixaSoMarcadas_, &QCheckBox::toggled, this, &JanelaPrincipal::definirSoMarcadas);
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
        barraRodape->addWidget(caixaSoMarcadas_);
        barraRodape->addSpacing(tema::espacoMinimo);
        barraRodape->addWidget(botaoAnterior_);
        barraRodape->addWidget(botaoProxima_);

        auto* gradeERodape = new QVBoxLayout;
        gradeERodape->setSpacing(tema::espacoMinimo);
        gradeERodape->addWidget(pilhaDados_, 1);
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
        if (sqlRodando_ && controlador_.cancelarSqlSeParar()) { // the table does not wait for a long query
            sqlRodando_ = false;
            const QString texto = QStringLiteral("SQL: %1").arg(t("error.cancelled"));
            rodapeSql_->setText(texto);
            registrar(texto, NivelLog::Info);
        }
        tabelaAtual_ = nome;
        voltarParaLista_->setVisible(false); // this table did not come from the list
        mostrarSoMarcadas(false);            // it was of the table left behind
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
        if ((alvo == gradeDados_->viewport() || alvo == painelTermos_->gradeResultado()->viewport()) &&
            evento->type() == QEvent::Resize && seletorLinhas_->currentData().toInt() == kLinhasAjustadas) {
            timerAjuste_->start();
        }
        return QMainWindow::eventFilter(alvo, evento);
    }

    // Fit to window, with the grid at another height: the page that has the first row on the screen.
    void JanelaPrincipal::ajustarPaginaAJanela() {
        const int linhas = linhasPorPagina(gradeDados_);
        if (linhas != consultaPedida_.limite) {
            deslocamentoAtual_ = deslocamentoAtual_ / linhas * linhas;
            solicitarPaginaAtual();
        }
        painelTermos_->atualizarLinhasNaTela();
    }

    ConsultaPagina JanelaPrincipal::montarConsultaAtual() const {
        ConsultaPagina req;
        req.tabela = tabelaAtual_;
        req.limite = linhasPorPagina(gradeDados_);
        req.deslocamento = deslocamentoAtual_;
        req.busca = procurandoEmTodas() ? QString() : buscaDados_->text(); // the one of the list does not narrow the grid
        req.colunaOrdem = colunaOrdem_;
        req.ordemDesc = ordemDesc_;
        req.filtros = filtrosAtivos_;
        req.marcadas = marcas_.value(tabelaAtual_);
        req.soMarcadas = soMarcadas();
        return req;
    }

    void JanelaPrincipal::solicitarPaginaAtual() {
        if (tabelaAtual_.isEmpty()) {
            return;
        }
        consultaPedida_ = montarConsultaAtual();
        timerEspera_->start();
        controlador_.carregarPagina(consultaPedida_);
    }

    void JanelaPrincipal::aoPaginaCarregada(const PaginaDados& pagina) {
        mostrarEspera(false);
        consultaNaTela_ = consultaPedida_; // only the answer of the last request gets here
        totalFiltradoAtual_ = pagina.totalFiltrado;
        deslocamentoAtual_ = pagina.deslocamento;
        restaurandoVista_ = false;
        colunasDados_->trocarLinhas(std::exchange(tabelaNaGrade_, pagina.tabela) == pagina.tabela, [this, &pagina] {
            modeloDados_->definirMarcas(marcas_.value(pagina.tabela));
            modeloDados_->definirPagina(pagina);
        });
        mostrarOrdem();
        atualizarControlesPaginacao();
        atualizarRodapeDados();
        atualizarAcoesExportacao();
    }

    void JanelaPrincipal::mostrarOrdem() {
        // By name: after F5 the column may be in another place.
        const auto ordenada = static_cast<int>(modeloDados_->pagina().colunas.indexOf(colunaOrdem_));
        QHeaderView* cabecalho = gradeDados_->horizontalHeader();
        cabecalho->setSortIndicatorShown(ordenada >= 0);
        cabecalho->setSortIndicator(ordenada < 0 ? -1 : ordenada + 1, // after the column of the marks
                                    ordemDesc_ ? Qt::DescendingOrder : Qt::AscendingOrder);
    }

    void JanelaPrincipal::atualizarDicaBusca() {
        const QString deTodas = t("search.placeholder_all");
        const QString daAtual = t("search.placeholder");
        buscaDados_->setPlaceholderText(botaoTodas_->isChecked() ? deTodas
                                        : tabelaAtual_.isEmpty() ? daAtual
                                                                 : t("search.placeholder_table").arg(tabelaAtual_));
        // Never narrower than the two hints; the name of the table only shows when there is room.
        const QFontMetrics metrica = buscaDados_->fontMetrics();
        buscaDados_->setMinimumWidth(std::max({tema::larguraMinBuscaDados, metrica.horizontalAdvance(deTodas) + sobraDaBusca,
                                               metrica.horizontalAdvance(daAtual) + sobraDaBusca}));
    }

    void JanelaPrincipal::atualizarRodapeDados() {
        const PaginaDados& pagina = modeloDados_->pagina();
        const qint64 marcadas = marcas_.value(pagina.tabela).size();
        caixaSoMarcadas_->setVisible(marcadas > 0 && !listaNaTela());
        if (listaNaTela()) {
            rodapeDados_->setText(achadas_ ? tn("status.found", achadas_->size()).arg(formatarNumeroMilhar(achadas_->size()), termoAchado_)
                                           : t("status.found_running"));
            return;
        }
        if (pagina.tabela.isEmpty()) {
            return; // nothing open, or the message of an error
        }
        const qint64 n = pagina.linhasDaConsulta;
        const bool filtrada = !consultaNaTela_.soMarcadas &&
                              (!consultaNaTela_.filtros.isEmpty() || !consultaNaTela_.busca.trimmed().isEmpty());
        gradeDados_->setProperty(tema::propAvisoVazio, t(filtrada || consultaNaTela_.soMarcadas ? "empty.no_match" : "empty.no_rows"));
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
        if (filtrada) {
            texto += tn("page.found", totalFiltradoAtual_);
        }
        if (marcadas > 0) {
            texto += tq("mark.count", marcadas);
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
        mostrarEspera(false);
        if (consultaNaTela_.tabela == tabela &&
            (colunaOrdem_ != consultaNaTela_.colunaOrdem || ordemDesc_ != consultaNaTela_.ordemDesc)) {
            // The order failed: back to the one of the rows on the screen, in their page.
            colunaOrdem_ = consultaNaTela_.colunaOrdem;
            ordemDesc_ = consultaNaTela_.ordemDesc;
            deslocamentoAtual_ = consultaNaTela_.deslocamento;
            mostrarOrdem();
            avisar(t("status.table_error").arg(mensagem), NivelLog::Erro);
            solicitarPaginaAtual();
            return;
        }
        modeloDados_->limpar();
        consultaNaTela_ = {};
        totalFiltradoAtual_ = 0;
        atualizarControlesPaginacao();
        atualizarAcoesExportacao();
        atualizarRodapeDados();
        if (!listaNaTela()) {
            rodapeDados_->setText(t("status.table_failed").arg(tabela));
        }
        avisar(t("status.table_error").arg(mensagem), NivelLog::Erro);
    }

    void JanelaPrincipal::aoCabecalhoClicado(int secao) {
        const QStringList& cols = modeloDados_->pagina().colunas;
        if (secao < 1 || secao > static_cast<int>(cols.size())) {
            mostrarOrdem(); // the column of the marks has no order
            return;
        }
        const QString col = cols.at(secao - 1);
        // Ascending, descending and, on the third click, the order of the table.
        const bool mesma = colunaOrdem_ == col;
        colunaOrdem_ = mesma && ordemDesc_ ? QString() : col;
        ordemDesc_ = mesma && !ordemDesc_;
        deslocamentoAtual_ = 0;
        solicitarPaginaAtual();
    }

    // Column = value of the current cell, in place of another filter of the same column.
    void JanelaPrincipal::filtrarPelaCelula() {
        if (abas_->currentIndex() != 0 || listaNaTela()) { // the cell chosen is not on the screen
            return;
        }
        const QModelIndex celula = gradeDados_->currentIndex();
        const PaginaDados& pagina = modeloDados_->pagina();
        const int c = celula.column() - 1;                    // after the column of the marks
        if (c < 0 || pagina.tabela != tabelaAtual_) { // another table is on its way
            return;
        }
        const QString coluna = pagina.colunas.at(c);
        const QVariant valorBruto = celula.data(ModeloPaginaTabela::ValorBrutoRole);
        const QString textoCelula = modeloDados_->textoCelulaBruto(celula.row(), c);
        // Only a text has quotes: ativo = true, valor = 1.50, nome = 'A1'.
        const bool ehTexto = valorBruto.typeId() == QMetaType::QString && !pagina.ehNumerica.value(c);
        filtrosAtivos_.removeIf([&coluna](const FiltroValor& f) { return f.coluna == coluna; });
        filtrosAtivos_.append({coluna, valorBruto, ehTexto ? QStringLiteral("'%1'").arg(textoCelula) : textoCelula,
                               celula.data(ModeloPaginaTabela::EhNuloRole).toBool()});
        deslocamentoAtual_ = 0;
        atualizarBarraFiltros();
        solicitarPaginaAtual();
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
        const bool paginas = !tabelaAtual_.isEmpty() && !listaNaTela() && !consultaNaTela_.soMarcadas;
        botaoAnterior_->setEnabled(paginas && deslocamentoAtual_ > 0);
        botaoProxima_->setEnabled(paginas &&
                                  deslocamentoAtual_ + modeloDados_->pagina().linhasDaConsulta < totalFiltradoAtual_);
    }

} // namespace mdb2sql
