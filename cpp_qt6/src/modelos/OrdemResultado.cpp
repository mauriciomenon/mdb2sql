#include "modelos/OrdemResultado.h"

#include "dominio/DecimalExato.h"
#include "modelos/ModeloPaginaTabela.h"

#include <QLocale>

#include <cmath>

namespace mdb2sql {

    namespace {

        // The values of a numeric column in the order of DuckDB; what is not a number (SQLite takes any text) comes after them.
        enum class Classe { MenosInfinito, Numero, Infinito, NaoNumero, Texto };

        struct Chave {
            Classe classe = Classe::Texto;
            DecimalNormalizado decimal;
        };

        [[nodiscard]] Chave chaveDe(const QVariant& valor) {
            Chave chave;
            if (valor.typeId() == QMetaType::QByteArray) {
                return chave; // a BLOB is not a number, whatever its bytes
            }
            const bool real = valor.typeId() == QMetaType::Double || valor.typeId() == QMetaType::Float;
            const double numero = real ? valor.toDouble() : 0.0;
            if (!std::isfinite(numero)) {
                chave.classe = std::isnan(numero) ? Classe::NaoNumero : numero < 0 ? Classe::MenosInfinito : Classe::Infinito;
                return chave;
            }
            // 1e+20 with all its digits, to compare with an integer or a decimal of the same column
            if (decomporDecimalExato(real ? QString::number(numero, 'f', QLocale::FloatingPointShortest) : valor.toString(), chave.decimal)) {
                chave.classe = Classe::Numero;
            }
            return chave;
        }

    } // namespace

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
            if (colNum) {
                const Chave a = chaveDe(va);
                const Chave b = chaveDe(vb);
                if (a.classe != b.classe) {
                    return a.classe < b.classe;
                }
                if (a.classe != Classe::Texto) {
                    return a.classe == Classe::Numero && compararDecimalExato(a.decimal, b.decimal) < 0;
                }
            }
        }
        return QSortFilterProxyModel::lessThan(esq, dir);
    }

} // namespace mdb2sql
