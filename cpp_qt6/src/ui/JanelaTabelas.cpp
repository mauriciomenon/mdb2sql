// The table list of the main window.
#include "ui/JanelaPrincipal.h"

#include "dominio/Formatacao.h"
#include "ui/DicaTexto.h"
#include "ui/ListaTabelas.h"
#include "ui/PainelLog.h"
#include "ui/Tema.h"

#include <QHeaderView>
#include <QLineEdit>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QVBoxLayout>

#include <algorithm>

namespace mdb2sql {

    QWidget* JanelaPrincipal::criarPainelTabelas() {
        auto* painel = new QWidget;
        painel->setMinimumWidth(tema::larguraMinPainelTabelas);
        auto* layout = new QVBoxLayout(painel);
        layout->setContentsMargins(0, tema::espacoGrupo - tema::espacoCurto, 0, 0);
        layout->setSpacing(tema::espacoCurto);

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

    // As wide as the longest name, from 262 px to 35% of the window, until the user drags the divider.
    void JanelaPrincipal::ajustarLarguraLista() {
        if (listaArrastada_) {
            return;
        }
        const int maximo = std::max(tema::larguraPainelTabelas, width() * tema::porcentoMaxPainelTabelas / 100);
        const int largura = std::clamp(listaTabelas_->larguraNecessaria(), tema::larguraPainelTabelas, maximo);
        divisorLista_->setSizes({largura, divisorLista_->width() - largura - divisorLista_->handleWidth()});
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

    void JanelaPrincipal::atualizarDicaFiltro() {
        filtroTabelas_->setPlaceholderText(
            (modeloTabelas_->rowCount() == 1 ? QStringLiteral("Filtrar %1 tabela")
                                             : QStringLiteral("Filtrar %1 tabelas"))
                .arg(formatarNumeroMilhar(modeloTabelas_->rowCount())));
    }

} // namespace mdb2sql
