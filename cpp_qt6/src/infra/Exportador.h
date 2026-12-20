// Atomic streaming CSV exporter and safe SQLite file copy helper using QSaveFile.
#pragma once

#include "infra/CatalogoSqlite.h"

#include <QChar>
#include <QString>

namespace mdb2sql {

    // Canonical path comparison (case-insensitive on Windows) to prevent overwriting an open database.
    [[nodiscard]] bool mesmoCaminho(const QString& a, const QString& b);

    // Streams all filtered/sorted rows of a table query to CSV using QSaveFile (atomic commit).
    [[nodiscard]] bool exportarConsultaCsv(CatalogoSqlite& catalogo, const ConsultaPagina& req,
                                           const QString& destino, QChar separador = QLatin1Char(','),
                                           bool comBom = true, QString* erro = nullptr);

    // Streams all rows of a validated read-only SQL query to CSV using QSaveFile (atomic commit).
    [[nodiscard]] bool exportarSqlCsv(CatalogoSqlite& catalogo, const QString& sql,
                                      const QString& destino, QChar separador = QLatin1Char(','),
                                      bool comBom = true, QString* erro = nullptr);

    // Exports an already materialized PaginaDados (e.g., Advanced Search result) to CSV atomically.
    [[nodiscard]] bool exportarPaginaCsv(const PaginaDados& pagina, const QString& destino,
                                         QChar separador = QLatin1Char(','), bool comBom = true,
                                         QString* erro = nullptr);

    // Copies a SQLite file atomically via QSaveFile, refusing to overwrite the source file itself.
    [[nodiscard]] bool salvarCopiaSqlite(const QString& origem, const QString& destino,
                                         QString* erro = nullptr);

} // namespace mdb2sql
