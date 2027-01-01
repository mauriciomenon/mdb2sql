// The seven read-only queries of the "Templates..." button, made with the open table and its first column.
#pragma once

#include "dominio/ValidadorSql.h"

#include <QList>
#include <QString>

namespace mdb2sql {

    struct ModeloSql {
        const char* rotulo; // key of the text in the menu
        QString sql;
    };

    // Without a table or a column, the word of the language goes in its place.
    [[nodiscard]] QList<ModeloSql> modelosSql(const QString& tabela, const QString& coluna, DialetoSql dialeto);

} // namespace mdb2sql
