#include "modelos/OrdemResultado.h"

#include "dominio/DecimalExato.h"
#include "modelos/ModeloPaginaTabela.h"

namespace mdb2sql {

    void OrdemResultado::sort(int column, Qt::SortOrder order) {
        if (const auto* modelo = qobject_cast<const ModeloPaginaTabela*>(sourceModel());
            modelo && modelo->colunaMarcaHabilitada() && column == 0) {
            return;
        }
        QSortFilterProxyModel::sort(column, order);
    }

    bool OrdemResultado::lessThan(const QModelIndex& esq, const QModelIndex& dir) const {
        const QVariant va = sourceModel()->data(esq, ModeloPaginaTabela::ValorBrutoRole);
        const QVariant vb = sourceModel()->data(dir, ModeloPaginaTabela::ValorBrutoRole);
        const bool aNulo = !va.isValid() || va.isNull();
        const bool bNulo = !vb.isValid() || vb.isNull();
        if (aNulo || bNulo) {
            // Keep NULL values last in both ascending and descending sort (matches Data tab SQL).
            return (sortOrder() == Qt::AscendingOrder) ? (!aNulo && bNulo)
                                                       : (aNulo && !bNulo);
        }
        if (const auto* modelo = qobject_cast<const ModeloPaginaTabela*>(sourceModel())) {
            const int colDados =
                modelo->colunaMarcaHabilitada() ? (esq.column() - 1) : esq.column();
            const auto& nums = modelo->pagina().ehNumerica;
            const bool colNum =
                colDados >= 0 && colDados < static_cast<int>(nums.size()) &&
                nums.at(colDados);
            if (colNum && va.typeId() == QMetaType::Double && vb.typeId() == QMetaType::Double) {
                return va.toDouble() < vb.toDouble(); // 1e+20 has no digits to compare
            }
            if (colNum) {
                DecimalNormalizado da;
                DecimalNormalizado db;
                const bool aNum = decomporDecimalExato(va.toString(), da);
                const bool bNum = decomporDecimalExato(vb.toString(), db);
                if (aNum != bNum) {
                    return aNum; // Strict weak order: all numeric values before non-numeric text
                }
                if (aNum) {
                    return compararDecimalExato(da, db) < 0;
                }
            }
        }
        return QSortFilterProxyModel::lessThan(esq, dir);
    }

} // namespace mdb2sql
