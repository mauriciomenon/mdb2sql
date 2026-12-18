// Virtualized read-only table model backed by a single PaginaDados page buffer.
// Reused across Data, Schema and SQL tabs; lives in mdb2sql_modelos (Qt6::Core only).
#pragma once

#include "infra/CatalogoSqlite.h"

#include <QAbstractTableModel>

namespace mdb2sql {

    class ModeloPaginaTabela : public QAbstractTableModel {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(ModeloPaginaTabela)

    public:
        enum Papel {
            ValorBrutoRole = Qt::UserRole + 1,
            EhNuloRole = Qt::UserRole + 2,
        };

        explicit ModeloPaginaTabela(QObject* pai = nullptr);

        void definirPagina(PaginaDados pagina);
        void limpar();

        [[nodiscard]] const PaginaDados& pagina() const;
        [[nodiscard]] QString textoCelulaBruto(int linha, int coluna) const;
        [[nodiscard]] QString linhaComoTsv(int linha) const;

        [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
        [[nodiscard]] int columnCount(const QModelIndex& parent = QModelIndex()) const override;
        [[nodiscard]] QVariant data(const QModelIndex& index,
                                    int role = Qt::DisplayRole) const override;
        [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation,
                                          int role = Qt::DisplayRole) const override;

    private:
        PaginaDados pagina_;
    };

} // namespace mdb2sql
