// Windows Microsoft Access ODBC reader (odbc32.dll, zero external runtime dependencies).
// Used first by converterAccessComFallback; falls back automatically to mdbtools when ACE 64-bit ODBC is absent.
#pragma once

#include "dominio/Tipos.h"

#include <QString>

#include <functional>

namespace mdb2sql {

    // True on Windows when the 64-bit "Microsoft Access Driver (*.mdb, *.accdb)" is registered in ODBCINST.INI.
    [[nodiscard]] bool driverOdbcAccessInstalado();

    // Builds an escaped read-only ODBC connection string for an Access database path.
    [[nodiscard]] QString montarConexaoOdbcAccess(const QString& caminhoAccess);

    // Converts an Access database into a typed SQLite file via Windows ODBC (non-Windows returns not-ok).
    [[nodiscard]] ResultadoConversaoAccess converterAccessViaOdbc(
        const QString& caminhoAccess, const QString& destinoSqlite,
        const std::function<bool()>& cancelado = {},
        const std::function<void(int, int, const QString&)>& progresso = {});

} // namespace mdb2sql
