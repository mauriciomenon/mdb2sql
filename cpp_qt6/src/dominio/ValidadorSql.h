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
    // EXPLAIN [QUERY PLAN] over a read-only statement, or whitelisted read-only PRAGMA).
    [[nodiscard]] bool ehConsultaSomenteLeitura(const QString& sql, QString* motivo = nullptr,
                                                DialetoSql dialeto = DialetoSql::Sqlite);

    // The statements of a text, without the ";" between them (one inside a text, a name or a comment does not split).
    // A text that is not closed comes back whole.
    [[nodiscard]] QStringList separarInstrucoes(const QString& sql);

} // namespace mdb2sql
