// Table list: the name column fills the list; a name longer than the list scrolls sideways and is never cut.
#pragma once

#include "modelos/ModeloListaTabelas.h"

#include <QHeaderView>
#include <QResizeEvent>
#include <QScrollBar>
#include <QTreeView>

#include <algorithm>

namespace mdb2sql {

    class ListaTabelas final : public QTreeView {
    public:
        explicit ListaTabelas(QWidget* pai = nullptr) : QTreeView(pai) {
            connect(header(), &QHeaderView::sectionResized, this, [this](int coluna, int, int) {
                if (coluna == ModeloListaTabelas::ColunaLinhas) {
                    ajustarNome();
                }
            });
        }

        void definirNomeMaisLongo(int largura) {
            nomeMaisLongo_ = largura;
            ajustarNome();
        }

        // Width of the whole list with the longest name in view.
        [[nodiscard]] int larguraNecessaria() const {
            return nomeMaisLongo_ + header()->sectionSize(ModeloListaTabelas::ColunaLinhas) +
                   2 * frameWidth() + verticalScrollBar()->sizeHint().width();
        }

    protected:
        void resizeEvent(QResizeEvent* evento) override {
            QTreeView::resizeEvent(evento);
            ajustarNome();
        }

    private:
        void ajustarNome() {
            const int livre = viewport()->width() - header()->sectionSize(ModeloListaTabelas::ColunaLinhas);
            header()->resizeSection(ModeloListaTabelas::ColunaNome, std::max(livre, nomeMaisLongo_));
        }

        int nomeMaisLongo_ = 0;
    };

} // namespace mdb2sql
