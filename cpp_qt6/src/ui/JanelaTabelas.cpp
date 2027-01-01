// The table list of the main window.
#include "dominio/Idioma.h"
#include "ui/JanelaPrincipal.h"

#include "dominio/Formatacao.h"
#include "ui/DicaTexto.h"
#include "ui/ListaTabelas.h"
#include "ui/PainelLog.h"
#include "ui/Tema.h"
#include "ui/Textos.h"

#include <QHeaderView>
#include <QLineEdit>
#include <QMenu>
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
        comDica(filtroTabelas_, "tip.words");
        filtroTabelas_->setFixedHeight(tema::alturaControle);
        filtroTabelas_->setClearButtonEnabled(true);

        modeloTabelas_ = new ModeloListaTabelas(this);
        proxyTabelas_ = new OrdemDasTabelas(this);
        proxyTabelas_->setSourceModel(modeloTabelas_);
        proxyTabelas_->setFilterKeyColumn(ModeloListaTabelas::ColunaNome);
        proxyTabelas_->setFilterRole(ModeloListaTabelas::FiltroRole);
        proxyTabelas_->setSortRole(ModeloListaTabelas::OrdenacaoRole);
        proxyTabelas_->setSortCaseSensitivity(Qt::CaseInsensitive);

        listaTabelas_ = new ListaTabelas;
        listaTabelas_->setObjectName(QStringLiteral("listaTabelas"));
        comNome(listaTabelas_, "tables.title");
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

        listaTabelas_->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(listaTabelas_, &QTreeView::customContextMenuRequested, this, [this](const QPoint& pos) {
            const QString tabela = listaTabelas_->indexAt(pos).data(ModeloListaTabelas::NomeTabelaRole).toString();
            if (tabela.isEmpty()) {
                return;
            }
            auto* menu = new QMenu(this);
            menu->setAttribute(Qt::WA_DeleteOnClose);
            menu->addAction(t(modeloTabelas_->ehFavorita(tabela) ? "fav.remove" : "fav.add"), this,
                            [this, tabela] { alternarFavorita(tabela); });
            menu->popup(listaTabelas_->viewport()->mapToGlobal(pos));
        });

        layout->addWidget(filtroTabelas_);
        layout->addWidget(listaTabelas_, 1);
        return painel;
    }

    // Favorite tables first, with a star; only in memory, by the name of the table: another file and F5 keep them.
    void JanelaPrincipal::alternarFavorita(const QString& tabela) {
        if (tabela.isEmpty()) {
            return;
        }
        sincronizandoLista_ = true;
        modeloTabelas_->alternarFavorita(tabela);
        proxyTabelas_->invalidate();
        sincronizandoLista_ = false;
        ajustarNomeMaisLongo();
        marcarNaLista(tabelaAtual_);
    }

    void JanelaPrincipal::ajustarNomeMaisLongo() {
        int maior = 0;
        for (int linha = 0; linha < modeloTabelas_->rowCount(); ++linha) {
            const QString nome = modeloTabelas_->index(linha, ModeloListaTabelas::ColunaNome).data().toString();
            maior = std::max(maior, listaTabelas_->fontMetrics().horizontalAdvance(nome));
        }
        listaTabelas_->definirNomeMaisLongo(maior + tema::respiroNomeTabela);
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
            registrar(t("log.count_failed").arg(tabela, erro), NivelLog::Info); // the list already shows no count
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
        const QString dica = tq("tables.filter", modeloTabelas_->rowCount());
        filtroTabelas_->setPlaceholderText(dica);
        filtroTabelas_->setAccessibleName(dica);
    }

} // namespace mdb2sql
