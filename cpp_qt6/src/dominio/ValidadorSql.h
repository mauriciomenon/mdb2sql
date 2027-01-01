// Lexical read-only SQL statement validator (dialect-aware: SQLite / DuckDB, Qt6::Core only).
#pragma once

#include <QString>
#include <QStringList>

namespace mdb2sql {

    enum class DialetoSql {
        Sqlite,
        DuckDb
    };

    // Validates that a SQL statement is strictly read-only (SELECT, WITH without write verbs,
    // EXPLAIN [QUERY PLAN] over a read-only statement, or whitelisted read-only PRAGMA; in DuckDB also the other
    // ways it has to start a query: FROM, VALUES, TABLE, SUMMARIZE, PIVOT, SHOW, DESCRIBE and a parenthesis).
    [[nodiscard]] bool ehConsultaSomenteLeitura(const QString& sql, QString* motivo = nullptr,
                                                DialetoSql dialeto = DialetoSql::Sqlite);

    // The statements of a text, without the ";" between them (one inside a text, a name or a comment does not split).
    // A text that is not closed comes back whole.
    [[nodiscard]] QStringList separarInstrucoes(const QString& sql, DialetoSql dialeto = DialetoSql::Sqlite);

} // namespace mdb2sql
