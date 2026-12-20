// Advanced multi-term search across tables with Unicode accent folding and locale-independent numeric matching.
#pragma once

#include "infra/CatalogoSqlite.h"

#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>

#include <functional>

namespace mdb2sql {

    struct OpcoesTermos {
        bool ignorarVazias = true;
        bool ignorarTraco = true;
        bool contem = false;
        int limiteLinhasPorTabela = 5000;
    };

    struct ListaTermosParseada {
        QStringList termosOriginais;
        QStringList chavesNormalizadas;
        int repetidos = 0;
    };

    struct ResultadoTabelaTermos {
        QString tabela;
        qint64 linhasEncontradas = 0;
        PaginaDados pagina;
        bool truncado = false;
    };

    struct ResultadoPesquisaTermos {
        QStringList termosBuscados;
        QStringList naoEncontrados;
        QList<ResultadoTabelaTermos> tabelas;
        QStringList avisos;
        int repetidos = 0;
        bool cancelado = false;
    };

    // Unicode accent folding + lowercasing (e.g. "Tensão" -> "tensao").
    [[nodiscard]] QString normalizarTexto(const QString& texto);

    // Locale-independent numeric parser returning canonical double readings (e.g. "1.234,5" -> 1234.5).
    [[nodiscard]] QList<double> interpretarNumero(const QString& texto);

    // Parses pasted multi-line terms, deduplicating by accent/case-folded key in pasted order.
    [[nodiscard]] ListaTermosParseada parsearListaTermos(const QString& texto,
                                                         const OpcoesTermos& opcoes = {});

    // Runs term search across all tables (or one restricted table), isolating broken views as warnings.
    [[nodiscard]] ResultadoPesquisaTermos pesquisarTermos(
        CatalogoSqlite& catalogo, const QString& textoTermos, const OpcoesTermos& opcoes,
        const QString& tabelaRestrita = {}, const std::function<bool()>& cancelado = {});

} // namespace mdb2sql

Q_DECLARE_METATYPE(mdb2sql::OpcoesTermos)
Q_DECLARE_METATYPE(mdb2sql::ResultadoTabelaTermos)
Q_DECLARE_METATYPE(mdb2sql::ResultadoPesquisaTermos)
