#include "infra/CatalogoSqlite.h"

#include "infra/ClausulasSql.h"
#include "infra/Exportador.h"
#include "infra/GravadorSqlite.h"

#include <QAtomicInt>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>

#include <algorithm>

namespace mdb2sql {

    namespace {

        QAtomicInt contadorConexoes;

        void preencherNomesColunas(const QSqlQuery& query, QStringList* colunasOut) {
            if (!colunasOut) {
                return;
            }
            colunasOut->clear();
            const QSqlRecord rec = query.record();
            colunasOut->reserve(rec.count());
            for (int i = 0; i < rec.count(); ++i) {
                colunasOut->append(rec.fieldName(i));
            }
        }

        // A BOOLEAN column stores 0 and 1; the grid and the exports show the truth value.
        QVariant valorTipado(const QVariant& v, const QString& tipoDeclarado) {
            const bool zeroOuUm = (v.typeId() == QMetaType::LongLong || v.typeId() == QMetaType::Int) &&
                                  (v.toLongLong() == 0 || v.toLongLong() == 1);
            return zeroOuUm && ehTipoBooleanoSqlite(tipoDeclarado) ? QVariant(v.toBool()) : v;
        }

        // Runtime errors (overflow, malformed JSON, damaged page) arrive while the rows are read.
        QString erroDeLeitura(const QSqlQuery& query) {
            const QSqlError erro = query.lastError();
            return erro.type() == QSqlError::NoError ? QString() : resumirErroMotor(erro.text());
        }

        class CursorSqlite final : public ICursorDados {
        public:
            CursorSqlite(QSqlQuery query, const QList<ColunaEsquema>* esquemaConhecido)
                : query_(std::move(query)) {
                const QSqlRecord rec = query_.record();
                colunas_.reserve(rec.count());
                numericas_.reserve(rec.count());
                for (int i = 0; i < rec.count(); ++i) {
                    const QString nomeCol = rec.fieldName(i);
                    colunas_.append(nomeCol);
                    ColunaEsquema conhecida;
                    if (esquemaConhecido) {
                        for (const ColunaEsquema& ce : *esquemaConhecido) {
                            if (ce.nome == nomeCol) {
                                conhecida = ce;
                                break;
                            }
                        }
                    }
                    numericas_.append(conhecida.ehNumerica);
                    tipos_.append(conhecida.tipo);
                }
            }

            QStringList colunas() const override { return colunas_; }
            QList<bool> colunasNumericas() const override { return numericas_; }
            QStringList tiposDeclarados() const override { return tipos_; }
            QString erro() const override { return erro_; }

            bool proximo() override {
                if (query_.next()) {
                    return true;
                }
                erro_ = erroDeLeitura(query_);
                return false;
            }

            QVariant valor(int indiceColuna) const override {
                return valorTipado(query_.value(indiceColuna), tipos_.value(indiceColuna));
            }

        private:
            QSqlQuery query_;
            QStringList colunas_;
            QList<bool> numericas_;
            QStringList tipos_;
            QString erro_;
        };

    } // namespace

