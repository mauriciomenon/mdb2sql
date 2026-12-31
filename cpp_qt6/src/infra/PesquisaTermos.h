// Advanced multi-term search across tables with Unicode accent folding and locale-independent numeric matching.
#pragma once

#include "dominio/Formatacao.h"
#include "dominio/Interfaces.h"
#include "dominio/Tipos.h"

#include <QList>
#include <QSet>
#include <QString>

#include <functional>
#include <memory>

namespace mdb2sql {

    // Locale-independent numeric parser returning canonical double readings (e.g. "1.234,5" -> 1234.5).
    [[nodiscard]] QList<double> interpretarNumero(const QString& texto);

    // Parses pasted multi-line terms, deduplicating by accent/case-folded key in pasted order.
    [[nodiscard]] ListaTermosParseada parsearListaTermos(const QString& texto,
                                                         const OpcoesTermos& opcoes = {});

    // Runs stacked multi-step term search over any IMotorBanco (SQLite or DuckDB). `progresso`: before each table, its
    // number, how many there are and its name.
    [[nodiscard]] ResultadoPesquisaTermos pesquisarEtapasTermos(
        IMotorBanco& catalogo, const QList<EtapaPesquisaTermos>& etapas,
        const QString& tabelaRestrita = {}, const std::function<bool()>& cancelado = {},
        const std::function<void(int, int, const QString&)>& progresso = {});

    // Runs single-step term search across all tables (or one restricted table).
    [[nodiscard]] ResultadoPesquisaTermos pesquisarTermos(
        IMotorBanco& catalogo, const QString& textoTermos, const OpcoesTermos& opcoes,
        const QString& tabelaRestrita = {}, const std::function<bool()>& cancelado = {});

    // Streams every row of `tabela` that passes all the steps (no row limit), for the exports.
    // `motor` must outlive the cursor; nullptr = the table cannot be read (motor.erro()). A canceled `token` ends the cursor
    // with an error, also between two rows found.
    [[nodiscard]] std::unique_ptr<ICursorDados>
    abrirCursorTermos(IMotorBanco& motor, const QList<EtapaPesquisaTermos>& etapas,
                      const QString& tabela, const TokenCancelamento& token = {});

    // Returns a copy of pagina keeping only rows whose row key belongs to marcas.
    [[nodiscard]] PaginaDados filtrarPaginaMarcada(const PaginaDados& pagina,
                                                   const QSet<qint64>& marcas);

} // namespace mdb2sql
