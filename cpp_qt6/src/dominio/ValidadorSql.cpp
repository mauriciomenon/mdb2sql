#include "dominio/ValidadorSql.h"

#include "dominio/Idioma.h"

#include <QList>
#include <QSet>

#include <utility>

namespace mdb2sql {

    namespace {

        struct TokenSql {
            QString texto;
            bool simbolo = false;
            bool citado = false;
            qsizetype posicao = 0; // of the symbols, in the text
        };

        void definirMotivo(QString* motivo, const QString& texto) {
            if (motivo) {
                *motivo = texto;
            }
        }

        bool ehIdentChar(QChar ch) {
            return ch.isLetterOrNumber() || ch == QLatin1Char('_');
        }

        void pularComentarioLinha(const QString& sql, qsizetype& i) {
            i += 2;
            while (i < sql.size() && sql.at(i) != QLatin1Char('\n')) {
                ++i;
            }
        }

        bool pularComentarioBloco(const QString& sql, qsizetype& i, QString* motivo) {
            const qsizetype n = sql.size();
            i += 2;
            while (i + 1 < n) {
                if (sql.at(i) == QLatin1Char('*') && sql.at(i + 1) == QLatin1Char('/')) {
                    i += 2;
                    return true;
                }
                ++i;
            }
            definirMotivo(motivo, t("error.sql_comment"));
            return false;
        }

        bool consumirBlobHex(const QString& sql, qsizetype& i, QList<TokenSql>& tokens,
                             QString* motivo) {
            const qsizetype n = sql.size();
            i += 2;
            while (i < n) {
                if (sql.at(i) == QLatin1Char('\'')) {
                    ++i;
                    tokens.append({QStringLiteral("<BLOB>"), false});
                    return true;
                }
                ++i;
            }
            definirMotivo(motivo, t("error.sql_hex"));
            return false;
        }

        bool consumirDelimitado(const QString& sql, qsizetype& i, QList<TokenSql>& tokens,
                                QString* motivo) {
            const qsizetype n = sql.size();
            const QChar delim = sql.at(i);
            const bool ehIdentCitado = (delim == QLatin1Char('"') || delim == QLatin1Char('`'));
            ++i;
            QString conteudo;
            while (i < n) {
                if (sql.at(i) == delim) {
                    if (i + 1 < n && sql.at(i + 1) == delim) {
                        if (ehIdentCitado) {
                            conteudo.append(delim);
                        }
                        i += 2;
                        continue;
                    }
                    ++i;
                    tokens.append({ehIdentCitado ? conteudo.toUpper() : QStringLiteral("<QUOTED>"),
                                   false, true});
                    return true;
                }
                if (ehIdentCitado) {
                    conteudo.append(sql.at(i));
                }
                ++i;
            }
            definirMotivo(motivo, t("error.sql_quote"));
            return false;
        }

        bool consumirColchetes(const QString& sql, qsizetype& i, QList<TokenSql>& tokens,
                               QString* motivo) {
            const qsizetype n = sql.size();
            ++i;
            QString conteudo;
            while (i < n) {
                if (sql.at(i) == QLatin1Char(']')) {
                    if (i + 1 < n && sql.at(i + 1) == QLatin1Char(']')) {
                        conteudo.append(QLatin1Char(']'));
                        i += 2;
                        continue;
                    }
                    ++i;
                    tokens.append({conteudo.toUpper(), false, true});
                    return true;
                }
                conteudo.append(sql.at(i));
                ++i;
            }
            definirMotivo(motivo, t("error.sql_bracket"));
            return false;
        }

        bool consumirDollarQuote(const QString& sql, qsizetype& i, QList<TokenSql>& tokens,
                                 QString* motivo) {
            const qsizetype n = sql.size();
            qsizetype j = i + 1;
            while (j < n && (ehIdentChar(sql.at(j)))) {
                ++j;
            }
            if (j >= n || sql.at(j) != QLatin1Char('$')) {
                return false;
            }
            const QString tag = sql.mid(i, j - i + 1);
            const qsizetype fim = sql.indexOf(tag, j + 1);
            if (fim < 0) {
                definirMotivo(motivo, t("error.sql_dollar"));
                i = n;
                return false;
            }
            i = fim + tag.size();
            tokens.append({QStringLiteral("<QUOTED>"), false, true});
            return true;
        }

