#include "infra/CatalogoSqlite.h"

#include <QAtomicInt>
#include <QFileInfo>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>

#include <algorithm>
#include <cmath>

namespace mdb2sql {

    namespace {

        constexpr int limiteMinimo = 1;
        constexpr int limiteMaximo = 10000;

        QAtomicInt contadorConexoes;

        QString citar(const QString& identificador) {
            QString texto = identificador;
            texto.replace(QLatin1Char('"'), QStringLiteral("\"\""));
            return QStringLiteral("\"%1\"").arg(texto);
        }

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
            return std::clamp(valor, limiteMinimo, limiteMaximo);
        }

        struct TokenSql {
            QString texto;
            bool simbolo = false;
        };

        bool ehIdentChar(QChar ch) {
            return ch.isLetterOrNumber() || ch == QLatin1Char('_');
        }

        // Tokenizes SQL outside comments and literals; returns false on unterminated literal/comment.
        bool tokenizarSql(const QString& sql, QList<TokenSql>& tokens, QString* motivo) {
            const qsizetype n = sql.size();
            qsizetype i = 0;
            while (i < n) {
                const QChar c = sql.at(i);
                if (c.isSpace()) {
                    ++i;
                    continue;
                }
                // Line comment --
                if (c == QLatin1Char('-') && i + 1 < n && sql.at(i + 1) == QLatin1Char('-')) {
                    i += 2;
                    while (i < n && sql.at(i) != QLatin1Char('\n')) {
                        ++i;
                    }
                    continue;
                }
                // Block comment /* ... */
                if (c == QLatin1Char('/') && i + 1 < n && sql.at(i + 1) == QLatin1Char('*')) {
                    i += 2;
                    bool fechou = false;
                    while (i + 1 < n) {
                        if (sql.at(i) == QLatin1Char('*') && sql.at(i + 1) == QLatin1Char('/')) {
                            i += 2;
                            fechou = true;
                            break;
                        }
                        ++i;
                    }
                    if (!fechou) {
                        if (motivo) {
                            *motivo = QStringLiteral("Comentario de bloco SQL nao fechado.");
                        }
                        return false;
                    }
                    continue;
                }
                // Blob literal X'...' / x'...'
                if ((c == QLatin1Char('X') || c == QLatin1Char('x')) && i + 1 < n &&
                    sql.at(i + 1) == QLatin1Char('\'')) {
                    i += 2;
                    bool fechou = false;
                    while (i < n) {
                        if (sql.at(i) == QLatin1Char('\'')) {
                            ++i;
                            fechou = true;
                            break;
                        }
                        ++i;
                    }
                    if (!fechou) {
                        if (motivo) {
                            *motivo = QStringLiteral("Literal hexadecimal nao fechado.");
                        }
                        return false;
                    }
                    tokens.append({QStringLiteral("<BLOB>"), false});
                    continue;
                }
                // Quoted strings / identifiers: '...', "...", `...`
                if (c == QLatin1Char('\'') || c == QLatin1Char('"') || c == QLatin1Char('`')) {
                    const QChar delim = c;
                    ++i;
                    bool fechou = false;
                    while (i < n) {
                        if (sql.at(i) == delim) {
                            if (i + 1 < n && sql.at(i + 1) == delim) {
                                i += 2;
                                continue;
                            }
                            ++i;
                            fechou = true;
                            break;
                        }
                        ++i;
                    }
                    if (!fechou) {
                        if (motivo) {
                            *motivo = QStringLiteral("Texto ou identificador SQL nao fechado.");
                        }
                        return false;
                    }
                    tokens.append({QStringLiteral("<QUOTED>"), false});
                    continue;
                }
                // Bracketed identifier [...]
                if (c == QLatin1Char('[')) {
                    ++i;
                    bool fechou = false;
                    while (i < n) {
                        if (sql.at(i) == QLatin1Char(']')) {
                            ++i;
                            fechou = true;
                            break;
                        }
                        ++i;
                    }
                    if (!fechou) {
                        if (motivo) {
                            *motivo = QStringLiteral("Identificador [...] nao fechado.");
                        }
                        return false;
                    }
                    tokens.append({QStringLiteral("<QUOTED>"), false});
                    continue;
                }
                if (ehIdentChar(c)) {
                    const qsizetype inicio = i;
                    while (i < n && ehIdentChar(sql.at(i))) {
                        ++i;
                    }
                    tokens.append({sql.mid(inicio, i - inicio).toUpper(), false});
                    continue;
                }
                tokens.append({QString(c), true});
                ++i;
            }
            return true;
        }

