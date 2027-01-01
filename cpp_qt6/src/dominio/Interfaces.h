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
        // Declared type of each column ("" when unknown); an empty list means that none is known.
        [[nodiscard]] virtual QStringList tiposDeclarados() const { return {}; }
        [[nodiscard]] virtual bool proximo() = 0;
        [[nodiscard]] virtual QVariant valor(int indiceColuna) const = 0;
        [[nodiscard]] virtual QString erro() const = 0;
    };

    // Lightweight in-memory ICursorDados adapter over an already materialized PaginaDados.
    class CursorPaginaDados final : public ICursorDados {
    public:
        explicit CursorPaginaDados(const PaginaDados& pagina) : pagina_(pagina) {}
        [[nodiscard]] QStringList colunas() const override { return pagina_.colunas; }
        [[nodiscard]] QList<bool> colunasNumericas() const override { return pagina_.ehNumerica; }
        [[nodiscard]] QStringList tiposDeclarados() const override { return pagina_.tipos; }
        [[nodiscard]] QString erro() const override { return {}; }
        [[nodiscard]] bool proximo() override {
            ++indice_;
            return indice_ < pagina_.linhas.size();
        }
        [[nodiscard]] QVariant valor(int indiceColuna) const override {
            if (indice_ < 0 || indice_ >= pagina_.linhas.size()) {
                return {};
            }
            return pagina_.linhas.at(indice_).value(indiceColuna);
        }

    private:
        const PaginaDados& pagina_;
        qsizetype indice_ = -1;
    };

    // Read-only database engine contract (SQLite now, DuckDB C API in Slice 3).
    class IMotorBanco {
    public:
        virtual ~IMotorBanco() = default;

        [[nodiscard]] virtual bool abrir(const QString& caminho) = 0;
        virtual void fechar() = 0;
        virtual void interromper() {}
        [[nodiscard]] virtual bool interrompivel() const { return false; } // Qt gives no way to stop a query of SQLite
        [[nodiscard]] virtual bool aberto() const = 0;
        [[nodiscard]] virtual const QString& caminho() const = 0;
        [[nodiscard]] virtual const QString& erro() const = 0;
        [[nodiscard]] virtual QString nomeMotor() const = 0;

        [[nodiscard]] virtual std::optional<QList<EntradaCatalogo>> listarEntradas() = 0;
        [[nodiscard]] virtual ResultadoContagem contarTabela(const QString& nome) = 0;
        // The rows of a table that pass the search and the filters.
        [[nodiscard]] virtual ResultadoContagem contarEncontradas(const ConsultaPagina& consulta) = 0;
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

        [[nodiscard]] virtual bool salvarComoSqlite(const QString& destino,
                                                    const TokenCancelamento& token,
                                                    QString* erroOut) const = 0;
    };

} // namespace mdb2sql
