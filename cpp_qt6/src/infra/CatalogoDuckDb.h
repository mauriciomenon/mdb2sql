// Read-only DuckDB engine backed by DuckDbApi (C API DLL, zero static linking).
#pragma once

#include "dominio/Interfaces.h"
#include "infra/ClausulasSql.h"
#include "infra/DuckDbApi.h"

#include <QMutex>

namespace mdb2sql {

    class CatalogoDuckDb final : public IMotorBanco {
    public:
        CatalogoDuckDb();
        ~CatalogoDuckDb() override;
        CatalogoDuckDb(const CatalogoDuckDb&) = delete;
        CatalogoDuckDb& operator=(const CatalogoDuckDb&) = delete;

        [[nodiscard]] QString nomeMotor() const override { return QStringLiteral("DuckDB"); }
        [[nodiscard]] bool aberto() const override { return conn_.internal_ptr != nullptr; }
        [[nodiscard]] const QString& caminho() const override { return caminho_; }
        [[nodiscard]] const QString& erro() const override { return erro_; }

        [[nodiscard]] bool abrir(const QString& caminhoBanco) override;
        void fechar() override;
        void interromper() override;
        [[nodiscard]] bool interrompivel() const override { return true; }

        [[nodiscard]] std::optional<QList<EntradaCatalogo>> listarEntradas() override;
        [[nodiscard]] ResultadoContagem contarTabela(const QString& nomeTab) override;
        [[nodiscard]] ResultadoContagem contarEncontradas(const ConsultaPagina& consulta) override;
        [[nodiscard]] std::optional<QList<ColunaEsquema>>
        esquemaTabela(const QString& nomeTab) override;
        [[nodiscard]] std::optional<PaginaDados>
        paginaTabela(const ConsultaPagina& req) override;
        [[nodiscard]] std::optional<PaginaDados>
        executarSqlSomenteLeitura(const QString& textoSql,
                                  int maxLinhas = kLimiteLinhasPadrao) override;

        [[nodiscard]] std::unique_ptr<ICursorDados>
        abrirCursorConsulta(const ConsultaPagina& req) override;
        [[nodiscard]] std::unique_ptr<ICursorDados>
        abrirCursorSql(const QString& textoSql) override;
        [[nodiscard]] std::unique_ptr<ICursorDados>
        abrirCursorVarredura(const QString& nomeTab,
                             QList<ColunaEsquema>* esquemaSaida = nullptr) override;
        [[nodiscard]] bool salvarComoSqlite(const QString& arquivoDestino,
                                            const TokenCancelamento& cancelamento = {},
                                            QString* mensagemErro = nullptr) const override;

    private:
        [[nodiscard]] std::optional<qint64> contarFiltradas(const QString& tabela, const ClausulasTabela& clausulas);
        [[nodiscard]] bool temNumeroDaLinha(const QString& tabela, const QList<ColunaEsquema>& esquema) const;
        [[nodiscard]] std::optional<PaginaDados> linhasMarcadas(const QString& tabela, bool temNumero,
                                                                const QList<ColunaEsquema>& esquema,
                                                                const QSet<qint64>& chaves);

        mutable QMutex mutexConn_;
        duckdb_database_c db_{};
        duckdb_connection_c conn_{};
        QString caminho_;
        mutable QString erro_;
    };

} // namespace mdb2sql
