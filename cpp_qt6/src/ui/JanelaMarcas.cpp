// The marked rows of the Data tab: one set per table, on top of every page, "Only marked" and their menus. Another file
// and F5 clear them.
#include "ui/JanelaPrincipal.h"

#include "ui/Textos.h"

#include <QAction>
#include <QCheckBox>
#include <QMenu>
#include <QTableView>

namespace mdb2sql {

    bool JanelaPrincipal::soMarcadas() const {
        return caixaSoMarcadas_->isChecked() && !marcas_.value(tabelaAtual_).isEmpty();
    }

    void JanelaPrincipal::mostrarSoMarcadas(bool so) {
        const QSignalBlocker caixa(caixaSoMarcadas_);
        const QSignalBlocker acao(acaoSoMarcadas_);
        caixaSoMarcadas_->setChecked(so);
        acaoSoMarcadas_->setChecked(so);
    }

    void JanelaPrincipal::definirSoMarcadas(bool so) {
        mostrarSoMarcadas(so);
        deslocamentoAtual_ = 0;
        solicitarPaginaAtual();
    }

    // A row marked or unmarked stays where it is until the next page: nothing jumps in the grid.
    void JanelaPrincipal::aoMarcasMudarem() {
        const QString tabela = modeloDados_->pagina().tabela;
        if (modeloDados_->marcas().isEmpty()) {
            marcas_.remove(tabela);
            if (caixaSoMarcadas_->isChecked()) {
                definirSoMarcadas(false); // back to the search
            }
        } else {
            marcas_.insert(tabela, modeloDados_->marcas());
        }
        atualizarRodapeDados();
        atualizarAcoesExportacao();
    }

    void JanelaPrincipal::alternarMarcaAtual() {
        if (!listaNaTela()) { // the grid is behind the list of the tables found
            modeloDados_->alternarMarcaLinha(gradeDados_->currentIndex().row()); // no cell: row -1, nothing changes
        }
    }

    void JanelaPrincipal::desmarcarTodas() {
        modeloDados_->definirMarcas({});
        aoMarcasMudarem();
    }

    void JanelaPrincipal::limparMarcas() {
        marcas_.clear();
        modeloDados_->definirMarcas({});
        mostrarSoMarcadas(false);
    }

    void JanelaPrincipal::montarMenuMarcas(QMenu* menuEditar) {
        acaoMarcar_ = comTexto(menuEditar->addAction(QString()), "action.mark");
        acaoMarcar_->setObjectName(QStringLiteral("acaoMarcar"));
        acaoMarcar_->setShortcut(Qt::Key_Space);
        acaoMarcar_->setShortcutContext(Qt::WidgetWithChildrenShortcut); // in the grid; in a box, Space is a space
        gradeDados_->addAction(acaoMarcar_);
        connect(acaoMarcar_, &QAction::triggered, this, &JanelaPrincipal::alternarMarcaAtual);
        acaoDesmarcarTodas_ = comTexto(menuEditar->addAction(QString()), "action.unmark_all");
        acaoDesmarcarTodas_->setObjectName(QStringLiteral("acaoDesmarcarTodas"));
        connect(acaoDesmarcarTodas_, &QAction::triggered, this, &JanelaPrincipal::desmarcarTodas);
    }

} // namespace mdb2sql
