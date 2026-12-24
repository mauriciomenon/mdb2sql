// Read-only SQLite engine: catalog listing, isolated row counting, schema, paginated queries,
// value filters, sorting and read-only SQL execution.
#pragma once

#include "dominio/Formatacao.h"
#include "dominio/Tipos.h"
#include "dominio/ValidadorSql.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

class QSqlQuery;

namespace mdb2sql {

    class CatalogoSqlite {
    public:
        CatalogoSqlite();
        ~CatalogoSqlite();
        CatalogoSqlite(const CatalogoSqlite&) = delete;
        CatalogoSqlite& operator=(const CatalogoSqlite&) = delete;

        // Opens an existing SQLite file read-only with PRAGMA query_only = ON and header validation.
        [[nodiscard]] bool abrir(const QString& caminho);
        void fechar();
        [[nodiscard]] bool aberto() const;
        [[nodiscard]] const QString& caminho() const;
        [[nodiscard]] const QString& erro() const;

        // Lists tables and views in file order immediately (without blocking on COUNT(*)).
        [[nodiscard]] std::optional<QList<EntradaCatalogo>> listarEntradas();

        // Counts rows of a single table or view. Broken views fail in isolation.
        [[nodiscard]] ResultadoContagem contarTabela(const QString& nome);

        // Returns column metadata via pragma_table_info(?).
        [[nodiscard]] std::optional<QList<ColunaEsquema>> esquemaTabela(const QString& nome);

        // Fetches a page with optional filters, multi-word search and deterministic sorting.
        [[nodiscard]] std::optional<PaginaDados> paginaTabela(const ConsultaPagina& consulta);

        // Runs a validated read-only SQL statement without subquery wrapping (supports SELECT/WITH/PRAGMA/EXPLAIN).
        [[nodiscard]] std::optional<PaginaDados>
        executarSqlSomenteLeitura(const QString& sql, int limite = kLimiteLinhasPadrao);

        // Builds and executes a forward-only streaming query for table export (no LIMIT/OFFSET).
        [[nodiscard]] bool abrirConsultaStreaming(const ConsultaPagina& consulta,
                                                  QSqlQuery& outQuery, QStringList* colunasOut);

        // Executes a validated read-only SQL statement in forward-only streaming mode for export.
        [[nodiscard]] bool abrirSqlStreaming(const QString& sql, QSqlQuery& outQuery,
                                             QStringList* colunasOut);

        // Reads all rows of a table in forward-only mode (for term search); returns false on error.
        [[nodiscard]] bool abrirVarreduraTabela(const QString& tabela, QSqlQuery& outQuery,
                                                QList<ColunaEsquema>* esquemaOut);

    private:
        QString conexao_;
        QString caminho_;
        QString erro_;
    };

} // namespace mdb2sql
