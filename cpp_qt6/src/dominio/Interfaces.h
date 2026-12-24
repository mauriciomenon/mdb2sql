// Engine-neutral contracts for database backends, forward-only cursors, Access converters and exporters.
// Qt6::Core only: concrete SQLite/DuckDB/ODBC/mdbtools types never leak across this boundary.
#pragma once

#include "dominio/Tipos.h"
#include "dominio/TokenCancelamento.h"

#include <QChar>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <functional>
#include <memory>
#include <optional>

namespace mdb2sql {

    // Forward-only cursor abstracting QSqlQuery / DuckDB result chunks / ODBC rowsets.
    // Contract: a cursor must be destroyed before IMotorBanco::fechar() is called on its engine.
    class ICursorDados {
    public:
        virtual ~ICursorDados() = default;

        [[nodiscard]] virtual QStringList colunas() const = 0;
        [[nodiscard]] virtual QList<bool> colunasNumericas() const = 0;
        [[nodiscard]] virtual bool proximo() = 0;
        [[nodiscard]] virtual QVariant valor(int indiceColuna) const = 0;
        [[nodiscard]] virtual QString erro() const = 0;
    };

    // Read-only database engine contract (SQLite now, DuckDB C API in Slice 3).
    class IMotorBanco {
    public:
        virtual ~IMotorBanco() = default;

        [[nodiscard]] virtual bool abrir(const QString& caminho) = 0;
        virtual void fechar() = 0;
        [[nodiscard]] virtual bool aberto() const = 0;
        [[nodiscard]] virtual const QString& caminho() const = 0;
        [[nodiscard]] virtual const QString& erro() const = 0;
        [[nodiscard]] virtual QString nomeMotor() const = 0;

        [[nodiscard]] virtual std::optional<QList<EntradaCatalogo>> listarEntradas() = 0;
        [[nodiscard]] virtual ResultadoContagem contarTabela(const QString& nome) = 0;
        [[nodiscard]] virtual std::optional<QList<ColunaEsquema>>
        esquemaTabela(const QString& nome) = 0;
        [[nodiscard]] virtual std::optional<PaginaDados>
        paginaTabela(const ConsultaPagina& consulta) = 0;
        [[nodiscard]] virtual std::optional<PaginaDados>
        executarSqlSomenteLeitura(const QString& sql, int limite = kLimiteLinhasPadrao) = 0;

        [[nodiscard]] virtual std::unique_ptr<ICursorDados>
        abrirCursorConsulta(const ConsultaPagina& consulta) = 0;
        [[nodiscard]] virtual std::unique_ptr<ICursorDados>
        abrirCursorSql(const QString& sql) = 0;
        [[nodiscard]] virtual std::unique_ptr<ICursorDados>
        abrirCursorVarredura(const QString& tabela, QList<ColunaEsquema>* esquemaOut) = 0;

        // True when the open backend is already a local SQLite file that can be snapshotted directly.
        [[nodiscard]] virtual bool podeCopiarSqliteBruto() const = 0;
        [[nodiscard]] virtual bool salvarComoSqlite(const QString& destino,
                                                    const TokenCancelamento& token,
                                                    QString* erroOut) const = 0;
    };

    // Access (.accdb/.mdb) conversion contract (mdbtools now, ODBC with mdbtools fallback in Slice 3).
    class IConversorAccess {
    public:
        using CallbackProgresso = std::function<void(int atual, int total, const QString& tabela)>;

        virtual ~IConversorAccess() = default;

        [[nodiscard]] virtual QString nomeBackend() const = 0;
        [[nodiscard]] virtual ResultadoConversaoAccess
        converterParaSqlite(const QString& caminhoAccess, const QString& caminhoSqliteDestino,
                            const CallbackProgresso& progresso,
                            const TokenCancelamento& token) = 0;
    };

    // Streaming exporter contract (CSV now, DuckDB / XLSX in Slice 3).
    class IExportadorCursor {
    public:
        virtual ~IExportadorCursor() = default;

        [[nodiscard]] virtual QString formato() const = 0;
        [[nodiscard]] virtual bool exportar(ICursorDados& cursor, const QString& destino,
                                            const TokenCancelamento& token,
                                            QString* erroOut) = 0;
    };

} // namespace mdb2sql
