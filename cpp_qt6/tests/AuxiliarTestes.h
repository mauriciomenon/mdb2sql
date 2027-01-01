// Shared QtTest helpers for building synthetic SQLite and DuckDB fixtures (header-only, test targets only).
#pragma once

#include "infra/DuckDbApi.h"
#include "infra/WorkerBanco.h"

#include <QFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QString>
#include <QStringList>
#include <QTest>

#include <utility>

namespace mdb2sql::testes {

    // Runs one SQL statement and fails the current test with the driver message on error.
    inline void execOrFail(QSqlDatabase& db, const QString& sql) {
        QSqlQuery q(db);
        QVERIFY2(q.exec(sql), qPrintable(q.lastError().text() + QStringLiteral(" | ") + sql));
    }

    // Creates a fresh SQLite file at `caminho` and runs every statement in order.
    inline void criarBancoSql(const QString& caminho, const QStringList& comandos) {
        QFile::remove(caminho);
        const QString conn = QStringLiteral("seed_%1").arg(qHash(caminho));
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
            db.setDatabaseName(caminho);
            QVERIFY2(db.open(), qPrintable(db.lastError().text()));
            for (const QString& sql : comandos) {
                execOrFail(db, sql);
                if (QTest::currentTestFailed()) {
                    break;
                }
            }
            db.close();
        }
        QSqlDatabase::removeDatabase(conn);
    }

    // Runs DDL/DML on a writable DuckDB file (the app itself only opens DuckDB files read-only).
    inline void criarBancoDuck(const QString& caminho, const QString& sql) {
        const DuckDbApi& api = DuckDbApi::instancia();
        QVERIFY2(api.disponivel(), qPrintable(api.erroCarregamento()));
        duckdb_database_c db{};
        duckdb_connection_c conn{};
        QCOMPARE(api.open_ext(caminho.toUtf8().constData(), &db, {}, nullptr), DuckDBSuccessC);
        QCOMPARE(api.connect_db(db, &conn), DuckDBSuccessC);
        duckdb_result_c res{};
        const bool ok = api.query(conn, sql.toUtf8().constData(), &res) == DuckDBSuccessC;
        const QString erro = ok ? QString() : QString::fromUtf8(api.result_error(&res));
        api.destroy_result(&res);
        api.disconnect_db(&conn);
        api.close_db(&db);
        QVERIFY2(ok, qPrintable(erro));
    }

    inline QByteArray lerArquivo(const QString& caminho) {
        QFile f(caminho);
        if (!f.open(QIODevice::ReadOnly)) {
            return {};
        }
        return f.readAll();
    }

    // Returns after the worker ran everything queued before this call; its signals still wait in the calling thread.
    inline void esperarWorker(const ControladorBanco& controlador) {
        auto* marco = new QObject;
        marco->moveToThread(controlador.threadWorker());
        QMetaObject::invokeMethod(marco, &QObject::deleteLater, Qt::BlockingQueuedConnection);
    }

    // Minutes of work for DuckDB.
    inline constexpr auto kSqlLongo = "SELECT count(*) FROM range(1000000) a, range(1000000) b WHERE a.range * b.range % 7 = 3";

    // One row ("novo") and, when the rows end, somebody cancels: the last moment of an export.
    class CursorCanceladoNoFim final : public ICursorDados {
    public:
        explicit CursorCanceladoNoFim(TokenCancelamento token) : token_(std::move(token)) {}
        [[nodiscard]] QStringList colunas() const override { return {QStringLiteral("x")}; }
        [[nodiscard]] QList<bool> colunasNumericas() const override { return {false}; }
        [[nodiscard]] bool proximo() override {
            if (std::exchange(leu_, true)) {
                token_.cancelar();
                return false;
            }
            return true;
        }
        [[nodiscard]] QVariant valor(int /*coluna*/) const override { return QStringLiteral("novo"); }
        [[nodiscard]] QString erro() const override { return {}; }

    private:
        TokenCancelamento token_;
        bool leu_ = false;
    };

} // namespace mdb2sql::testes
