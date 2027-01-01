// Shared SQL clause builders, file-header format detection, and one-line error summary.
#pragma once

#include "dominio/Tipos.h"

#include <QList>
#include <QString>
#include <QVariantList>

class QSqlError;

namespace mdb2sql {

    enum class FormatoArquivoBanco {
        Sqlite,
        DuckDb,
        Access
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

    // SQL of the exact text of a DECIMAL(p,s) cell of SQLite: every declared decimal, and more when the value has more.
    [[nodiscard]] QString textoDecimalSqlite(const QString& colunaCitada, int casas);

    // The tables in alphabetical order whatever the case: the one of the list on the left and of the sheets of an export.
    void ordenarPorNome(QList<EntradaCatalogo>& entradas);

    // Inspects file magic bytes ("SQLite format 3\0", offset-8 "DUCK") and, without them, the extension.
    [[nodiscard]] FormatoArquivoBanco detectarFormatoArquivoBanco(const QString& caminho);

    // Strips DuckDB "<Kind> Error: " prefix and "LINE 1: ..." pointer for status bar parity.
    [[nodiscard]] QString resumirErroMotor(const QString& mensagem);

    // What SQLite said, without the "Unable to execute statement" the Qt driver adds to it.
    [[nodiscard]] QString textoDoErro(const QSqlError& erro);

} // namespace mdb2sql
