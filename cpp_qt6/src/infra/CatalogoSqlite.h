// Read-only SQLite catalog: tables, views, row counts and the first rows of one table.
#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <optional>

namespace mdb2sql {

    struct EntradaCatalogo {
        QString nome;
        bool visao = false;
        qint64 linhas = 0;
    };

    struct PaginaDados {
        QStringList colunas;
        QList<QVariantList> linhas;
    };

    class CatalogoSqlite {
    public:
        CatalogoSqlite();
        ~CatalogoSqlite();
        CatalogoSqlite(const CatalogoSqlite&) = delete;
        CatalogoSqlite& operator=(const CatalogoSqlite&) = delete;

        // Opens read-only. On failure returns false and erro() says why.
        bool abrir(const QString& caminho);
        void fechar();
        bool aberto() const;
        const QString& erro() const;

        // Tables and views in file order (sqlite_* internals left out), with their row counts.
        std::optional<QList<EntradaCatalogo>> entradas();
        // First `limite` rows of `nome` (a name listed by entradas()).
        std::optional<PaginaDados> primeirasLinhas(const QString& nome, int limite);

    private:
        QString conexao_;
        QString erro_;
    };

} // namespace mdb2sql