        const QSet<QString>& pragmasSomenteLeitura() {
            static const QSet<QString> permitidos = {
                QStringLiteral("TABLE_INFO"),      QStringLiteral("TABLE_XINFO"),
                QStringLiteral("TABLE_LIST"),      QStringLiteral("INDEX_LIST"),
                QStringLiteral("INDEX_INFO"),      QStringLiteral("INDEX_XINFO"),
                QStringLiteral("FOREIGN_KEY_LIST"), QStringLiteral("DATABASE_LIST"),
                QStringLiteral("COMPILE_OPTIONS"), QStringLiteral("ENCODING"),
                QStringLiteral("PAGE_SIZE"),       QStringLiteral("PAGE_COUNT"),
                QStringLiteral("FREELIST_COUNT"),  QStringLiteral("JOURNAL_MODE"),
                QStringLiteral("USER_VERSION"),    QStringLiteral("SCHEMA_VERSION"),
                QStringLiteral("APPLICATION_ID"),  QStringLiteral("INTEGRITY_CHECK"),
                QStringLiteral("QUICK_CHECK"),     QStringLiteral("QUERY_ONLY"),
                QStringLiteral("COLLATION_LIST"),  QStringLiteral("FUNCTION_LIST"),
            };
            return permitidos;
        }

        const QSet<QString>& verbosEscrita() {
            static const QSet<QString> proibidos = {
                QStringLiteral("INSERT"), QStringLiteral("UPDATE"), QStringLiteral("DELETE"),
                QStringLiteral("REPLACE"), QStringLiteral("DROP"),  QStringLiteral("ALTER"),
                QStringLiteral("CREATE"), QStringLiteral("VACUUM"), QStringLiteral("ATTACH"),
                QStringLiteral("DETACH"), QStringLiteral("REINDEX"), QStringLiteral("ANALYZE"),
                QStringLiteral("BEGIN"),  QStringLiteral("COMMIT"), QStringLiteral("ROLLBACK"),
                QStringLiteral("SAVEPOINT"), QStringLiteral("RELEASE"),
            };
            return proibidos;
        }

