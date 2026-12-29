// Wrapping flow layout that keeps controls on one line when space allows and wraps cleanly
// on narrow windows (720 px), distributing spare horizontal space to expanding widgets.
#pragma once

#include <QLayout>
#include <QLayoutItem>
#include <QList>
#include <QMargins>
#include <QPoint>
#include <QRect>
#include <QResizeEvent>
#include <QSize>
#include <QSizePolicy>
#include <QWidget>

#include <algorithm>

namespace mdb2sql {

    class LayoutFluxo final : public QLayout {
    public:
        explicit LayoutFluxo(int espacoH = 8, int espacoV = 6, bool aDireita = false)
            : espacoH_(espacoH), espacoV_(espacoV), aDireita_(aDireita) {
            setContentsMargins(0, 0, 0, 0);
        }

        ~LayoutFluxo() override {
            while (QLayoutItem* item = takeAt(0)) {
                delete item;
            }
        }

        void addItem(QLayoutItem* item) override { itens_.append(item); }
        int count() const override { return static_cast<int>(itens_.size()); }
        QLayoutItem* itemAt(int i) const override {
            return (i >= 0 && i < count()) ? itens_.at(i) : nullptr;
        }
        QLayoutItem* takeAt(int i) override {
            return (i >= 0 && i < count()) ? itens_.takeAt(i) : nullptr;
        }
        Qt::Orientations expandingDirections() const override { return {}; }
        bool hasHeightForWidth() const override { return true; }
        int heightForWidth(int width) const override {
            return posicionar(QRect(0, 0, width, 0), true);
        }
        void setGeometry(const QRect& rect) override {
            QLayout::setGeometry(rect);
            posicionar(rect, false);
        }
        QSize sizeHint() const override {
            int largura = 0;
            int altura = 0;
            int visiveis = 0;
            for (const QLayoutItem* item : itens_) {
                if (item->widget() && item->widget()->isHidden()) {
                    continue;
                }
                if (visiveis > 0) {
                    largura += espacoH_;
                }
                largura += larguraBase(item);
                altura = std::max(altura, item->sizeHint().height());
                ++visiveis;
            }
            const QMargins m = contentsMargins();
            return {largura + m.left() + m.right(), altura + m.top() + m.bottom()};
        }
        QSize minimumSize() const override {
            QSize tamanho;
            for (const QLayoutItem* item : itens_) {
                if (item->widget() && item->widget()->isHidden()) {
                    continue;
                }
                const QSize itemMin(larguraBase(item), item->minimumSize().height());
                tamanho = tamanho.expandedTo(itemMin);
            }
            const QMargins m = contentsMargins();
            return tamanho + QSize(m.left() + m.right(), m.top() + m.bottom());
        }

    private:
        [[nodiscard]] static bool expandeHorizontal(const QLayoutItem* item) {
            const QWidget* w = item->widget();
            return w && (w->sizePolicy().horizontalPolicy() & QSizePolicy::ExpandFlag) != 0;
        }

        [[nodiscard]] static int larguraBase(const QLayoutItem* item) {
            if (expandeHorizontal(item)) {
                const QWidget* w = item->widget();
                return std::max(item->minimumSize().width(), w ? w->minimumWidth() : 0);
            }
            return item->sizeHint().width();
        }

        int posicionar(const QRect& rect, bool soMedir) const {
            const QMargins m = contentsMargins();
            const QRect area = rect.adjusted(m.left(), m.top(), -m.right(), -m.bottom());

            QList<QList<QLayoutItem*>> linhas;
            linhas.emplaceBack();
            int usado = 0;
            for (QLayoutItem* item : itens_) {
                if (item->widget() && item->widget()->isHidden()) {
                    continue;
                }
                const int w = larguraBase(item);
                const int extra = linhas.last().isEmpty() ? 0 : espacoH_;
                if (!linhas.last().isEmpty() && usado + extra + w > area.width()) {
                    linhas.emplaceBack();
                    usado = 0;
                }
                usado += (linhas.last().isEmpty() ? 0 : espacoH_) + w;
                linhas.last().append(item);
            }

            int y = area.y();
            bool primeiraLinha = true;
            for (const QList<QLayoutItem*>& linha : linhas) {
                if (linha.isEmpty()) {
                    continue;
                }
                if (!primeiraLinha) {
                    y += espacoV_;
                }
                primeiraLinha = false;

                QList<int> larguras;
                QList<int> expansivos;
                int soma = 0;
                for (int i = 0; i < linha.size(); ++i) {
                    const int w = larguraBase(linha.at(i));
                    larguras.append(w);
                    soma += w;
                    if (expandeHorizontal(linha.at(i))) {
                        expansivos.append(i);
                    }
                }
                const int gaps = espacoH_ * static_cast<int>(linha.size() - 1);
                if (linha.size() == 1 && area.width() > 0 && larguras[0] > area.width()) {
                    larguras[0] = area.width();
                }
                const int sobra = std::max(0, area.width() - soma - gaps);
                if (!expansivos.isEmpty() && sobra > 0) {
                    const int porItem = sobra / static_cast<int>(expansivos.size());
                    const int resto = sobra % static_cast<int>(expansivos.size());
                    for (int k = 0; k < expansivos.size(); ++k) {
                        larguras[expansivos.at(k)] += porItem + (k < resto ? 1 : 0);
                    }
                }

                int alturaLinha = 0;
                QList<int> alturas;
                for (int i = 0; i < linha.size(); ++i) {
                    const int h = linha.at(i)->hasHeightForWidth()
                                      ? linha.at(i)->heightForWidth(larguras.at(i))
                                      : std::max(linha.at(i)->sizeHint().height(),
                                                 linha.at(i)->minimumSize().height());
                    alturas.append(h);
                    alturaLinha = std::max(alturaLinha, h);
                }

                if (!soMedir) {
                    int x = area.x() + (aDireita_ && expansivos.isEmpty() ? sobra : 0);
                    for (int i = 0; i < linha.size(); ++i) {
                        const int dy = (alturaLinha - alturas.at(i)) / 2;
                        linha.at(i)->setGeometry(
                            QRect(QPoint(x, y + dy), QSize(larguras.at(i), alturas.at(i))));
                        x += larguras.at(i) + espacoH_;
                    }
                }
                y += alturaLinha;
            }
            return y - rect.y() + m.bottom();
        }

        QList<QLayoutItem*> itens_;
        int espacoH_ = 8;
        int espacoV_ = 6;
        bool aDireita_ = false; // a line without an expanding widget ends at the right side
    };

    // A pane of a splitter with a wrapping bar. The splitter only knows the height of one line, so the pane raises its own
    // minimum when the bar wraps; without it the second line was drawn over the next pane.
    class BlocoComFluxo final : public QWidget {
    public:
        BlocoComFluxo(const LayoutFluxo* barra, int alturaDoResto) : barra_(barra), alturaDoResto_(alturaDoResto) {}

    protected:
        void resizeEvent(QResizeEvent* evento) override {
            QWidget::resizeEvent(evento);
            setMinimumHeight(alturaDoResto_ + barra_->heightForWidth(width()));
        }

    private:
        const LayoutFluxo* barra_;
        int alturaDoResto_;
    };

} // namespace mdb2sql
