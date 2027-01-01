// Read-only SQLite engine implementing IMotorBanco: catalog listing, isolated row counting,
// schema, paginated queries, value filters, sorting and read-only SQL execution.
#pragma once

#include "dominio/Formatacao.h"
#include "dominio/Interfaces.h"
#include "dominio/Tipos.h"
#include "dominio/ValidadorSql.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

class QSqlQuery;
class QSqlRecord;

namespace mdb2sql {

    // Version of the SQLite library in use; empty without the Qt driver.
    [[nodiscard]] QString versaoSqlite();

    class CatalogoSqlite final : public IMotorBanco {
    public:
        CatalogoSqlite();
        ~CatalogoSqlite() override;
        CatalogoSqlite(const CatalogoSqlite&) = delete;
        CatalogoSqlite& operator=(const CatalogoSqlite&) = delete;

        // Opens an existing SQLite file read-only with PRAGMA query_only = ON and header validation.
        [[nodiscard]] bool abrir(const QString& caminho) override;
        void fechar() override;
        [[nodiscard]] bool aberto() const override;
        [[nodiscard]] const QString& caminho() const override;
        [[nodiscard]] const QString& erro() const override;
        [[nodiscard]] QString nomeMotor() const override;

        // Lists tables and views in alphabetical order immediately (without blocking on COUNT(*)).
        [[nodiscard]] std::optional<QList<EntradaCatalogo>> listarEntradas() override;

        // Counts rows of a single table or view. Broken views fail in isolation.
        [[nodiscard]] ResultadoContagem contarTabela(const QString& nome) override;
        [[nodiscard]] ResultadoContagem contarEncontradas(const ConsultaPagina& consulta) override;

        // Returns column metadata via pragma_table_xinfo(?).
        [[nodiscard]] std::optional<QList<ColunaEsquema>>
        esquemaTabela(const QString& nome) override;

        // Fetches a page with optional filters, multi-word search and deterministic sorting.
        [[nodiscard]] std::optional<PaginaDados>
        paginaTabela(const ConsultaPagina& consulta) override;

        // Runs a validated read-only SQL statement without subquery wrapping (supports SELECT/WITH/PRAGMA/EXPLAIN).
        [[nodiscard]] std::optional<PaginaDados>
        executarSqlSomenteLeitura(const QString& sql, int limite = kLimiteLinhasPadrao) override;

        // Engine-neutral streaming cursors.
        [[nodiscard]] std::unique_ptr<ICursorDados>
        abrirCursorConsulta(const ConsultaPagina& consulta) override;
        [[nodiscard]] std::unique_ptr<ICursorDados> abrirCursorSql(const QString& sql) override;
        [[nodiscard]] std::unique_ptr<ICursorDados>
        abrirCursorVarredura(const QString& tabela, QList<ColunaEsquema>* esquemaOut) override;

        [[nodiscard]] bool salvarComoSqlite(const QString& destino, const TokenCancelamento& token,
                                            QString* erroOut) const override;

        // Legacy QSqlQuery streaming helpers preserved for existing SQLite-direct callers/tests.
        [[nodiscard]] bool abrirConsultaStreaming(const ConsultaPagina& consulta,
                                                  QSqlQuery& outQuery,
                                                  QStringList* colunasOut = nullptr);
        [[nodiscard]] bool abrirSqlStreaming(const QString& sql, QSqlQuery& outQuery,
                                             QStringList* colunasOut = nullptr);
        [[nodiscard]] bool abrirVarreduraTabela(const QString& tabela, QSqlQuery& outQuery,
                                                QList<ColunaEsquema>* esquemaOut = nullptr);

    private:
        [[nodiscard]] QList<ColunaEsquema> colunasDaConsulta(const QSqlRecord& rec);
        [[nodiscard]] QString numeroDaLinha(const QString& tabela, const QList<ColunaEsquema>& esquema) const;
        [[nodiscard]] std::optional<PaginaDados> linhasMarcadas(const QString& tabela, const QString& numero,
                                                                const QList<ColunaEsquema>& esquema,
                                                                const QSet<qint64>& chaves);
        [[nodiscard]] bool abrirConsultaComEsquema(const ConsultaPagina& consulta,
                                                   const QList<ColunaEsquema>& esquema,
                                                   QSqlQuery& outQuery, QStringList* colunasOut);

        QString conexao_;
        QString caminho_;
        mutable QString erro_;
    };

} // namespace mdb2sql
