// One SQLite table written row by row with declared types: shared by the Access converters and the exporters.
#pragma once

#include "dominio/Tipos.h"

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
        // `inteiros`: what to do with an integer beyond 64 bits; without it (opening an Access file) the column goes as exact text.
        GravadorSqlite(QSqlDatabase db, QString tabela, QList<ColunaGravada> colunas,
                       InteirosLargos* inteiros = nullptr);

        [[nodiscard]] bool criar();
        [[nodiscard]] bool inserir(const QVariantList& linha);
        [[nodiscard]] const QString& erro() const { return erro_; }

    private:
        [[nodiscard]] bool executar(const QString& sql);
        [[nodiscard]] bool criarTabela();
        [[nodiscard]] bool prepararInsercao();
        [[nodiscard]] bool foraDe64Bits(qsizetype coluna, const QVariant& valor) const;
        [[nodiscard]] bool tratarInteiroLargo(qsizetype coluna, const QString& valor);
        // SQLite rounds a DECIMAL beyond 15 digits: at the first one the whole column becomes exact TEXT.
        [[nodiscard]] QVariant valorParaGravar(qsizetype coluna, const QVariant& v) const;
        [[nodiscard]] bool perderiaDigitos(qsizetype coluna, const QVariant& valor) const;
        [[nodiscard]] bool trocarColunaParaTexto(qsizetype coluna);

        QSqlDatabase db_;
        QString tabela_;
        QList<ColunaGravada> colunas_;
        QList<int> escalas_; // decimals of each DECIMAL(p,s) column, -1 in the others
        QList<bool> inteiras_; // integer columns, asked for every cell
        QSqlQuery insercao_;
        InteirosLargos* inteiros_ = nullptr;
        QList<qsizetype> registroDaColuna_; // index in inteiros_->colunas, -1 without one
        bool parado_ = false; // waiting for a choice: the other rows are only counted
        QString erro_;
    };

} // namespace mdb2sql