        void consumirIdentificador(const QString& sql, qsizetype& i, QList<TokenSql>& tokens) {
            const qsizetype inicio = i;
            while (i < sql.size() && ehIdentChar(sql.at(i))) {
                ++i;
            }
            tokens.append({sql.mid(inicio, i - inicio).toUpper(), false});
        }

        bool ehInicioComentarioLinha(const QString& sql, qsizetype i) {
            return sql.at(i) == QLatin1Char('-') && i + 1 < sql.size() &&
                   sql.at(i + 1) == QLatin1Char('-');
        }

        bool ehInicioComentarioBloco(const QString& sql, qsizetype i) {
            return sql.at(i) == QLatin1Char('/') && i + 1 < sql.size() &&
                   sql.at(i + 1) == QLatin1Char('*');
        }

        bool ehInicioBlobHex(const QString& sql, qsizetype i) {
            const QChar c = sql.at(i);
            return (c == QLatin1Char('X') || c == QLatin1Char('x')) && i + 1 < sql.size() &&
                   sql.at(i + 1) == QLatin1Char('\'');
        }

        bool ehDelimitadorTexto(QChar c) {
            return c == QLatin1Char('\'') || c == QLatin1Char('"') || c == QLatin1Char('`');
        }

        bool tokenizarSql(const QString& sql, DialetoSql dialeto, QList<TokenSql>& tokens, QString* motivo) {
            const qsizetype n = sql.size();
            qsizetype i = 0;
            while (i < n) {
                const QChar c = sql.at(i);
                if (c.isSpace()) {
                    ++i;
                } else if (ehInicioComentarioLinha(sql, i)) {
                    pularComentarioLinha(sql, i);
                } else if (ehInicioComentarioBloco(sql, i)) {
                    if (!pularComentarioBloco(sql, i, motivo)) {
                        return false;
                    }
                } else if (ehInicioBlobHex(sql, i)) {
                    if (!consumirBlobHex(sql, i, tokens, motivo)) {
                        return false;
                    }
                } else if (ehDelimitadorTexto(c)) {
                    if (!consumirDelimitado(sql, i, tokens, motivo)) {
                        return false;
                    }
                } else if (c == QLatin1Char('$')) {
                    const qsizetype antes = i;
                    if (!consumirDollarQuote(sql, i, tokens, motivo)) {
                        if (i != antes) {
                            return false;
                        }
                        tokens.append({QString(c), true, false});
                        ++i;
                    }
                } else if (c == QLatin1Char('[') && dialeto == DialetoSql::Sqlite) { // a name; in DuckDB, a list with any expression
                    if (!consumirColchetes(sql, i, tokens, motivo)) {
                        return false;
                    }
                } else if (ehIdentChar(c)) {
                    consumirIdentificador(sql, i, tokens);
                } else {
                    tokens.append({QString(c), true, false, i});
                    ++i;
                }
            }
            return true;
        }

