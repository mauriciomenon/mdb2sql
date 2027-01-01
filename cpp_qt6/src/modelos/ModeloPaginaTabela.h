// Virtualized read-only table model backed by a single PaginaDados page buffer.
// Reused across Data, Schema and SQL tabs; lives in mdb2sql_modelos (Qt6::Core only).
#pragma once

#include "dominio/Tipos.h"

#include <QAbstractTableModel>
#include <QSet>

namespace mdb2sql {

    class ModeloPaginaTabela : public QAbstractTableModel {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(ModeloPaginaTabela)

    public:
        enum Papel {
            ValorBrutoRole = Qt::UserRole + 1,
            EhNuloRole = Qt::UserRole + 2,
            ChaveLinhaRole = Qt::UserRole + 3,
        };

        explicit ModeloPaginaTabela(QObject* pai = nullptr);

        void definirColunaMarcaHabilitada(bool habilitada);
        [[nodiscard]] bool colunaMarcaHabilitada() const;

        void definirMarcas(QSet<qint64> marcas);
        [[nodiscard]] const QSet<qint64>& marcas() const;
        [[nodiscard]] qint64 chaveLinha(int linha) const;
        bool alternarMarcaLinha(int linha);

        void definirPagina(PaginaDados pagina);
        void limpar();
        void definirTextoNulo(const QString& texto); // what a NULL cell shows; empty by default

        [[nodiscard]] const PaginaDados& pagina() const;
        [[nodiscard]] QString textoCelulaBruto(int linha, int colunaDados) const;
        [[nodiscard]] QString cabecalhoComoTsv() const;
        [[nodiscard]] QString linhaComoTsv(int linha) const;
        [[nodiscard]] QString paginaComoTsv(bool incluirCabecalho = true) const;

        [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
        [[nodiscard]] int columnCount(const QModelIndex& parent = QModelIndex()) const override;
        [[nodiscard]] Qt::ItemFlags flags(const QModelIndex& index) const override;
        [[nodiscard]] QVariant data(const QModelIndex& index,
                                    int role = Qt::DisplayRole) const override;
        bool setData(const QModelIndex& index, const QVariant& value,
                     int role = Qt::EditRole) override;
        [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation,
                                          int role = Qt::DisplayRole) const override;

    signals:
        void marcasAlteradas();

    private:
        PaginaDados pagina_;
        QSet<qint64> marcas_;
        QString textoNulo_;
        bool colunaMarcaHabilitada_ = false;
    };

} // namespace mdb2sql
