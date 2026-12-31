// The Data tab of the main window: search, rows per page, value filters, pages and order.
#include "ui/JanelaPrincipal.h"

#include "dominio/Formatacao.h"
#include "ui/Grades.h"
#include "ui/LayoutFluxo.h"
#include "ui/PainelPesquisaAvancada.h"
#include "ui/RotuloElidido.h"
#include "ui/Tema.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QTabWidget>
#include <QTableView>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <utility>

namespace mdb2sql {

    namespace {

        constexpr std::chrono::milliseconds atrasoBusca{200};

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
        buscaDados_->setAccessibleName(QStringLiteral("Pesquisar na tabela atual"));
        buscaDados_->setClearButtonEnabled(true);
        buscaDados_->setMinimumWidth(tema::larguraMinBuscaDados);
        buscaDados_->setFixedHeight(tema::alturaBuscaDados);
        buscaDados_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        buscaDados_->setPlaceholderText(QStringLiteral("Pesquisar na tabela atual"));

        timerBusca_ = new QTimer(this);
        timerBusca_->setSingleShot(true);
        timerBusca_->setInterval(atrasoBusca);

        auto* grupoLinhas = new QWidget;
        auto* layoutLinhas = new QHBoxLayout(grupoLinhas);
        layoutLinhas->setContentsMargins(0, 0, 0, 0);
        layoutLinhas->setSpacing(tema::espacoCurto);
        auto* rotuloLinhas = new QLabel(QStringLiteral("Linhas"));
        seletorLinhas_ = new tema::ComboLimpo;
        seletorLinhas_->setObjectName(QStringLiteral("seletorLinhas"));
        seletorLinhas_->setAccessibleName(QStringLiteral("Linhas por página"));
        seletorLinhas_->setFixedHeight(tema::alturaControle);
        seletorLinhas_->setMinimumWidth(tema::larguraMinSeletorLinhas);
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
        gradeDados_ = new tema::GradeDados;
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
        const auto fonteSetas = QFont(QLatin1StringView(tema::fonteSetas));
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
        buscaDados_->setPlaceholderText(QStringLiteral("Pesquisar na tabela atual %1").arg(nome));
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
        const bool filtrada = !filtrosAtivos_.isEmpty() || !buscaDados_->text().trimmed().isEmpty();
        gradeDados_->setProperty(tema::propAvisoVazio, filtrada ? QStringLiteral("Nenhuma linha corresponde.")
                                                                : QStringLiteral("Esta tabela não tem linhas."));
        QString texto;
        if (n == 0) {
            texto = QStringLiteral("%1: mostrando 0 de 0 linhas").arg(pagina.tabela);
        } else if (n == 1) {
            texto = QStringLiteral("%1: linha %2 de %3")
                        .arg(pagina.tabela, formatarNumeroMilhar(deslocamentoAtual_ + 1),
                             formatarNumeroMilhar(totalFiltradoAtual_));
        } else {
            texto = QStringLiteral("%1: linhas %2 a %3 de %4")
                        .arg(pagina.tabela, formatarNumeroMilhar(deslocamentoAtual_ + 1),
                             formatarNumeroMilhar(deslocamentoAtual_ + n),
                             formatarNumeroMilhar(totalFiltradoAtual_));
        }
        if (filtrada) {
            texto += totalFiltradoAtual_ == 1 ? QStringLiteral(" encontrada") : QStringLiteral(" encontradas");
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
        rodapeDados_->setText(QStringLiteral("%1: erro ao carregar").arg(tabela));
        mensagemStatus_->setText(QStringLiteral("Erro ao carregar a tabela: %1").arg(mensagem));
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
        QAction* acaoFiltrar = menu.addAction(QStringLiteral("Filtrar por este valor"));
        QAction* acaoCopiarCelula = menu.addAction(QStringLiteral("Copiar valor"));
        QAction* acaoCopiarLinha = menu.addAction(QStringLiteral("Copiar linha"));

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
        if (!temFiltros) {
            barraFiltros_->setVisible(false);
            textoFiltros_->clear();
            return;
        }
        QStringList partes;
        for (const FiltroValor& f : filtrosAtivos_) {
            const QString rotulo = f.rotulo.isEmpty() ? f.valor.toString() : f.rotulo;
            partes.append(f.ehNulo ? QStringLiteral("%1 IS NULL").arg(f.coluna)
                                   : QStringLiteral("%1 = %2").arg(f.coluna, rotulo));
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

} // namespace mdb2sql
