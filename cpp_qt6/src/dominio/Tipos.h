// Core domain DTOs and shared constants (Qt6::Core only; zero SQL, zero Widgets).
#pragma once

#include <QList>
#include <QMetaType>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <array>
#include <limits>

namespace mdb2sql {


    inline constexpr int kLimiteLinhasPadrao = 1000;
    inline constexpr int kLimiteLinhasMinimo = 1;
    inline constexpr int kLimiteLinhasMaximo = 10000;
    inline constexpr int kLimitePaginaPadrao = 100;
    inline constexpr int kLimiteLinhasTermosPadrao = 5000;
    inline constexpr int kLinhasAjustadas = 0; // "Fit to window": the rows that fit in the grid, never sent to the database
    inline constexpr std::array<int, 5> kOpcoesTamanhoPagina = {50, 100, 500, 1000, kLinhasAjustadas};

    enum class EstadoContagem {
        Pendente,
        Pronta,
        Erro
    };

    // Integers beyond the 64 bits of SQLite: the save stops with them listed here, writes nothing and the window asks.
    struct InteiroLargo {
        QString tabela;
        QString coluna;
        qint64 quantos = 0;
        QString valor; // the farthest from the limit; a positive one wins
    };

    enum class EscolhaInteiro {
        Perguntar,
        MaiorValor, // the closest value SQLite holds
        Texto       // the whole column as exact text
    };

    struct InteirosLargos {
        EscolhaInteiro escolha = EscolhaInteiro::Perguntar;
        QList<InteiroLargo> colunas;
    };

    [[nodiscard]] inline qint64 limiteInt64(const QString& inteiro) {
        return inteiro.startsWith(QLatin1Char('-')) ? (std::numeric_limits<qint64>::min)()
                                                    : (std::numeric_limits<qint64>::max)();
    }

    struct EntradaCatalogo {
        QString nome;
        bool visao = false;
        qint64 linhas = 0;
        EstadoContagem estado = EstadoContagem::Pendente;
        QString erroContagem;
    };

    struct ColunaEsquema {
        QString nome;
        QString tipo;
        bool ehNumerica = false;
        bool naoNulo = false;
        int chavePrimaria = 0;
    };

    struct FiltroValor {
        QString coluna;
        QVariant valor;
        QString rotulo;
        bool ehNulo = false;
    };

    struct ConsultaPagina {
        QString tabela;
        int limite = kLimitePaginaPadrao;
        qint64 deslocamento = 0;
        QString busca;
        QString colunaOrdem;
        bool ordemDesc = false;
        QList<FiltroValor> filtros;
        QSet<qint64> marcadas;   // rows that stay on top of every page
        bool soMarcadas = false; // only them: no search, filter or page
    };

    struct PaginaDados {
        QString tabela;
        QStringList colunas;
        QList<bool> ehNumerica;
        QStringList tipos; // declared types, as ICursorDados::tiposDeclarados()
        QList<QVariantList> linhas;
        QList<qint64> chavesLinhas;
        qint64 totalFiltrado = 0;
        qint64 deslocamento = 0;
        qint64 linhasDaConsulta = 0; // of the page, without the marked rows put on top of it
        bool truncado = false;
    };

    struct ResultadoContagem {
        bool ok = false;
        qint64 linhas = 0;
        QString erro;
    };

    struct OpcoesTermos {
        bool ignorarVazias = true;
        bool ignorarTraco = true;
        bool contem = false;
        int limiteLinhasPorTabela = kLimiteLinhasTermosPadrao;
    };

    struct EtapaPesquisaTermos {
        QString texto;
        OpcoesTermos opcoes;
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
        QSet<qint64> chavesEncontradas;
        bool truncado = false; // more rows found than the ones in `pagina`
    };

    struct ResultadoPesquisaTermos {
        QStringList termosBuscados;
        QStringList naoEncontrados;
        QList<ResultadoTabelaTermos> tabelas;
        QList<EtapaPesquisaTermos> etapas;
        QStringList avisos;
        QStringList tabelasDosAvisos; // the table of each one; empty: the whole search
        int repetidos = 0;
        bool cancelado = false;
    };

    struct ResultadoConversaoAccess {
        bool ok = false;
        bool cancelado = false;
        int tabelasConvertidas = 0;
        QString backendUsado;
        QString erro;
    };

} // namespace mdb2sql

Q_DECLARE_METATYPE(mdb2sql::EntradaCatalogo)
Q_DECLARE_METATYPE(QList<mdb2sql::EntradaCatalogo>)
Q_DECLARE_METATYPE(mdb2sql::ColunaEsquema)
Q_DECLARE_METATYPE(QList<mdb2sql::ColunaEsquema>)
Q_DECLARE_METATYPE(mdb2sql::FiltroValor)
Q_DECLARE_METATYPE(mdb2sql::ConsultaPagina)
Q_DECLARE_METATYPE(mdb2sql::PaginaDados)
Q_DECLARE_METATYPE(mdb2sql::ResultadoContagem)
Q_DECLARE_METATYPE(mdb2sql::OpcoesTermos)
Q_DECLARE_METATYPE(mdb2sql::EtapaPesquisaTermos)
Q_DECLARE_METATYPE(QList<mdb2sql::EtapaPesquisaTermos>)
Q_DECLARE_METATYPE(mdb2sql::ResultadoTabelaTermos)
Q_DECLARE_METATYPE(mdb2sql::ResultadoPesquisaTermos)
