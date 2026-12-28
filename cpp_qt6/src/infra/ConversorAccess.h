// Microsoft Access (.accdb / .mdb) to temporary SQLite converter using mdbtools
// (mdb-schema + mdb-export -D/-T "%Y-%m-%d %H:%M:%S" -b hex), with cooperative cancellation.
#pragma once

#include "dominio/Tipos.h"

#include <QList>
#include <QString>
#include <QVariant>

#include <functional>

namespace mdb2sql {

    struct ColunaAccess {
        QString nome;
        QString tipoSqlite; // declared type: INTEGER, DOUBLE, DECIMAL(19,4), BOOLEAN, DATETIME, BLOB, TEXT...
    };

    struct TabelaAccess {
        QString nome;
        QList<ColunaAccess> colunas;
    };

    struct CampoCsvMdb {
        QString texto;
        bool entreAspas = false;
    };

    [[nodiscard]] bool ehArquivoAccess(const QString& caminho);
    [[nodiscard]] QString mapearTipoAccessParaSqlite(const QString& tipoAccess);
    [[nodiscard]] QList<TabelaAccess> parsearSchemaAccess(const QString& textoSchema);

    // Parses an RFC 4180 / mdb-export CSV payload (handles multiline quoted Memo fields and
    // distinguishes unquoted empty NULL from quoted empty string "").
    [[nodiscard]] QList<QList<CampoCsvMdb>> parsearCsvMdb(const QByteArray& bytes);

    // Converts a parsed CSV cell into a typed QVariant according to the target SQLite column type.
    [[nodiscard]] QVariant converterCelulaMdb(const CampoCsvMdb& campo, const QString& tipoSqlite);

    // Finds a directory containing mdb-schema and mdb-export (empty string if unavailable).
    [[nodiscard]] QString localizarMdbtools(const QString& dirOpcional = {});

    // Generates a unique temporary SQLite path inside the user's temp directory.
    [[nodiscard]] QString criarCaminhoTemporarioSqlite();

    // Converts `caminhoAccess` into a fresh typed SQLite file at `destinoSqlite` in one transaction.
    [[nodiscard]] ResultadoConversaoAccess converterAccessParaSqlite(
        const QString& caminhoAccess, const QString& destinoSqlite, const QString& dirMdbtools,
        const std::function<bool()>& cancelado = {},
        const std::function<void(int, int, const QString&)>& progresso = {});

    // Tries Windows 64-bit Access ODBC first; falls back automatically to mdbtools when unavailable.
    [[nodiscard]] ResultadoConversaoAccess converterAccessComFallback(
        const QString& caminhoAccess, const QString& destinoSqlite,
        const QString& dirMdbtoolsOpcional = {}, const std::function<bool()>& cancelado = {},
        const std::function<void(int, int, const QString&)>& progresso = {});

} // namespace mdb2sql