    QString versaoSqlite() {
        const QString conexao = QStringLiteral("mdb2sql_versao_%1").arg(contadorConexoes.fetchAndAddRelaxed(1));
        QString versao;
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conexao);
            db.setDatabaseName(QStringLiteral(":memory:"));
            if (db.open()) {
                QSqlQuery q(db);
                if (q.exec(QStringLiteral("SELECT sqlite_version()")) && q.next()) {
                    versao = q.value(0).toString();
                }
            }
        }
        QSqlDatabase::removeDatabase(conexao);
        return versao;
    }

    CatalogoSqlite::CatalogoSqlite() = default;

    CatalogoSqlite::~CatalogoSqlite() {
        fechar();
    }

    bool CatalogoSqlite::abrir(const QString& caminho) {
        erro_.clear();
        const QFileInfo info(caminho);
        if (!info.exists() || !info.isFile()) {
            erro_ = QStringLiteral("Arquivo não encontrado: %1").arg(caminho);
            return false;
        }
        const QString nome =
            QStringLiteral("mdb2sql_%1").arg(contadorConexoes.fetchAndAddRelaxed(1));
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), nome);
        db.setDatabaseName(caminho);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (!db.open()) {
            erro_ = db.lastError().text();
            db = QSqlDatabase();
            QSqlDatabase::removeDatabase(nome);
            return false;
        }
        {
            QSqlQuery guard(db);
            guard.exec(QStringLiteral("PRAGMA query_only = ON"));
            QSqlQuery probe(db);
            if (!probe.exec(QStringLiteral("SELECT 1 FROM sqlite_master LIMIT 1"))) {
                erro_ = probe.lastError().text();
                probe.finish();
                guard.finish();
                db.close();
                db = QSqlDatabase();
                QSqlDatabase::removeDatabase(nome);
                return false;
            }
        }
        // Only close the previously active database once the new one is validated.
        fechar();
        conexao_ = nome;
        caminho_ = caminho;
        return true;
    }

    void CatalogoSqlite::fechar() {
        if (conexao_.isEmpty()) {
            return;
        }
        const QString nome = conexao_;
        conexao_.clear();
        caminho_.clear();
        {
            QSqlDatabase db = QSqlDatabase::database(nome, false);
            if (db.isValid()) {
                db.close();
            }
        }
        QSqlDatabase::removeDatabase(nome);
    }

    bool CatalogoSqlite::aberto() const {
        return !conexao_.isEmpty();
    }

    const QString& CatalogoSqlite::caminho() const {
        return caminho_;
    }

    const QString& CatalogoSqlite::erro() const {
        return erro_;
    }

    QString CatalogoSqlite::nomeMotor() const {
        return QStringLiteral("SQLite");
    }

    std::optional<QList<EntradaCatalogo>> CatalogoSqlite::listarEntradas() {
        if (!aberto()) {
            erro_ = QStringLiteral("Nenhum banco aberto");
            return std::nullopt;
        }
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);
        QSqlQuery consulta(db);
        consulta.setForwardOnly(true);
        if (!consulta.exec(QStringLiteral(
                "SELECT name, type FROM sqlite_master WHERE type IN ('table','view') "
                "AND name NOT LIKE 'sqlite_%'"))) {
            erro_ = consulta.lastError().text();
            return std::nullopt;
        }
        QList<EntradaCatalogo> lista;
        while (consulta.next()) {
            EntradaCatalogo item;
            item.nome = consulta.value(0).toString();
            item.visao = (consulta.value(1).toString() == QLatin1StringView("view"));
            item.estado = EstadoContagem::Pendente;
            lista.append(item);
        }
        if (const QString erro = erroDeLeitura(consulta); !erro.isEmpty()) {
            erro_ = erro;
            return std::nullopt;
        }
        return lista;
    }

    ResultadoContagem CatalogoSqlite::contarTabela(const QString& nome) {
        ResultadoContagem res;
        if (!aberto()) {
            res.erro = QStringLiteral("Nenhum banco aberto");
            return res;
        }
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);
        QSqlQuery contagem(db);
        contagem.setForwardOnly(true);
        if (!contagem.exec(
                QStringLiteral("SELECT COUNT(*) FROM %1").arg(citarIdentificadorSql(nome))) ||
            !contagem.next()) {
            res.erro = contagem.lastError().text();
            return res;
        }
        res.ok = true;
        res.linhas = contagem.value(0).toLongLong();
        return res;
    }

    std::optional<QList<ColunaEsquema>> CatalogoSqlite::esquemaTabela(const QString& nome) {
        if (!aberto()) {
            erro_ = QStringLiteral("Nenhum banco aberto");
            return std::nullopt;
        }
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);
        QSqlQuery consulta(db);
        consulta.setForwardOnly(true);
        consulta.prepare(
            QStringLiteral("SELECT name, type, [notnull], pk FROM pragma_table_info(?)"));
        consulta.addBindValue(nome);
        if (!consulta.exec()) {
            erro_ = consulta.lastError().text();
            return std::nullopt;
        }
        QList<ColunaEsquema> colunas;
        while (consulta.next()) {
            ColunaEsquema col;
            col.nome = consulta.value(0).toString();
            col.tipo = consulta.value(1).toString();
            col.ehNumerica = ehTipoNumerico(col.tipo);
            col.naoNulo = consulta.value(2).toInt() != 0;
            col.chavePrimaria = consulta.value(3).toInt();
            colunas.append(col);
        }
        if (colunas.isEmpty()) {
            QSqlQuery probe(db);
            if (!probe.exec(QStringLiteral("SELECT * FROM %1 LIMIT 0")
                                .arg(citarIdentificadorSql(nome)))) {
                erro_ = probe.lastError().text();
                return std::nullopt;
            }
        }
        return colunas;
    }

    std::optional<PaginaDados> CatalogoSqlite::paginaTabela(const ConsultaPagina& req) {
        if (!aberto()) {
            erro_ = QStringLiteral("Nenhum banco aberto");
            return std::nullopt;
        }
        const auto esquema = esquemaTabela(req.tabela);
        if (!esquema) {
            return std::nullopt;
        }

        ClausulasTabela clausulas;
        if (!montarClausulasTabela(req, *esquema, false, clausulas, erro_)) {
            return std::nullopt;
        }

        const int limite = limitarTamanhoPagina(req.limite, kLimitePaginaPadrao);
        const qint64 deslocamento = std::max<qint64>(0, req.deslocamento);
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);

        qint64 totalFiltrado = 0;
        {
            QSqlQuery qCount(db);
            qCount.setForwardOnly(true);
            qCount.prepare(QStringLiteral("SELECT COUNT(*) FROM %1%2")
                               .arg(citarIdentificadorSql(req.tabela), clausulas.whereSql));
            for (const QVariant& p : clausulas.parametros) {
                qCount.addBindValue(p);
            }
            if (!qCount.exec() || !qCount.next()) {
                erro_ = qCount.lastError().text();
                return std::nullopt;
            }
            totalFiltrado = qCount.value(0).toLongLong();
        }

        QSqlQuery qDados(db);
        qDados.setForwardOnly(true);
        qDados.prepare(
            QStringLiteral("SELECT * FROM %1%2%3 LIMIT ? OFFSET ?")
                .arg(citarIdentificadorSql(req.tabela), clausulas.whereSql, clausulas.orderSql));
        for (const QVariant& p : clausulas.parametros) {
            qDados.addBindValue(p);
        }
        qDados.addBindValue(limite);
        qDados.addBindValue(deslocamento);
        if (!qDados.exec()) {
            erro_ = qDados.lastError().text();
            return std::nullopt;
        }

        PaginaDados pagina;
        pagina.tabela = req.tabela;
        pagina.totalFiltrado = totalFiltrado;
        pagina.deslocamento = deslocamento;

        CursorSqlite linhas(std::move(qDados), &(*esquema));
        pagina.colunas = linhas.colunas();
        pagina.ehNumerica = linhas.colunasNumericas();
        while (linhas.proximo()) {
            QVariantList linha;
            linha.reserve(pagina.colunas.size());
            for (int i = 0; i < pagina.colunas.size(); ++i) {
                linha.append(linhas.valor(i));
            }
            pagina.linhas.append(std::move(linha));
        }
        if (!linhas.erro().isEmpty()) {
            erro_ = linhas.erro();
            return std::nullopt;
        }
        return pagina;
    }

    std::optional<PaginaDados> CatalogoSqlite::executarSqlSomenteLeitura(const QString& sql,
                                                                         int limite) {
        if (!aberto()) {
            erro_ = QStringLiteral("Nenhum banco aberto");
            return std::nullopt;
        }
        QString motivo;
        if (!ehConsultaSomenteLeitura(sql, &motivo)) {
            erro_ = motivo;
            return std::nullopt;
        }
        const int maxLinhas = limitarTamanhoPagina(limite, kLimiteLinhasPadrao);
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);
        QSqlQuery consulta(db);
        consulta.setForwardOnly(true);
        if (!consulta.exec(sql)) {
            erro_ = consulta.lastError().text();
            return std::nullopt;
        }

        PaginaDados pagina;
        const QSqlRecord rec = consulta.record();
        QList<bool> tipoDetectado;
        for (int i = 0; i < rec.count(); ++i) {
            pagina.colunas.append(rec.fieldName(i));
            pagina.ehNumerica.append(false);
            tipoDetectado.append(false);
        }
        int lidas = 0;
        while (consulta.next()) {
            if (lidas >= maxLinhas) {
                pagina.truncado = true;
                break;
            }
            QVariantList linha;
            linha.reserve(rec.count());
            for (int i = 0; i < rec.count(); ++i) {
                const QVariant v = consulta.value(i);
                if (!tipoDetectado.at(i) && v.isValid() && !v.isNull()) {
                    tipoDetectado[i] = true;
                    if (v.typeId() == QMetaType::Int || v.typeId() == QMetaType::LongLong ||
                        v.typeId() == QMetaType::Double || v.typeId() == QMetaType::Float) {
                        pagina.ehNumerica[i] = true;
                    }
                }
                linha.append(v);
            }
            pagina.linhas.append(std::move(linha));
            ++lidas;
        }
        if (const QString erro = erroDeLeitura(consulta); !erro.isEmpty()) {
            erro_ = erro;
            return std::nullopt;
        }
        pagina.totalFiltrado = pagina.linhas.size();
        return pagina;
    }

    std::unique_ptr<ICursorDados>
    CatalogoSqlite::abrirCursorConsulta(const ConsultaPagina& consulta) {
        if (!aberto()) {
            erro_ = QStringLiteral("Nenhum banco aberto");
            return nullptr;
        }
        const auto esquema = esquemaTabela(consulta.tabela);
        if (!esquema) {
            return nullptr;
        }
        QSqlQuery query;
        if (!abrirConsultaComEsquema(consulta, *esquema, query, nullptr)) {
            return nullptr;
        }
        return std::make_unique<CursorSqlite>(std::move(query), &(*esquema));
    }

    std::unique_ptr<ICursorDados> CatalogoSqlite::abrirCursorSql(const QString& sql) {
        QSqlQuery query;
        if (!abrirSqlStreaming(sql, query)) {
            return nullptr;
        }
        return std::make_unique<CursorSqlite>(std::move(query), nullptr);
    }

    std::unique_ptr<ICursorDados>
    CatalogoSqlite::abrirCursorVarredura(const QString& tabela, QList<ColunaEsquema>* esquemaOut) {
        QSqlQuery query;
        QList<ColunaEsquema> esq;
        if (!abrirVarreduraTabela(tabela, query, &esq)) {
            return nullptr;
        }
        if (esquemaOut) {
            *esquemaOut = esq;
        }
        return std::make_unique<CursorSqlite>(std::move(query), &esq);
    }

    bool CatalogoSqlite::salvarComoSqlite(const QString& destino, const TokenCancelamento& token,
                                          QString* erroOut) const {
        if (!aberto()) {
            if (erroOut) {
                *erroOut = QStringLiteral("Nenhum banco aberto");
            }
            return false;
        }
        if (token.cancelado()) {
            if (erroOut) {
                *erroOut = QStringLiteral("Operação cancelada.");
            }
            return false;
        }
        return salvarCopiaSqlite(caminho_, destino, token, erroOut);
    }

    bool CatalogoSqlite::abrirConsultaComEsquema(const ConsultaPagina& req,
                                                 const QList<ColunaEsquema>& esquema,
                                                 QSqlQuery& outQuery, QStringList* colunasOut) {
        ClausulasTabela clausulas;
        if (!montarClausulasTabela(req, esquema, false, clausulas, erro_)) {
            return false;
        }
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);
        outQuery = QSqlQuery(db);
        outQuery.setForwardOnly(true);
        outQuery.prepare(
            QStringLiteral("SELECT * FROM %1%2%3")
                .arg(citarIdentificadorSql(req.tabela), clausulas.whereSql, clausulas.orderSql));
        for (const QVariant& p : clausulas.parametros) {
            outQuery.addBindValue(p);
        }
        if (!outQuery.exec()) {
            erro_ = outQuery.lastError().text();
            return false;
        }
        preencherNomesColunas(outQuery, colunasOut);
        return true;
    }

    bool CatalogoSqlite::abrirConsultaStreaming(const ConsultaPagina& req, QSqlQuery& outQuery,
                                                QStringList* colunasOut) {
        if (!aberto()) {
            erro_ = QStringLiteral("Nenhum banco aberto");
            return false;
        }
        const auto esquema = esquemaTabela(req.tabela);
        if (!esquema) {
            return false;
        }
        return abrirConsultaComEsquema(req, *esquema, outQuery, colunasOut);
    }

    bool CatalogoSqlite::abrirSqlStreaming(const QString& sql, QSqlQuery& outQuery,
                                           QStringList* colunasOut) {
        if (!aberto()) {
            erro_ = QStringLiteral("Nenhum banco aberto");
            return false;
        }
        QString motivo;
        if (!ehConsultaSomenteLeitura(sql, &motivo)) {
            erro_ = motivo;
            return false;
        }
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);
        outQuery = QSqlQuery(db);
        outQuery.setForwardOnly(true);
        if (!outQuery.exec(sql)) {
            erro_ = outQuery.lastError().text();
            return false;
        }
        preencherNomesColunas(outQuery, colunasOut);
        return true;
    }

    bool CatalogoSqlite::abrirVarreduraTabela(const QString& tabela, QSqlQuery& outQuery,
                                              QList<ColunaEsquema>* esquemaOut) {
        if (!aberto()) {
            erro_ = QStringLiteral("Nenhum banco aberto");
            return false;
        }
        const auto esquema = esquemaTabela(tabela);
        if (!esquema) {
            return false;
        }
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);
        outQuery = QSqlQuery(db);
        outQuery.setForwardOnly(true);
        if (!outQuery.exec(
                QStringLiteral("SELECT * FROM %1").arg(citarIdentificadorSql(tabela)))) {
            erro_ = outQuery.lastError().text();
            return false;
        }
        if (esquemaOut) {
            *esquemaOut = *esquema;
        }
        return true;
    }

} // namespace mdb2sql
