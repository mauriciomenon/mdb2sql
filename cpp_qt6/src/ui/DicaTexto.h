// Tips show names, values and paths as they are stored: Qt alone reads "<b>x</b>" as HTML and hides the tags. A cell with
// a check has it in the middle and takes the click anywhere.
#pragma once

#include <QAbstractItemView>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTextDocument>
#include <QToolTip>

namespace mdb2sql {

    [[nodiscard]] inline QString textoDeDica(const QString& texto) {
        return Qt::mightBeRichText(texto) ? Qt::convertFromPlainText(texto) : texto;
    }

    class DelegadoDicaTexto final : public QStyledItemDelegate {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;

        bool helpEvent(QHelpEvent* evento, QAbstractItemView* vista,
                       const QStyleOptionViewItem& opcao, const QModelIndex& indice) override {
            const QString texto = indice.data(Qt::ToolTipRole).toString();
            if (!evento || !vista || evento->type() != QEvent::ToolTip || texto.isEmpty()) {
                return QStyledItemDelegate::helpEvent(evento, vista, opcao, indice);
            }
            QToolTip::showText(evento->globalPos(), textoDeDica(texto), vista->viewport(),
                               opcao.rect);
            return true;
        }

        void paint(QPainter* p, const QStyleOptionViewItem& opcao, const QModelIndex& indice) const override {
            QStyledItemDelegate::paint(p, opcao, indice);
            const QVariant estado = indice.data(Qt::CheckStateRole);
            if (!estado.isValid() || !opcao.widget) {
                return;
            }
            QStyleOptionViewItem caixa(opcao);
            const int lado = opcao.widget->style()->pixelMetric(QStyle::PM_IndicatorWidth, nullptr, opcao.widget);
            caixa.rect = QStyle::alignedRect(opcao.direction, Qt::AlignCenter, QSize(lado, lado), opcao.rect);
            caixa.state.setFlag(QStyle::State_On, estado.toInt() == Qt::Checked);
            caixa.state.setFlag(QStyle::State_Off, estado.toInt() != Qt::Checked);
            opcao.widget->style()->drawPrimitive(QStyle::PE_IndicatorItemViewItemCheck, &caixa, p, opcao.widget);
        }

        bool editorEvent(QEvent* evento, QAbstractItemModel* modelo, const QStyleOptionViewItem& opcao,
                         const QModelIndex& indice) override {
            const QVariant estado = indice.data(Qt::CheckStateRole);
            if (!estado.isValid() || evento->type() != QEvent::MouseButtonRelease ||
                static_cast<QMouseEvent*>(evento)->button() != Qt::LeftButton) {
                return QStyledItemDelegate::editorEvent(evento, modelo, opcao, indice);
            }
            return modelo->setData(indice, estado.toInt() == Qt::Checked ? Qt::Unchecked : Qt::Checked, Qt::CheckStateRole);
        }

    protected:
        void initStyleOption(QStyleOptionViewItem* opcao, const QModelIndex& indice) const override {
            QStyledItemDelegate::initStyleOption(opcao, indice);
            opcao->features.setFlag(QStyleOptionViewItem::HasCheckIndicator, false); // drawn by paint
        }
    };

} // namespace mdb2sql
