#include "infra/CatalogoSqlite.h"

#include <QAtomicInt>
#include <QFileInfo>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>

#include <algorithm>

namespace mdb2sql {

    namespace {

        QAtomicInt contadorConexoes;

        QString escaparLike(const QString& termo) {
            QString out;
            out.reserve(termo.size() + 8);
            for (const QChar ch : termo) {
                if (ch == QLatin1Char('\\') || ch == QLatin1Char('%') || ch == QLatin1Char('_')) {
                    out.append(QLatin1Char('\\'));
                }
                out.append(ch);
            }
            return out;
        }

        int limitarTamanho(int valor, int padrao) {
            if (valor <= 0) {
                return padrao;
            }
            return std::clamp(valor, kLimiteLinhasMinimo, kLimiteLinhasMaximo);
        }

        struct ClausulasTabela {
            QString whereSql;
            QString orderSql;
            QVariantList parametros;
        };

        bool montarClausulasTabela(const ConsultaPagina& req, const QList<ColunaEsquema>& esquema,
                                   ClausulasTabela& out, QString& erroOut) {
            QSet<QString> colunasValidas;
            for (const ColunaEsquema& col : esquema) {
                colunasValidas.insert(col.nome);
            }
            if (!req.colunaOrdem.isEmpty() && !colunasValidas.contains(req.colunaOrdem)) {
                erroOut = QStringLiteral("Coluna de ordenacao invalida: %1").arg(req.colunaOrdem);
                return false;
            }
            for (const FiltroValor& filtro : req.filtros) {
                if (!colunasValidas.contains(filtro.coluna)) {
                    erroOut = QStringLiteral("Coluna de filtro invalida: %1").arg(filtro.coluna);
                    return false;
                }
            }

            QStringList condicoes;
            for (const FiltroValor& filtro : req.filtros) {
                const QString colCitada = citarIdentificadorSql(filtro.coluna);
                if (filtro.ehNulo) {
                    condicoes.append(QStringLiteral("%1 IS NULL").arg(colCitada));
                } else {
                    condicoes.append(QStringLiteral("%1 = ?").arg(colCitada));
                    out.parametros.append(filtro.valor);
                }
            }

            const QStringList palavras =
                req.busca.trimmed().split(QStringLiteral(" "), Qt::SkipEmptyParts);
            if (!palavras.isEmpty() && !esquema.isEmpty()) {
                for (const QString& palavra : palavras) {
                    QStringList porColuna;
                    const QString padrao = QStringLiteral("%%1%").arg(escaparLike(palavra));
                    for (const ColunaEsquema& col : esquema) {
                        const QString c = citarIdentificadorSql(col.nome);
                        porColuna.append(
                            QStringLiteral("(typeof(%1) != 'blob' AND COALESCE(CAST(%1 AS TEXT), '') "
                                           "LIKE ? ESCAPE '\\')")
                                .arg(c));
                        out.parametros.append(padrao);
                    }
                    condicoes.append(
                        QStringLiteral("(%1)").arg(porColuna.join(QStringLiteral(" OR "))));
                }
            }

            out.whereSql = condicoes.isEmpty()
                               ? QString()
                               : QStringLiteral(" WHERE %1")
                                     .arg(condicoes.join(QStringLiteral(" AND ")));

            if (!req.colunaOrdem.isEmpty()) {
                const QString c = citarIdentificadorSql(req.colunaOrdem);
                const QString dir = req.ordemDesc ? QStringLiteral("DESC") : QStringLiteral("ASC");
                out.orderSql = QStringLiteral(" ORDER BY (%1 IS NULL) ASC, %1 %2").arg(c, dir);
            }
            return true;
        }

    } // namespace

    CatalogoSqlite::CatalogoSqlite() = default;

    CatalogoSqlite::~CatalogoSqlite() {
        fechar();
    }

    bool CatalogoSqlite::abrir(const QString& caminho) {
        erro_.clear();
        const QFileInfo info(caminho);
        if (!info.exists() || !info.isFile()) {
            erro_ = QStringLiteral("Arquivo nao encontrado: %1").arg(caminho);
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
            QStringLiteral("SELECT name, type, \"notnull\", pk FROM pragma_table_info(?)"));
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
            // Broken view or nonexistent table: probe with LIMIT 0 to get real SQLite error.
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
        if (!montarClausulasTabela(req, *esquema, clausulas, erro_)) {
            return std::nullopt;
        }

        const int limite = limitarTamanho(req.limite, 100);
        const qint64 deslocamento = std::max<qint64>(0, req.deslocamento);
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);

        // 1. Filtered row count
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

        // 2. Page query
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

        const QSqlRecord rec = qDados.record();
        for (int i = 0; i < rec.count(); ++i) {
            const QString nomeCol = rec.fieldName(i);
            pagina.colunas.append(nomeCol);
            bool num = false;
            for (const ColunaEsquema& c : *esquema) {
                if (c.nome == nomeCol) {
                    num = c.ehNumerica;
                    break;
                }
            }
            pagina.ehNumerica.append(num);
        }
        while (qDados.next()) {
            QVariantList linha;
            linha.reserve(rec.count());
            for (int i = 0; i < rec.count(); ++i) {
                linha.append(qDados.value(i));
            }
            pagina.linhas.append(std::move(linha));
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
        const int maxLinhas = limitarTamanho(limite, 1000);
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);
        QSqlQuery consulta(db);
        consulta.setForwardOnly(true);
        if (!consulta.exec(sql)) {
            erro_ = consulta.lastError().text();
            return std::nullopt;
        }

        PaginaDados pagina;
        const QSqlRecord rec = consulta.record();
        for (int i = 0; i < rec.count(); ++i) {
            pagina.colunas.append(rec.fieldName(i));
            pagina.ehNumerica.append(false);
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
                if (lidas == 0 && (v.typeId() == QMetaType::Int || v.typeId() == QMetaType::LongLong ||
                                   v.typeId() == QMetaType::Double)) {
                    pagina.ehNumerica[i] = true;
                }
                linha.append(v);
            }
            pagina.linhas.append(std::move(linha));
            ++lidas;
        }
        pagina.totalFiltrado = pagina.linhas.size();
        return pagina;
    }

    namespace {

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

    } // namespace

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
        ClausulasTabela clausulas;
        if (!montarClausulasTabela(req, *esquema, clausulas, erro_)) {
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
