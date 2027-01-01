// The identity of a row, for the marks of the Data tab: the row number of the engine or, in a view and in a table without
// it, a number made from the whole row (equal rows are marked together). Shared by the SQLite and DuckDB catalogs; the
// Advanced Search uses it for the views.
#pragma once

#include "dominio/Interfaces.h"

#include <QSet>
#include <QString>
#include <QVariantList>

#include <memory>
#include <optional>

namespace mdb2sql {

    [[nodiscard]] qint64 chavePorConteudo(const QVariantList& linha);

    // Fills chavesLinhas. With `numeroNaUltima`, the last column of the page is the row number and leaves the page.
    void preencherChaves(PaginaDados& pagina, bool numeroNaUltima);

    // The marked rows first, then the ones of the query that are not marked.
    void porMarcadasNoTopo(PaginaDados& pagina, const PaginaDados& marcadas);

    // Rows found by their content, in the order of the table: reads all of it, equal rows have the same key.
    [[nodiscard]] std::optional<PaginaDados> marcadasPorConteudo(IMotorBanco& motor, const QString& tabela,
                                                                 const QSet<qint64>& chaves, QString& erro);

    [[nodiscard]] QString listaDeChaves(const QSet<qint64>& chaves); // "1, 5, 9", for an IN

    // A cursor that owns its page.
    [[nodiscard]] std::unique_ptr<ICursorDados> cursorDaPagina(PaginaDados pagina);

} // namespace mdb2sql