        const QSet<QString>& pragmasSomenteLeituraSqlite() {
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

        const QSet<QString>& pragmasSomenteLeituraDuckDb() {
            static const QSet<QString> permitidos = {
                QStringLiteral("TABLE_INFO"), QStringLiteral("SHOW_TABLES"),
                QStringLiteral("DATABASE_LIST"), QStringLiteral("VERSION"),
                QStringLiteral("FUNCTIONS"), QStringLiteral("COLLATIONS"),
                QStringLiteral("STORAGE_INFO"),
            };
            return permitidos;
        }

        const QSet<QString>& verbosEscrita() {
            static const QSet<QString> proibidos = {
                QStringLiteral("INSERT"),    QStringLiteral("UPDATE"),  QStringLiteral("DELETE"),
                QStringLiteral("REPLACE"),   QStringLiteral("DROP"),    QStringLiteral("ALTER"),
                QStringLiteral("CREATE"),    QStringLiteral("VACUUM"),  QStringLiteral("ATTACH"),
                QStringLiteral("DETACH"),    QStringLiteral("REINDEX"), QStringLiteral("ANALYZE"),
                QStringLiteral("BEGIN"),     QStringLiteral("COMMIT"),  QStringLiteral("ROLLBACK"),
                QStringLiteral("SAVEPOINT"), QStringLiteral("RELEASE"), QStringLiteral("COPY"),
                QStringLiteral("EXPORT"),    QStringLiteral("IMPORT"),  QStringLiteral("LOAD"),
                QStringLiteral("INSTALL"),   QStringLiteral("SET"),     QStringLiteral("CALL"),
            };
            return proibidos;
        }

        bool ehListaColunasCte(const QList<TokenSql>& tokens, qsizetype idxAbre) {
            // In `WITH cte(col1, col2) AS (...)`, '(' is preceded by CTE name (non-symbol, not AS/MATERIALIZED)
            // and its matching ')' is immediately followed by `AS`.
            if (idxAbre <= 0 || tokens.at(idxAbre - 1).simbolo) {
                return false;
            }
            const QString& antes = tokens.at(idxAbre - 1).texto;
            if (antes == QStringLiteral("AS") || antes == QStringLiteral("MATERIALIZED")) {
                return false;
            }
            int d = 0;
            for (qsizetype j = idxAbre; j < tokens.size(); ++j) {
                const TokenSql& t = tokens.at(j);
                if (t.simbolo) {
                    if (t.texto == QStringLiteral("(")) {
                        ++d;
                    } else if (t.texto == QStringLiteral(")")) {
                        --d;
                        if (d == 0) {
                            return j + 1 < tokens.size() && !tokens.at(j + 1).simbolo &&
                                   !tokens.at(j + 1).citado &&
                                   tokens.at(j + 1).texto == QStringLiteral("AS");
                        }
                    }
                }
            }
            return false;
        }

        bool validarWith(const QList<TokenSql>& tokens, qsizetype inicio, QString* motivo) {
            const auto& proibidos = verbosEscrita();
            int prof = 0;
            int profListaColunas = -1;
            QList<int> profsWith = {0};
            for (qsizetype i = inicio; i < tokens.size(); ++i) {
                const TokenSql& tok = tokens.at(i);
                if (tok.simbolo) {
                    if (tok.texto == QStringLiteral("(")) {
                        if (profListaColunas < 0 && ehListaColunasCte(tokens, i)) {
                            profListaColunas = prof + 1;
                        }
                        ++prof;
                    } else if (tok.texto == QStringLiteral(")") && prof > 0) {
                        if (prof == profListaColunas) {
                            profListaColunas = -1;
                        }
                        while (!profsWith.isEmpty() && profsWith.last() == prof) {
                            profsWith.removeLast();
                        }
                        --prof;
                    }
                    continue;
                }
                if (profListaColunas >= 0) {
                    continue;
                }
                if (!tok.citado && tok.texto == QStringLiteral("WITH") && i > inicio) {
                    if (profsWith.isEmpty() || profsWith.last() != prof) {
                        profsWith.append(prof);
                    }
                }
                if (tok.citado || !proibidos.contains(tok.texto)) {
                    continue;
                }
                // Reject write verbs at statement start, right after '(' or ';', or right after ')'
                // at any depth currently belonging to a WITH clause (catches nested writable CTEs).
                bool posicaoComando = (i == inicio);
                if (!posicaoComando && i > 0) {
                    const TokenSql& ant = tokens.at(i - 1);
                    const bool fechaCte =
                        ant.simbolo && ant.texto == QStringLiteral(")") &&
                        !profsWith.isEmpty() && profsWith.last() == prof;
                    if ((ant.simbolo &&
                         (ant.texto == QStringLiteral("(") || ant.texto == QStringLiteral(";"))) ||
                        fechaCte) {
                        posicaoComando = true;
                    }
                }
                if (!posicaoComando) {
                    continue;
                }
                // Allow read-only scalar REPLACE(...) calls inside expressions.
                const bool chamadaFuncao = (i + 1 < tokens.size() && tokens.at(i + 1).simbolo &&
                                            tokens.at(i + 1).texto == QStringLiteral("("));
                if (tok.texto == QStringLiteral("REPLACE") && chamadaFuncao) {
                    continue;
                }
                definirMotivo(
                    motivo,
                    t("error.sql_command")
                        .arg(tok.texto));
                return false;
            }
            return true;
        }

        bool ehFuncaoComEfeitoColateral(const QString& nome, DialetoSql dialeto) {
            static const QSet<QString> sqliteProibidas = {
                QStringLiteral("WRITEFILE"),
                QStringLiteral("EDIT"),
                QStringLiteral("FTS3_TOKENIZER"),
                QStringLiteral("LOAD_EXTENSION"),
            };
            if (sqliteProibidas.contains(nome)) {
                return true;
            }
            if (dialeto != DialetoSql::DuckDb) {
                return false;
            }
            static const QSet<QString> duckProibidas = {
                QStringLiteral("QUERY"),
                QStringLiteral("QUERY_TABLE"),
                QStringLiteral("COPY_DATABASE"),
                QStringLiteral("ATTACH_DATABASE"),
                QStringLiteral("LOAD_AWS_CREDENTIALS"),
                QStringLiteral("SET_SETTING"),
                QStringLiteral("CHECKPOINT"),
                QStringLiteral("FORCE_CHECKPOINT"),
                QStringLiteral("ENABLE_LOGGING"),
                QStringLiteral("DISABLE_LOGGING"),
                QStringLiteral("ENABLE_PROFILING"),
                QStringLiteral("DISABLE_PROFILING"),
                QStringLiteral("TRUNCATE_DUCKDB_LOGS"),
            };
            return duckProibidas.contains(nome) || nome.endsWith(QStringLiteral("_ATTACH")) ||
                   nome.endsWith(QStringLiteral("_EXECUTE")) ||
                   nome.endsWith(QStringLiteral("_QUERY")) || nome.contains(QStringLiteral("EXTERNAL_RESOURCE"));
        }

        bool validarPragma(const QList<TokenSql>& tokens, qsizetype inicio, DialetoSql dialeto,
                           QString* motivo) {
            if (inicio + 1 >= tokens.size() || tokens.at(inicio + 1).simbolo) {
                definirMotivo(motivo, t("error.pragma"));
                return false;
            }
            for (qsizetype i = inicio; i < tokens.size(); ++i) {
                if (tokens.at(i).simbolo && tokens.at(i).texto == QStringLiteral("=")) {
                    definirMotivo(motivo, t("error.pragma_write"));
                    return false;
                }
            }
            qsizetype idxNome = inicio + 1;
            if (inicio + 3 < tokens.size() && tokens.at(inicio + 2).simbolo &&
                tokens.at(inicio + 2).texto == QStringLiteral(".")) {
                idxNome = inicio + 3;
            }
            const QString& nomePragma = tokens.at(idxNome).texto;
            const auto& permitidos = (dialeto == DialetoSql::DuckDb)
                                         ? pragmasSomenteLeituraDuckDb()
                                         : pragmasSomenteLeituraSqlite();
            if (!permitidos.contains(nomePragma)) {
                definirMotivo(
                    motivo,
                    t("error.pragma_list")
                        .arg(nomePragma));
                return false;
            }
            const bool aceitaArg = nomePragma.endsWith(QStringLiteral("_INFO")) ||
                                   nomePragma.endsWith(QStringLiteral("_XINFO")) ||
                                   nomePragma.endsWith(QStringLiteral("_LIST"));
            if (!aceitaArg && tokens.size() > idxNome + 1) {
                definirMotivo(
                    motivo,
                    t("error.pragma_argument").arg(nomePragma));
                return false;
            }
            return true;
        }

        bool validarTokensLeitura(const QList<TokenSql>& tokens, qsizetype inicio,
                                  DialetoSql dialeto, QString* motivo) {
            if (inicio >= tokens.size()) {
                definirMotivo(motivo, t("error.sql_incomplete"));
                return false;
            }
            const TokenSql& primeiroTok = tokens.at(inicio);
            if (dialeto == DialetoSql::DuckDb && primeiroTok.simbolo && primeiroTok.texto == QStringLiteral("(")) {
                return validarTokensLeitura(tokens, inicio + 1, dialeto, motivo); // (SELECT ...) UNION (SELECT ...)
            }
            if (primeiroTok.simbolo || primeiroTok.citado) {
                definirMotivo(
                    motivo,
                    t("error.sql_only_read"));
                return false;
            }
            const QString& primeiro = primeiroTok.texto;
            if (primeiro == QStringLiteral("SELECT")) {
                return true;
            }
            if (primeiro == QStringLiteral("WITH")) {
                return validarWith(tokens, inicio, motivo);
            }
            if (primeiro == QStringLiteral("EXPLAIN")) {
                qsizetype prox = inicio + 1;
                if (prox < tokens.size() && tokens.at(prox).texto == QStringLiteral("ANALYZE")) {
                    definirMotivo(motivo, t("error.explain_analyze"));
                    return false;
                }
                if (prox + 1 < tokens.size() &&
                    tokens.at(prox).texto == QStringLiteral("QUERY") &&
                    tokens.at(prox + 1).texto == QStringLiteral("PLAN")) {
                    prox += 2;
                } else if (prox < tokens.size() && tokens.at(prox).simbolo &&
                           tokens.at(prox).texto == QStringLiteral("(")) {
                    // EXPLAIN (FORMAT JSON) SELECT...: only words and commas, and ANALYZE stays refused.
                    for (++prox; prox < tokens.size() && !tokens.at(prox).simbolo; ++prox) {
                        if (tokens.at(prox).texto.startsWith(QStringLiteral("ANALY"))) {
                            definirMotivo(motivo, t("error.explain_analyze"));
                            return false;
                        }
                        if (prox + 1 < tokens.size() &&
                            tokens.at(prox + 1).texto == QStringLiteral(",")) {
                            ++prox;
                        }
                    }
                    if (prox < tokens.size() && tokens.at(prox).texto == QStringLiteral(")")) {
                        ++prox;
                    }
                }
                return validarTokensLeitura(tokens, prox, dialeto, motivo);
            }
            if (primeiro == QStringLiteral("PRAGMA")) {
                return validarPragma(tokens, inicio, dialeto, motivo);
            }
            static const QSet<QString> soNoDuckDb = {
                QStringLiteral("SHOW"),   QStringLiteral("DESCRIBE"), QStringLiteral("FROM"),  QStringLiteral("SUMMARIZE"),
                QStringLiteral("VALUES"), QStringLiteral("PIVOT"),    QStringLiteral("TABLE"),
            };
            if (dialeto == DialetoSql::DuckDb && soNoDuckDb.contains(primeiro)) {
                return true;
            }
            definirMotivo(
                motivo,
                t("error.sql_only_read"));
            return false;
        }

    } // namespace

