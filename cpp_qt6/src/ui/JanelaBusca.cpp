// The search box of the Data tab: the current table or all of them (a list "table (rows)" in the place of the grid).
#include "ui/JanelaPrincipal.h"

#include "dominio/Formatacao.h"
#include "ui/Tema.h"
#include "ui/Textos.h"

#include <QAction>
#include <QButtonGroup>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QStackedWidget>
#include <QTableView>
#include <QTimer>

namespace mdb2sql {

    namespace {

        // A curved arrow to the left, drawn on each use: always in the faint color of the theme and sharp at any scale.
        class SetaDeVoltar final : public QIconEngine {
        public:
            void paint(QPainter* p, const QRect& area, QIcon::Mode /*modo*/, QIcon::State /*estado*/) override {
                constexpr qreal lado = 16; // the numbers below are in a 16x16 square
                p->save();
                p->setRenderHint(QPainter::Antialiasing);
                p->translate(area.topLeft());
                p->scale(area.width() / lado, area.height() / lado);
                p->setPen(QPen(QApplication::palette().color(QPalette::PlaceholderText), 1.5, Qt::SolidLine, Qt::RoundCap,
                               Qt::RoundJoin));
                QPainterPath curva(QPointF(3, 6.5));
                curva.lineTo(9.5, 6.5);
                curva.cubicTo(14, 6.5, 14, 13, 9.5, 13);
                curva.lineTo(6, 13);
                p->drawPath(curva);
                p->drawPolyline(QPolygonF({{6, 3.5}, {3, 6.5}, {6, 9.5}}));
                p->restore();
            }
            QPixmap pixmap(const QSize& tamanho, QIcon::Mode modo, QIcon::State estado) override {
                QPixmap desenho(tamanho);
                desenho.fill(Qt::transparent);
                QPainter p(&desenho);
                paint(&p, desenho.rect(), modo, estado);
                return desenho;
            }
            [[nodiscard]] QIconEngine* clone() const override { return new SetaDeVoltar; }
        };

    } // namespace

    QWidget* JanelaPrincipal::criarEscopo() {
        auto* quadro = comNome(new QWidget, "scope.name");
        auto* linha = new QHBoxLayout(quadro);
        linha->setContentsMargins(0, 0, 0, 0);
        linha->setSpacing(0);
        botaoSoAtual_ = comTexto(new QPushButton, "scope.table");
        botaoTodas_ = comTexto(new QPushButton, "scope.all");
        botaoSoAtual_->setObjectName(QStringLiteral("botaoEscopoTabela"));
        botaoTodas_->setObjectName(QStringLiteral("botaoEscopoTodas"));
        botaoSoAtual_->setProperty("segmento", QStringLiteral("esquerdo"));
        botaoTodas_->setProperty("segmento", QStringLiteral("direito"));
        auto* grupo = new QButtonGroup(this);
        for (QPushButton* botao : {botaoSoAtual_, botaoTodas_}) {
            botao->setCheckable(true);
            botao->setFixedHeight(tema::alturaControle);
            grupo->addButton(botao);
            linha->addWidget(botao);
        }
        (prefs_.soTabelaAtual ? botaoSoAtual_ : botaoTodas_)->setChecked(true);
        connect(grupo, &QButtonGroup::buttonClicked, this, &JanelaPrincipal::mudarEscopo);
        connect(botaoTodas_, &QPushButton::toggled, this, [this](bool todas) {
            (todas ? acaoEscopoTodas_ : acaoEscopoAtual_)->setChecked(true);
            atualizarDicaBusca();
        });
        return quadro;
    }

