// Shared QtTest helpers for building synthetic SQLite fixtures (header-only, test targets only).
#pragma once

#include <QFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QString>
#include <QStringList>
#include <QTest>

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

    inline QByteArray lerArquivo(const QString& caminho) {
        QFile f(caminho);
        if (!f.open(QIODevice::ReadOnly)) {
            return {};
        }
        return f.readAll();
    }

} // namespace mdb2sql::testes