    bool ehConsultaSomenteLeitura(const QString& sql, QString* motivo, DialetoSql dialeto) {
        QList<TokenSql> tokens;
        if (!tokenizarSql(sql, dialeto, tokens, motivo)) {
            return false;
        }
        while (!tokens.isEmpty() && tokens.last().simbolo &&
               tokens.last().texto == QStringLiteral(";")) {
            tokens.removeLast();
        }
        if (tokens.isEmpty()) {
            definirMotivo(motivo, t("error.sql_empty"));
            return false;
        }
        for (qsizetype i = 0; i < tokens.size(); ++i) {
            const TokenSql& tok = tokens.at(i);
            if (tok.simbolo && tok.texto == QStringLiteral(";")) {
                definirMotivo(motivo,
                              t("error.sql_single"));
                return false;
            }
            if (!tok.simbolo && i + 1 < tokens.size() && tokens.at(i + 1).simbolo &&
                tokens.at(i + 1).texto == QStringLiteral("(") &&
                ehFuncaoComEfeitoColateral(tok.texto, dialeto)) {
                definirMotivo(motivo,
                              t("error.sql_function")
                                  .arg(tok.texto));
                return false;
            }
        }
        return validarTokensLeitura(tokens, 0, dialeto, motivo);
    }

    QStringList separarInstrucoes(const QString& sql, DialetoSql dialeto) {
        QList<TokenSql> tokens;
        if (!tokenizarSql(sql, dialeto, tokens, nullptr)) {
            return {sql};
        }
        QStringList instrucoes;
        qsizetype inicio = 0;
        bool vazia = true;
        for (const TokenSql& tok : std::as_const(tokens)) {
            if (!tok.simbolo || tok.texto != QStringLiteral(";")) {
                vazia = false;
                continue;
            }
            if (!std::exchange(vazia, true)) {
                instrucoes.append(sql.sliced(inicio, tok.posicao - inicio).trimmed());
            }
            inicio = tok.posicao + 1;
        }
        if (!vazia) {
            instrucoes.append(sql.sliced(inicio).trimmed());
        }
        return instrucoes;
    }

} // namespace mdb2sql
