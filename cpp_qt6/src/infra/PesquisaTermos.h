// Advanced multi-term search across tables with Unicode accent folding and locale-independent numeric matching.
#pragma once

#include "dominio/Tipos.h"
#include "infra/CatalogoSqlite.h"

#include <QList>
#include <QSet>
#include <QString>

#include <functional>

namespace mdb2sql {

    // Unicode accent folding + lowercasing (e.g. "Tensão" -> "tensao").
    [[nodiscard]] QString normalizarTexto(const QString& texto);

    // Locale-independent numeric parser returning canonical double readings (e.g. "1.234,5" -> 1234.5).
    [[nodiscard]] QList<double> interpretarNumero(const QString& texto);

    // Parses pasted multi-line terms, deduplicating by accent/case-folded key in pasted order.
    [[nodiscard]] ListaTermosParseada parsearListaTermos(const QString& texto,
                                                         const OpcoesTermos& opcoes = {});

    // Runs stacked multi-step term search (step k filters rows surviving steps 0..k-1).
    [[nodiscard]] ResultadoPesquisaTermos pesquisarEtapasTermos(
        CatalogoSqlite& catalogo, const QList<EtapaPesquisaTermos>& etapas,
        const QString& tabelaRestrita = {}, const std::function<bool()>& cancelado = {});

    // Runs single-step term search across all tables (or one restricted table).
    [[nodiscard]] ResultadoPesquisaTermos pesquisarTermos(
        CatalogoSqlite& catalogo, const QString& textoTermos, const OpcoesTermos& opcoes,
        const QString& tabelaRestrita = {}, const std::function<bool()>& cancelado = {});

    // Returns a copy of pagina keeping only rows whose row key belongs to marcas.
    [[nodiscard]] PaginaDados filtrarPaginaMarcada(const PaginaDados& pagina,
                                                   const QSet<qint64>& marcas);

} // namespace mdb2sql