    QWidget* JanelaPrincipal::criarListaDeAchadas() {
        listaAchadas_ = comNome(new QListWidget, "search.found_name");
        listaAchadas_->setObjectName(QStringLiteral("listaAchadas"));
        listaAchadas_->setAlternatingRowColors(true);
        const auto abrir = [this](const QListWidgetItem* item) {
            if (item) { // none: the click already opened it and the list is gone
                abrirAchada(item->data(Qt::UserRole).toString());
            }
        };
        connect(listaAchadas_, &QListWidget::itemClicked, this, abrir);
        connect(listaAchadas_, &QListWidget::itemActivated, this, abrir); // Enter
        voltarParaLista_ = comDica(buscaDados_->addAction(QIcon(new SetaDeVoltar), QLineEdit::TrailingPosition), "search.back");
        voltarParaLista_->setObjectName(QStringLiteral("voltarParaLista"));
        voltarParaLista_->setVisible(false);
        connect(voltarParaLista_, &QAction::triggered, this, [this] { definirEscopo(false); });
        connect(buscaDados_, &QLineEdit::textChanged, this, [this](const QString& texto) {
            if (texto != termoAchado_) {
                voltarParaLista_->setVisible(false);
            }
        });
        return listaAchadas_;
    }

    bool JanelaPrincipal::procurandoEmTodas() const {
        return botaoTodas_->isChecked() && !buscaDados_->text().trimmed().isEmpty();
    }

    bool JanelaPrincipal::listaNaTela() const {
        return pilhaDados_->currentWidget() == listaAchadas_;
    }

    void JanelaPrincipal::definirEscopo(bool soTabelaAtual) {
        (soTabelaAtual ? botaoSoAtual_ : botaoTodas_)->setChecked(true);
        mudarEscopo();
    }

    // With an empty box the grid is the same in both: nothing loads again.
    void JanelaPrincipal::mudarEscopo() {
        voltarParaLista_->setVisible(false);
        if (!buscaDados_->text().trimmed().isEmpty()) {
            procurar();
        }
    }

    void JanelaPrincipal::procurar() {
        timerBusca_->stop();
        limparAchadas();
        if (procurandoEmTodas() && !caminhoAtual_.isEmpty()) {
            pilhaDados_->setCurrentWidget(listaAchadas_);
            termoAchado_ = buscaDados_->text();
            QStringList tabelas;
            for (const EntradaCatalogo& entrada : modeloTabelas_->entradas()) {
                if (entrada.estado != EstadoContagem::Erro) { // the Log already says that it cannot be read
                    tabelas.append(entrada.nome);
                }
            }
            controlador_.procurarEmTodas(termoAchado_, tabelas);
        } else {
            deslocamentoAtual_ = 0;
            solicitarPaginaAtual();
        }
        atualizarControlesPaginacao();
        atualizarRodapeDados();
        atualizarAcoesExportacao();
    }

    void JanelaPrincipal::limparAchadas() {
        controlador_.cancelarBusca();
        listaAchadas_->clear();
        achadas_.reset();
        pilhaDados_->setCurrentWidget(gradeDados_);
    }

    void JanelaPrincipal::aoTabelasAchadas(const QList<EntradaCatalogo>& tabelas) {
        achadas_ = tabelas;
        for (const EntradaCatalogo& achada : tabelas) {
            auto* item = new QListWidgetItem(t("search.found_item").arg(achada.nome, formatarNumeroMilhar(achada.linhas)), listaAchadas_);
            item->setData(Qt::UserRole, achada.nome);
        }
        atualizarRodapeDados();
        atualizarAcoesExportacao();
    }

    // The table opens with the same search and no value filter: the grid shows the number of the list. The arrow in the box
    // goes back to the list.
    void JanelaPrincipal::abrirAchada(const QString& tabela) {
        limparAchadas();
        botaoSoAtual_->setChecked(true);
        filtrosAtivos_.clear();
        atualizarBarraFiltros();
        if (tabela == tabelaAtual_) {
            procurar();
        } else {
            abrirTabela(tabela);
            marcarNaLista(tabela);
        }
        voltarParaLista_->setVisible(true);
        gradeDados_->setFocus();
    }

} // namespace mdb2sql
