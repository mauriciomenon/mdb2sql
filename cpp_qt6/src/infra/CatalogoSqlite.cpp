#include "infra/CatalogoSqlite.h"

#include <QAtomicInt>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>

namespace mdb2sql {

    namespace {

        QAtomicInt contadorConexoes;

        QString citar(const QString& identificador) {
            QString texto = identificador;
            texto.replace(QLatin1Char('"'), QStringLiteral("\"\""));
            return QStringLiteral("\"%1\"").arg(texto);
        }

    } // namespace

    CatalogoSqlite::CatalogoSqlite() = default;

    CatalogoSqlite::~CatalogoSqlite() {
        fechar();
    }

    bool CatalogoSqlite::abrir(const QString& caminho) {
        fechar();
        erro_.clear();
        // The driver would create an empty file for a missing path; a viewer must not.
        if (!QFileInfo::exists(caminho)) {
            erro_ = QStringLiteral("Arquivo nao encontrado: %1").arg(caminho);
            return false;
        }
        const QString nome = QStringLiteral("mdb2sql_%1").arg(contadorConexoes.fetchAndAddRelaxed(1));
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), nome);
        db.setDatabaseName(caminho);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (!db.open()) {
            erro_ = db.lastError().text();
            db = QSqlDatabase();
            QSqlDatabase::removeDatabase(nome);
            return false;
        }
        conexao_ = nome;
        return true;
    }

    void CatalogoSqlite::fechar() {
        if (conexao_.isEmpty()) {
            return;
        }
        {
            QSqlDatabase db = QSqlDatabase::database(conexao_, false);
            db.close();
        }
        QSqlDatabase::removeDatabase(conexao_);
        conexao_.clear();
    }

    bool CatalogoSqlite::aberto() const {
        return !conexao_.isEmpty();
    }

    const QString& CatalogoSqlite::erro() const {
        return erro_;
    }

    std::optional<QList<EntradaCatalogo>> CatalogoSqlite::entradas() {
        if (!aberto()) {
            erro_ = QStringLiteral("Nenhum banco aberto");
            return std::nullopt;
        }
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);
        QSqlQuery consulta(db);
        if (!consulta.exec(QStringLiteral("SELECT name, type FROM sqlite_master WHERE type IN "
                                          "('table','view') AND name NOT LIKE 'sqlite_%'"))) {
            erro_ = consulta.lastError().text();
            return std::nullopt;
        }
        QList<EntradaCatalogo> lista;
        while (consulta.next()) {
            lista.append({consulta.value(0).toString(), consulta.value(1).toString() == "view", 0});
        }
        for (EntradaCatalogo& entrada : lista) {
            QSqlQuery contagem(db);
            if (!contagem.exec(QStringLiteral("SELECT COUNT(*) FROM %1").arg(citar(entrada.nome))) ||
                !contagem.next()) {
                erro_ = contagem.lastError().text();
                return std::nullopt;
            }
            entrada.linhas = contagem.value(0).toLongLong();
        }
        return lista;
    }

    std::optional<PaginaDados> CatalogoSqlite::primeirasLinhas(const QString& nome, int limite) {
        if (!aberto()) {
            erro_ = QStringLiteral("Nenhum banco aberto");
            return std::nullopt;
        }
        QSqlQuery consulta(QSqlDatabase::database(conexao_, false));
        consulta.setForwardOnly(true);
        if (!consulta.exec(QStringLiteral("SELECT * FROM %1 LIMIT %2").arg(citar(nome)).arg(limite))) {
            erro_ = consulta.lastError().text();
            return std::nullopt;
        }
        PaginaDados pagina;
        const QSqlRecord registro = consulta.record();
        for (int i = 0; i < registro.count(); ++i) {
            pagina.colunas.append(registro.fieldName(i));
        }
        while (consulta.next()) {
            QVariantList linha;
            for (int i = 0; i < registro.count(); ++i) {
                linha.append(consulta.value(i));
            }
            pagina.linhas.append(linha);
        }
        return pagina;
    }

} // namespace mdb2sql
