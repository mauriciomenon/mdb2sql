// Tips show names, values and paths as they are stored: Qt alone reads "<b>x</b>" as HTML and hides the tags.
#pragma once

#include <QAbstractItemView>
#include <QHelpEvent>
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
    };

} // namespace mdb2sql
