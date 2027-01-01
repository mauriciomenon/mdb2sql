// Streaming OOXML (.xlsx) workbook writer with zero external library dependencies.
// Uses Qt6::Core raw DEFLATE (qCompress stripped of zlib wrapper) + CRC-32 + QSaveFile atomic commit.
#pragma once

#include "dominio/Interfaces.h"
#include "dominio/Tipos.h"

#include <QByteArray>
#include <QSaveFile>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <cstdint>
#include <optional>

namespace mdb2sql {

    inline constexpr int kMaxLinhasDadosXlsx = 1048575; // 1,048,576 Excel rows minus header row
    inline constexpr int kMaxColunasXlsx = 16384;
    inline constexpr int kMaxUnidadesNomeAbaXlsx = 31;
    inline constexpr int kMaxUnidadesCelulaXlsx = 32767;
    inline constexpr int kMaxLarguraColunaXlsx = 80;

    struct SerialDataExcel {
        double serial = 0.0;
        bool temHora = false;
    };

    // Generates a valid, case-insensitively unique Excel sheet name (<= 31 UTF-16 code units).
    [[nodiscard]] QString nomeAbaXlsxUnico(const QString& tabela, int parte, QSet<QString>& usados);

    // Converts 0-based column index to Excel column letters (0 -> "A", 25 -> "Z", 26 -> "AA").
    [[nodiscard]] QByteArray letrasColunaExcel(int indiceZeroBased);

    struct FormatoColunaXlsx {
        bool numerica = false; // exact DECIMAL text becomes a number
        bool data = true;      // ISO text becomes a date: off in a column declared as text
    };

    // Appends one <c> cell. False: the text was cut at kMaxUnidadesCelulaXlsx, Excel's limit.
    bool anexarCelulaXlsx(QByteArray& xml, int colIdx, int row1Based, const QVariant& val,
                          FormatoColunaXlsx formato, int& larguraMaxCol);

    // Converts ISO "YYYY-MM-DD" or "YYYY-MM-DD HH:MM:SS[.fff]" >= 1900-03-01 to Excel serial.
    [[nodiscard]] std::optional<SerialDataExcel> converterDataSerialExcel(const QString& texto);

    // Multi-sheet streaming .xlsx writer (writes each sheet deflated straight to QSaveFile).
    class EscritorXlsx {
    public:
        EscritorXlsx();
        ~EscritorXlsx();
        EscritorXlsx(const EscritorXlsx&) = delete;
        EscritorXlsx& operator=(const EscritorXlsx&) = delete;

        [[nodiscard]] bool abrir(const QString& caminhoDestino, QString* erroOut = nullptr);

        // Exports an entire forward-only cursor as one or more sheets (auto-splitting at 1,048,575 data rows).
        [[nodiscard]] bool escreverCursor(const QString& nomeBaseAba, ICursorDados& cursor,
                                          const TokenCancelamento& token = {},
                                          QString* erroOut = nullptr);

        // Exports an already materialized PaginaDados as one or more sheets.
        [[nodiscard]] bool escreverPagina(const QString& nomeBaseAba, const PaginaDados& pagina,
                                          const TokenCancelamento& token = {},
                                          QString* erroOut = nullptr);

        // Writes workbook metadata, styles, central directory, and commits QSaveFile atomically.
        // Success with a text in erroOut is a notice for the user (cells cut at Excel's limit).
        [[nodiscard]] bool finalizar(const TokenCancelamento& token = {}, QString* erroOut = nullptr);

        void cancelar();

    private:
        struct EntradaZip {
            QByteArray nomeUtf8;
            uint64_t offsetLocal = 0;
            uint32_t crc32 = 0;
            uint32_t tamanhoComprimido = 0;
            uint32_t tamanhoOriginal = 0;
        };

        [[nodiscard]] bool gravarEntradaZip(const QByteArray& nomeInterno,
                                            const QByteArray& conteudoBruto, QString* erroOut);

        QSaveFile arquivo_;
        uint64_t posAtual_ = 0;
        QList<EntradaZip> entradasZip_;
        QStringList nomesAbas_;
        QSet<QString> abasUsadasLower_;
        qint64 celulasCortadas_ = 0;
        bool aberto_ = false;
        bool finalizado_ = false;
    };

} // namespace mdb2sql
