// Pure domain formatting and SQL identifier quoting helpers (Qt6::Core only).
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVariant>

namespace mdb2sql {

    // True when a declared column type represents numeric values (token-based; excludes POINT/INTERVAL).
    [[nodiscard]] bool ehTipoNumerico(const QString& tipoDeclarado);

    // Decimals of a declared DECIMAL(p,s) or NUMERIC(p,s); -1 in the other types.
    [[nodiscard]] int casasDecimais(const QString& tipoDeclarado);

    // The shortest number that is the same Single: 0.1F -> 0.1 (not 0.10000000149011612), 1.2345678F -> 1.2345678.
    [[nodiscard]] double doubleDoSingle(float valor);

    // Formats a non-null, non-BLOB scalar QVariant (compact formatting for integer-valued floats).
    [[nodiscard]] QString formatarEscalar(const QVariant& valor);

    // A BLOB as text (grid, copy, CSV and Excel): readable text as it is, anything else in hexadecimal, as in the other versions.
    [[nodiscard]] QString textoDeBytes(const QByteArray& bytes);

    // Compatibility alias kept for callers/tests referencing the SQLite-era name.
    [[nodiscard]] inline QString formatarEscalarSqlite(const QVariant& valor) {
        return formatarEscalar(valor);
    }

    // Unicode accent folding + lowercasing ("Tensão" -> "tensao"): the comparison of every search.
    [[nodiscard]] QString normalizarTexto(const QString& texto);

    // 1.234.567 in Portuguese and Spanish, 1,234,567 in English.
    [[nodiscard]] QString formatarNumeroMilhar(qint64 valor);

    // Quotes a SQL identifier with double quotes, doubling any internal double quote.
    [[nodiscard]] QString citarIdentificadorSql(const QString& identificador);

    // SELECT a.*, b.* repeats names, and neither a table nor the Columns box can: id, id_2, id_3 (as in the other versions).
    [[nodiscard]] QStringList nomesUnicosColunas(const QStringList& nomes);

} // namespace mdb2sql
