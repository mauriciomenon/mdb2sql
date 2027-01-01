// The order of a result grid by a click on a title: numbers as numbers, NULL always last, the column of the marks never.
#pragma once

#include <QSortFilterProxyModel>

namespace mdb2sql {

    class OrdemResultado final : public QSortFilterProxyModel {
    public:
        explicit OrdemResultado(QObject* pai = nullptr) : QSortFilterProxyModel(pai) {}

        void sort(int column, Qt::SortOrder order = Qt::AscendingOrder) override;

    protected:
        [[nodiscard]] bool lessThan(const QModelIndex& esq, const QModelIndex& dir) const override;
    };

} // namespace mdb2sql
