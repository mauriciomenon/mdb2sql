// Atomic streaming exporters: CSV, XLSX (pure OOXML), DuckDB (C API appender), SQLite, and CSV folder.
#pragma once

#include "dominio/Interfaces.h"

#include <QChar>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

#include <functional>

namespace mdb2sql {

    class CatalogoSqlite;

    using CallbackProgressoExportacao =
        std::function<void(int atual, int total, const QString& item)>;

    // Canonical path comparison (case-insensitive on Windows) to prevent overwriting an open database.
    [[nodiscard]] bool mesmoCaminho(const QString& a, const QString& b);

    // Atomic temp staging file creation and replace-on-commit rename (preserves destination on error).
    [[nodiscard]] QString criarArquivoStaging(const QString& destino, const QString& prefixo,
                                              int* seqOut = nullptr, QString* erro = nullptr);
    [[nodiscard]] bool moverStagingAtomico(const QString& staging, const QString& destino,
                                           QString* erro = nullptr);

    // Safe, case-insensitively unique "<name>.csv" filenames (handles Windows CON/PRN/COM1..9/LPT1..9 and ~2).
    [[nodiscard]] QStringList nomesArquivosCsv(const QStringList& tabelas);

    // Engine-neutral streaming CSV export.
    [[nodiscard]] bool exportarCursorCsv(ICursorDados& cursor, const QString& destino,
                                         QChar separador = QLatin1Char(','), bool comBom = true,
                                         const TokenCancelamento& token = {},
                                         QString* erro = nullptr);

    // Legacy SQLite-direct CSV helpers preserved for Slice 1/2 callers and tests.
    [[nodiscard]] bool exportarConsultaCsv(CatalogoSqlite& catalogo, const ConsultaPagina& req,
                                           const QString& destino,
                                           QChar separador = QLatin1Char(','), bool comBom = true,
                                           QString* erro = nullptr);
    [[nodiscard]] bool exportarSqlCsv(CatalogoSqlite& catalogo, const QString& sql,
                                      const QString& destino, QChar separador = QLatin1Char(','),
                                      bool comBom = true, QString* erro = nullptr);
    [[nodiscard]] bool exportarPaginaCsv(const PaginaDados& pagina, const QString& destino,
                                         QChar separador = QLatin1Char(','), bool comBom = true,
                                         QString* erro = nullptr);

    // Streaming OOXML (.xlsx) exports.
    [[nodiscard]] bool exportarCursorXlsx(const QString& nomeBaseAba, ICursorDados& cursor,
                                          const QString& destino,
                                          const TokenCancelamento& token = {},
                                          QString* erro = nullptr);
    [[nodiscard]] bool exportarPaginaXlsx(const QString& nomeBaseAba, const PaginaDados& pagina,
                                          const QString& destino,
                                          const TokenCancelamento& token = {},
                                          QString* erro = nullptr);
    [[nodiscard]] bool exportarPaginasXlsx(const QList<QPair<QString, PaginaDados>>& abas,
                                           const QString& destino,
                                           const TokenCancelamento& token = {},
                                           QString* erro = nullptr);
    // The file by its extension, or one CSV per page when `destino` is a folder.
    [[nodiscard]] bool exportarPaginasFormato(const QList<QPair<QString, PaginaDados>>& abas,
                                              const QString& destino,
                                              const TokenCancelamento& token = {},
                                              QString* erro = nullptr);

    // Streaming DuckDB (.duckdb) single-table exports via DuckDbApi appender + atomic staging.
    [[nodiscard]] bool exportarCursorDuckDb(const QString& nomeTabela, ICursorDados& cursor,
                                            const QString& destino,
                                            const TokenCancelamento& token = {},
                                            QString* erro = nullptr);
    [[nodiscard]] bool exportarPaginaDuckDb(const QString& nomeTabela, const PaginaDados& pagina,
                                            const QString& destino,
                                            const TokenCancelamento& token = {},
                                            QString* erro = nullptr);

    // Dispatches single-result export by destination extension (.csv, .xlsx, .duckdb, .sqlite/.db).
    [[nodiscard]] bool exportarCursorFormato(const QString& nomeBase, ICursorDados& cursor,
                                             const QString& destino,
                                             QChar separadorCsv = QLatin1Char(','),
                                             bool comBomCsv = true,
                                             const TokenCancelamento& token = {},
                                             QString* erro = nullptr);
    [[nodiscard]] bool exportarPaginaFormato(const QString& nomeBase, const PaginaDados& pagina,
                                             const QString& destino,
                                             QChar separadorCsv = QLatin1Char(','),
                                             bool comBomCsv = true,
                                             const TokenCancelamento& token = {},
                                             QString* erro = nullptr);

    // Whole-database exports across any IMotorBanco (SQLite or DuckDB).
    [[nodiscard]] bool exportarBancoXlsx(IMotorBanco& motor, const QString& destino,
                                         const TokenCancelamento& token = {},
                                         const CallbackProgressoExportacao& progresso = {},
                                         QString* erro = nullptr);
    [[nodiscard]] bool exportarBancoDuckDb(IMotorBanco& motor, const QString& destino,
                                           const TokenCancelamento& token = {},
                                           const CallbackProgressoExportacao& progresso = {},
                                           QString* erro = nullptr);
    // Writes every table and view of any engine into a new SQLite file with declared types.
    [[nodiscard]] bool gravarBancoEmSqlite(IMotorBanco& motor, const QString& destino,
                                           const TokenCancelamento& token = {},
                                           const CallbackProgressoExportacao& progresso = {},
                                           QString* erro = nullptr);

    [[nodiscard]] bool exportarBancoSqlite(IMotorBanco& motor, const QString& destino,
                                           const TokenCancelamento& token = {},
                                           const CallbackProgressoExportacao& progresso = {},
                                           QString* erro = nullptr);
    [[nodiscard]] bool exportarBancoPastaCsv(IMotorBanco& motor, const QString& pastaDestino,
                                             QChar separador = QLatin1Char(','),
                                             bool comBom = true,
                                             const TokenCancelamento& token = {},
                                             const CallbackProgressoExportacao& progresso = {},
                                             QString* erro = nullptr);

    // The same writers for some tables only, or for some of their rows: the file by its extension (.xlsx, .duckdb, .sqlite),
    // or one CSV per table when `destino` is a folder.
    using AbrirTabela = std::function<std::unique_ptr<ICursorDados>(IMotorBanco& motor, const QString& tabela)>;
    [[nodiscard]] bool exportarConjunto(IMotorBanco& motor, const QStringList& tabelas, const AbrirTabela& abrir,
                                        const QString& destino, const TokenCancelamento& token = {},
                                        const CallbackProgressoExportacao& progresso = {}, QString* erro = nullptr);

    // Copies a SQLite file atomically via QSaveFile, refusing to overwrite the source file itself.
    [[nodiscard]] bool salvarCopiaSqlite(const QString& origem, const QString& destino,
                                         QString* erro = nullptr);
    [[nodiscard]] bool salvarCopiaSqlite(const QString& origem, const QString& destino,
                                         const TokenCancelamento& token, QString* erro = nullptr);

} // namespace mdb2sql
