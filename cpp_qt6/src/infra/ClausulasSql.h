// Shared SQL clause builders, file-header format detection, and one-line error summary.
#pragma once

#include "dominio/Tipos.h"

#include <QList>
#include <QString>
#include <QVariantList>

namespace mdb2sql {

    enum class FormatoArquivoBanco {
        Sqlite,
        DuckDb,
        Access,
        Desconhecido
    };

    struct ClausulasTabela {
        QString whereSql;
        QString orderSql;
        QVariantList parametros;
    };

    [[nodiscard]] int limitarTamanhoPagina(int valor, int padrao);

    [[nodiscard]] QString escaparPadraoLike(const QString& termo);

    [[nodiscard]] bool montarClausulasTabela(const ConsultaPagina& req,
                                             const QList<ColunaEsquema>& esquema, bool dialetoDuckDb,
                                             ClausulasTabela& out, QString& erroOut);

    // Inspects file magic bytes ("SQLite format 3\0", offset-8 "DUCK") and extension (.mdb/.accdb/.duckdb/.sqlite).
    [[nodiscard]] FormatoArquivoBanco detectarFormatoArquivoBanco(const QString& caminho);

    // Strips DuckDB "<Kind> Error: " prefix and "LINE 1: ..." pointer for status bar parity.
    [[nodiscard]] QString resumirErroMotor(const QString& mensagem);

} // namespace mdb2sql
