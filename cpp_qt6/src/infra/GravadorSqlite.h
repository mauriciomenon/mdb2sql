// One SQLite table written row by row with declared types: shared by the Access converters and the exporters.
#pragma once

#include <QList>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QString>
#include <QVariantList>

namespace mdb2sql {

    struct ColunaGravada {
        QString nome;
        QString tipo; // declared SQLite type; "" leaves the column without affinity
    };

    // Access Numeric/Decimal/Currency: up to 18 digits without decimals is INTEGER, the rest DECIMAL(p,s).
    [[nodiscard]] QString tipoDecimalSqlite(int precisao, int escala);

    // Declared SQLite type for an engine type (DuckDB or SQLite), the same mapping as the other stacks.
    [[nodiscard]] QString tipoSqliteDeclarado(const QString& tipoMotor);

    [[nodiscard]] bool ehTipoInteiroSqlite(const QString& tipo); // TINYINT ... BIGINT
    [[nodiscard]] bool ehTipoRealSqlite(const QString& tipo);    // REAL, FLOAT, DOUBLE
    [[nodiscard]] bool ehTipoBooleanoSqlite(const QString& tipo);

    class GravadorSqlite {
    public:
        GravadorSqlite(QSqlDatabase db, QString tabela, QList<ColunaGravada> colunas);

        [[nodiscard]] bool criar();
        [[nodiscard]] bool inserir(const QVariantList& linha);
        [[nodiscard]] const QString& erro() const { return erro_; }

    private:
        [[nodiscard]] bool executar(const QString& sql);
        [[nodiscard]] bool criarTabela();
        [[nodiscard]] bool prepararInsercao();
        // SQLite rounds a DECIMAL beyond 15 digits and an integer beyond 64 bits: at the first one the
        // whole column becomes exact TEXT.
        [[nodiscard]] bool perderiaDigitos(qsizetype coluna, const QVariant& valor) const;
        [[nodiscard]] bool trocarColunaParaTexto(qsizetype coluna);

        QSqlDatabase db_;
        QString tabela_;
        QList<ColunaGravada> colunas_;
        QList<int> escalas_; // decimals of each DECIMAL(p,s) column, -1 in the others
        QSqlQuery insercao_;
        QString erro_;
    };

} // namespace mdb2sql
