// Lexical read-only SQL statement validator (dialect-aware: SQLite / DuckDB, Qt6::Core only).
#pragma once

#include <QString>

namespace mdb2sql {

    enum class DialetoSql {
        Sqlite,
        DuckDb
    };

    // Validates that a SQL statement is strictly read-only (SELECT, WITH without write verbs,
    // EXPLAIN [QUERY PLAN] over a read-only statement, or whitelisted read-only PRAGMA).
    [[nodiscard]] bool ehConsultaSomenteLeitura(const QString& sql, QString* motivo = nullptr,
                                                DialetoSql dialeto = DialetoSql::Sqlite);

} // namespace mdb2sql
