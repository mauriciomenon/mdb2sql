// What the program decides from the name of a file, without opening it.
#pragma once

#include <QString>
#include <QStringList>

#include <optional>

namespace mdb2sql {

    enum class FormatoArquivo {
        Csv,
        Excel,
        DuckDb,
        Sqlite
    };

    // The format an extension names ("ddb" too); none for an extension of no format.
    [[nodiscard]] std::optional<FormatoArquivo> formatoDaExtensao(const QString& extensao);

    // The format a file is read and written in: with an extension of no format, SQLite.
    [[nodiscard]] FormatoArquivo formatoDoArquivo(const QString& caminho);

    // The same file, also with another spelling of the path (no case on Windows): never write over the open one.
    [[nodiscard]] bool mesmoCaminho(const QString& a, const QString& b);

    // "<name>.csv" for each table: valid on Windows (CON, LPT1) and unique without the case, "x (2).csv".
    [[nodiscard]] QStringList nomesArquivosCsv(const QStringList& tabelas);

    [[nodiscard]] bool ehArquivoAccess(const QString& caminho);

} // namespace mdb2sql
