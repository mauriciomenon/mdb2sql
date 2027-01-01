#include "dominio/ModelosSql.h"

#include "dominio/Formatacao.h"
#include "dominio/Idioma.h"

namespace mdb2sql {

    QList<ModeloSql> modelosSql(const QString& tabela, const QString& coluna, DialetoSql dialeto) {
        const QString tab = citarIdentificadorSql(tabela.isEmpty() ? t("sql.tpl.word_table") : tabela);
        const QString col = citarIdentificadorSql(coluna.isEmpty() ? t("sql.tpl.word_column") : coluna);
        // A number has no upper case, so the column is read as text; the LIKE of SQLite already ignores the case.
        const QString parecido = dialeto == DialetoSql::DuckDb ? QStringLiteral("ILIKE") : QStringLiteral("LIKE");
        return {
            {"sql.tpl.preview", QStringLiteral("SELECT * FROM %1 LIMIT 100;").arg(tab)},
            {"sql.tpl.filter", QStringLiteral("SELECT * FROM %1 WHERE CAST(%2 AS VARCHAR) %3 '%%4%' LIMIT 100;")
                                   .arg(tab, col, parecido, t("sql.tpl.word_text"))},
            {"sql.tpl.sort", QStringLiteral("SELECT * FROM %1 ORDER BY %2 DESC NULLS LAST LIMIT 100;").arg(tab, col)},
            {"sql.tpl.count",
             QStringLiteral("SELECT %2, COUNT(*) AS total FROM %1 GROUP BY %2 ORDER BY total DESC LIMIT 100;").arg(tab, col)},
            {"sql.tpl.duplicates",
             QStringLiteral("SELECT %2, COUNT(*) AS total FROM %1 GROUP BY %2 HAVING COUNT(*) > 1 ORDER BY total DESC LIMIT 100;")
                 .arg(tab, col)},
            {"sql.tpl.distinct", QStringLiteral("SELECT DISTINCT %2 FROM %1 ORDER BY %2 LIMIT 100;").arg(tab, col)},
            {"sql.tpl.empty",
             QStringLiteral("SELECT COUNT(*) AS total, COUNT(*) FILTER (WHERE %2 IS NULL OR trim(CAST(%2 AS VARCHAR)) = '') AS %3 FROM %1;")
                 .arg(tab, col, citarIdentificadorSql(t("sql.tpl.word_empty")))},
        };
    }

} // namespace mdb2sql
