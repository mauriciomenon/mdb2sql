// Read-only SQLite engine: catalog listing, isolated row counting, schema, paginated queries,
// value filters, sorting and read-only SQL execution.
#pragma once

#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <optional>

class QSqlQuery;

namespace mdb2sql {

    enum class EstadoContagem {
        Pendente,
        Pronta,
        Erro
    };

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
        int limite = 100;
        qint64 deslocamento = 0;
        QString busca;
        QString colunaOrdem;
        bool ordemDesc = false;
        QList<FiltroValor> filtros;
    };

    struct PaginaDados {
        QString tabela;
        QStringList colunas;
        QList<bool> ehNumerica;
        QList<QVariantList> linhas;
        qint64 totalFiltrado = 0;
        qint64 deslocamento = 0;
        bool truncado = false;
    };

    struct ResultadoContagem {
        bool ok = false;
        qint64 linhas = 0;
        QString erro;
    };

    // Lexical read-only SQL check (second layer on top of QSQLITE_OPEN_READONLY + PRAGMA query_only).
    [[nodiscard]] bool ehConsultaSomenteLeitura(const QString& sql, QString* motivo = nullptr);

    // True when a SQLite declared column type represents numeric values (for alignment).
    [[nodiscard]] bool ehTipoNumerico(const QString& tipoDeclarado);

    // Formats a non-null, non-BLOB scalar QVariant (compact formatting for integer-valued floats).
    [[nodiscard]] QString formatarEscalarSqlite(const QVariant& valor);

    class CatalogoSqlite {
    public:
        CatalogoSqlite();
        ~CatalogoSqlite();
        CatalogoSqlite(const CatalogoSqlite&) = delete;
        CatalogoSqlite& operator=(const CatalogoSqlite&) = delete;

        // Opens an existing SQLite file read-only with PRAGMA query_only = ON and header validation.
        [[nodiscard]] bool abrir(const QString& caminho);
        void fechar();
        [[nodiscard]] bool aberto() const;
        [[nodiscard]] const QString& caminho() const;
        [[nodiscard]] const QString& erro() const;

        // Lists tables and views in file order immediately (without blocking on COUNT(*)).
        [[nodiscard]] std::optional<QList<EntradaCatalogo>> listarEntradas();

        // Counts rows of a single table or view. Broken views fail in isolation.
        [[nodiscard]] ResultadoContagem contarTabela(const QString& nome);

        // Returns column metadata via pragma_table_info(?).
        [[nodiscard]] std::optional<QList<ColunaEsquema>> esquemaTabela(const QString& nome);

        // Fetches a page with optional filters, multi-word search and deterministic sorting.
        [[nodiscard]] std::optional<PaginaDados> paginaTabela(const ConsultaPagina& consulta);

        // Runs a validated read-only SQL statement without subquery wrapping (supports SELECT/WITH/PRAGMA/EXPLAIN).
        [[nodiscard]] std::optional<PaginaDados> executarSqlSomenteLeitura(const QString& sql,
                                                                           int limite = 1000);

        // Builds and executes a forward-only streaming query for table export (no LIMIT/OFFSET).
        [[nodiscard]] bool abrirConsultaStreaming(const ConsultaPagina& consulta,
                                                  QSqlQuery& outQuery, QStringList* colunasOut);

        // Executes a validated read-only SQL statement in forward-only streaming mode for export.
        [[nodiscard]] bool abrirSqlStreaming(const QString& sql, QSqlQuery& outQuery,
                                             QStringList* colunasOut);

        // Reads all rows of a table in forward-only mode (for term search); returns false on error.
        [[nodiscard]] bool abrirVarreduraTabela(const QString& tabela, QSqlQuery& outQuery,
                                                QList<ColunaEsquema>* esquemaOut);

    private:
        QString conexao_;
        QString caminho_;
        QString erro_;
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
