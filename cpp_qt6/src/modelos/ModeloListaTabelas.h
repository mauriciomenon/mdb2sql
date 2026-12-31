// Incremental table/view catalog model with non-resetting row count updates and multi-word filter helper.
#pragma once

#include "dominio/Tipos.h"

#include <QAbstractTableModel>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QSortFilterProxyModel>

namespace mdb2sql {

    // Builds a case-insensitive multi-word regex (all words in any order, regex metacharacters escaped)
    // for use with QSortFilterProxyModel::setFilterRegularExpression without subclassing.
    [[nodiscard]] QRegularExpression filtroMultiPalavraRegex(const QString& texto);

    class ModeloListaTabelas : public QAbstractTableModel {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(ModeloListaTabelas)

    public:
        enum Coluna {
            ColunaNome = 0,
            ColunaLinhas = 1,
            TotalColunas = 2
        };

        enum Papel {
            NomeTabelaRole = Qt::UserRole + 1,
            OrdenacaoRole = Qt::UserRole + 2,
            EstadoContagemRole = Qt::UserRole + 3,
            EhVisaoRole = Qt::UserRole + 4,
            FiltroRole = Qt::UserRole + 5, // name without case and accents
            FavoritaRole = Qt::UserRole + 6,
        };

        explicit ModeloListaTabelas(QObject* pai = nullptr);

        void definirEntradas(QList<EntradaCatalogo> entradas);
        void limpar();

        // Updates a single table's count in place (emits dataChanged only; preserves selection).
        bool atualizarContagem(const QString& nome, bool ok, qint64 linhas, const QString& erro);

        void alternarFavorita(const QString& nome);
        [[nodiscard]] bool ehFavorita(const QString& nome) const { return favoritas_.contains(nome); }

        [[nodiscard]] const QList<EntradaCatalogo>& entradas() const;
        [[nodiscard]] QStringList nomes() const;
        [[nodiscard]] const EntradaCatalogo* entradaPorNome(const QString& nome) const;

        [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
        [[nodiscard]] int columnCount(const QModelIndex& parent = QModelIndex()) const override;
        [[nodiscard]] QVariant data(const QModelIndex& index,
                                    int role = Qt::DisplayRole) const override;
        [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation,
                                          int role = Qt::DisplayRole) const override;

    private:
        QList<EntradaCatalogo> entradas_;
        QHash<QString, int> indicePorNome_;
        QSet<QString> favoritas_;
    };

    // The order of the list: the favorite tables always first, in both directions.
    class OrdemDasTabelas final : public QSortFilterProxyModel {
    public:
        using QSortFilterProxyModel::QSortFilterProxyModel;

    protected:
        [[nodiscard]] bool lessThan(const QModelIndex& a, const QModelIndex& b) const override;
    };

} // namespace mdb2sql