        bool validarTokensLeitura(const QList<TokenSql>& tokens, qsizetype inicio,
                                  QString* motivo) {
            if (inicio >= tokens.size()) {
                if (motivo) {
                    *motivo = QStringLiteral("Consulta SQL incompleta.");
                }
                return false;
            }
            const QString& primeiro = tokens.at(inicio).texto;
            if (primeiro == QStringLiteral("SELECT")) {
                return true;
            }
            if (primeiro == QStringLiteral("WITH")) {
                for (qsizetype i = inicio; i < tokens.size(); ++i) {
                    const TokenSql& tok = tokens.at(i);
                    if (!tok.simbolo && verbosEscrita().contains(tok.texto)) {
                        if (motivo) {
                            *motivo = QStringLiteral("Aba SQL e somente leitura (comando %1 recusado).")
                                          .arg(tok.texto);
                        }
                        return false;
                    }
                }
                return true;
            }
            if (primeiro == QStringLiteral("EXPLAIN")) {
                qsizetype prox = inicio + 1;
                if (prox + 1 < tokens.size() &&
                    tokens.at(prox).texto == QStringLiteral("QUERY") &&
                    tokens.at(prox + 1).texto == QStringLiteral("PLAN")) {
                    prox += 2;
                }
                return validarTokensLeitura(tokens, prox, motivo);
            }
            if (primeiro == QStringLiteral("PRAGMA")) {
                if (inicio + 1 >= tokens.size() || tokens.at(inicio + 1).simbolo) {
                    if (motivo) {
                        *motivo = QStringLiteral("PRAGMA invalido.");
                    }
                    return false;
                }
                for (qsizetype i = inicio; i < tokens.size(); ++i) {
                    const TokenSql& tok = tokens.at(i);
                    if (tok.simbolo && tok.texto == QStringLiteral("=")) {
                        if (motivo) {
                            *motivo = QStringLiteral("PRAGMA de alteracao (=) nao e permitido.");
                        }
                        return false;
                    }
                }
                qsizetype idxNome = inicio + 1;
                if (inicio + 3 < tokens.size() && tokens.at(inicio + 2).simbolo &&
                    tokens.at(inicio + 2).texto == QStringLiteral(".")) {
                    idxNome = inicio + 3;
                }
                const QString& nomePragma = tokens.at(idxNome).texto;
                if (!pragmasSomenteLeitura().contains(nomePragma)) {
                    if (motivo) {
                        *motivo = QStringLiteral("PRAGMA '%1' nao esta na lista somente leitura.")
                                      .arg(nomePragma);
                    }
                    return false;
                }
                const bool aceitaArg = nomePragma.endsWith(QStringLiteral("_INFO")) ||
                                       nomePragma.endsWith(QStringLiteral("_XINFO")) ||
                                       nomePragma.endsWith(QStringLiteral("_LIST"));
                if (!aceitaArg && tokens.size() > idxNome + 1) {
                    if (motivo) {
                        *motivo = QStringLiteral("PRAGMA '%1' com argumento nao e permitido.")
                                      .arg(nomePragma);
                    }
                    return false;
                }
                return true;
            }
            if (motivo) {
                *motivo = QStringLiteral(
                    "Aba SQL e somente leitura: apenas SELECT, WITH, EXPLAIN e PRAGMA de leitura.");
            }
            return false;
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
                const QString colCitada = citar(filtro.coluna);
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
                        const QString c = citar(col.nome);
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
                const QString c = citar(req.colunaOrdem);
                const QString dir = req.ordemDesc ? QStringLiteral("DESC") : QStringLiteral("ASC");
                out.orderSql = QStringLiteral(" ORDER BY (%1 IS NULL) ASC, %1 %2").arg(c, dir);
            }
            return true;
        }

    } // namespace

    bool ehTipoNumerico(const QString& tipoDeclarado) {
        const QString up = tipoDeclarado.trimmed().toUpper();
        if (up.isEmpty()) {
            return false;
        }
        return up.contains(QStringLiteral("INT")) || up.contains(QStringLiteral("REAL")) ||
               up.contains(QStringLiteral("FLOA")) || up.contains(QStringLiteral("DOUB")) ||
               up.contains(QStringLiteral("NUM")) || up.contains(QStringLiteral("DEC"));
    }

    QString formatarEscalarSqlite(const QVariant& valor) {
        if (valor.typeId() == QMetaType::Double || valor.typeId() == QMetaType::Float) {
            const double d = valor.toDouble();
            if (std::isfinite(d) && std::floor(d) == d && std::abs(d) < 1e15) {
                return QString::number(static_cast<qint64>(d));
            }
            return QString::number(d, 'g', 15);
        }
        return valor.toString();
    }

    bool ehConsultaSomenteLeitura(const QString& sql, QString* motivo) {
        QList<TokenSql> tokens;
        if (!tokenizarSql(sql, tokens, motivo)) {
            return false;
        }
        // Drop optional trailing semicolons; reject any semicolon before the end.
        while (!tokens.isEmpty() && tokens.last().simbolo &&
               tokens.last().texto == QStringLiteral(";")) {
            tokens.removeLast();
        }
        if (tokens.isEmpty()) {
            if (motivo) {
                *motivo = QStringLiteral("Consulta SQL vazia.");
            }
            return false;
        }
        for (const TokenSql& tok : tokens) {
            if (tok.simbolo && tok.texto == QStringLiteral(";")) {
                if (motivo) {
                    *motivo = QStringLiteral("Apenas uma consulta SQL por vez e permitida.");
                }
                return false;
            }
        }
        return validarTokensLeitura(tokens, 0, motivo);
    }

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
        if (!contagem.exec(QStringLiteral("SELECT COUNT(*) FROM %1").arg(citar(nome))) ||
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
            if (!probe.exec(QStringLiteral("SELECT * FROM %1 LIMIT 0").arg(citar(nome)))) {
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
            qCount.prepare(
                QStringLiteral("SELECT COUNT(*) FROM %1%2").arg(citar(req.tabela), clausulas.whereSql));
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
        qDados.prepare(QStringLiteral("SELECT * FROM %1%2%3 LIMIT ? OFFSET ?")
                           .arg(citar(req.tabela), clausulas.whereSql, clausulas.orderSql));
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
        outQuery.prepare(QStringLiteral("SELECT * FROM %1%2%3")
                             .arg(citar(req.tabela), clausulas.whereSql, clausulas.orderSql));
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
        if (!outQuery.exec(QStringLiteral("SELECT * FROM %1").arg(citar(tabela)))) {
            erro_ = outQuery.lastError().text();
            return false;
        }
        if (esquemaOut) {
            *esquemaOut = *esquema;
        }
        return true;
    }

} // namespace mdb2sql
