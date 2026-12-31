#include "infra/Exportador.h"

#include "dominio/Formatacao.h"
#include "dominio/Idioma.h"
#include "infra/CatalogoSqlite.h"
#include "infra/ClausulasSql.h"
#include "infra/DuckDbApi.h"
#include "infra/EscritorXlsx.h"
#include "infra/GravadorSqlite.h"

#include <QAtomicInt>
#include <QByteArray>
#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTime>

#include <cmath>
#include <filesystem>
#include <limits>
#include <optional>
#include <system_error>
#include <utility>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace mdb2sql {

    namespace {

        constexpr qint64 kTamanhoBlocoCopia = 256 * 1024;
        constexpr qlonglong kMaxInteiroDoubleExato = 9007199254740992LL; // 2^53
        constexpr QChar kAspaDupla(char(0x22));
        constexpr QChar kBarraInvertida(char(0x5C));
        constexpr QChar kQuebraLf(char(0x0A));
        constexpr QChar kQuebraCr(char(0x0D));
        QAtomicInt contadorExportStaging;

        QString normalizarCaminho(const QString& caminho) {
            const QFileInfo info(caminho);
            QString canon = info.canonicalFilePath();
            if (canon.isEmpty()) {
                canon = QDir::cleanPath(info.absoluteFilePath());
            }
            return canon;
        }

        bool ehTokenInteiroAssinadoSql(const QString& tok) {
            return tok == QLatin1StringView("INT") || tok == QLatin1StringView("INTEGER") ||
                   tok == QLatin1StringView("BIGINT") || tok == QLatin1StringView("SMALLINT") ||
                   tok == QLatin1StringView("TINYINT") || tok == QLatin1StringView("MEDIUMINT") ||
                   tok == QLatin1StringView("INT2") || tok == QLatin1StringView("INT4") ||
                   tok == QLatin1StringView("INT8") || tok == QLatin1StringView("UINTEGER") ||
                   tok == QLatin1StringView("USMALLINT") || tok == QLatin1StringView("UTINYINT");
        }

        bool ehTipoInteiroAssinadoSql(const QString& tipo) {
            const QString up = tipo.trimmed().toUpper();
            QString tok;
            for (const QChar ch : up) {
                if (ch.isLetterOrNumber() || ch == QLatin1Char('_')) {
                    tok.append(ch);
                } else if (!tok.isEmpty()) {
                    if (ehTokenInteiroAssinadoSql(tok)) {
                        return true;
                    }
                    tok.clear();
                }
            }
            return ehTokenInteiroAssinadoSql(tok);
        }

        // Column streamed as exact text and turned into a 128-bit or DECIMAL type after the load, but
        // only when every value fits: DuckDB would round 123.456 into DECIMAL(10,2) without a word.
        struct PromocaoDuckDb {
            QString tipo; // "" = none
            int digitosInteiros = 0;
            int escala = 0;
        };

        // The type name is rebuilt from its numbers: a hostile SQLite declared type never reaches the DDL.
        PromocaoDuckDb promocaoParaTipo(const QString& tipoUp) {
            constexpr int kDigitosHugeint = 39;
            constexpr int kMaxPrecisao = 38;
            if (tipoUp == QLatin1StringView("HUGEINT") || tipoUp == QLatin1StringView("UHUGEINT")) {
                return {tipoUp, kDigitosHugeint, 0};
            }
            static const QRegularExpression re(
                QStringLiteral(R"(^(?:DECIMAL|NUMERIC)\(\s*(\d{1,2})\s*(?:,\s*(\d{1,2})\s*)?\)$)"));
            const QRegularExpressionMatch m = re.match(tipoUp);
            const int precisao = m.captured(1).toInt();
            const int escala = m.captured(2).toInt();
            if (!m.hasMatch() || precisao < 1 || precisao > kMaxPrecisao || escala > precisao) {
                return {};
            }
            return {QStringLiteral("DECIMAL(%1,%2)").arg(precisao).arg(escala), precisao - escala,
                    escala};
        }

        bool cabeNaPromocao(const QString& texto, const PromocaoDuckDb& promocao) {
            static const QRegularExpression re(QStringLiteral(R"(^(?=.*\d)[+-]?0*(\d*)(?:\.(\d*?)0*)?$)"));
            const QRegularExpressionMatch m = re.match(texto);
            return m.hasMatch() && m.captured(1).size() <= promocao.digitosInteiros &&
                   m.captured(2).size() <= promocao.escala;
        }

        // Type a column starts with; "" = decided by its first value.
        QString tipoInicialDuckDb(const QString& tipoDeclarado) {
            const QString t = tipoDeclarado.trimmed().toUpper();
            if (t.isEmpty() || t == QLatin1StringView("DECIMAL") || t == QLatin1StringView("NUMERIC")) {
                return {};
            }
            if (t == QLatin1StringView("UBIGINT")) {
                return QStringLiteral("UBIGINT");
            }
            if (!promocaoParaTipo(t).tipo.isEmpty() || t.contains(QLatin1Char(';'))) {
                return QStringLiteral("VARCHAR");
            }
            if (ehTipoBooleanoSqlite(t)) {
                return QStringLiteral("BOOLEAN");
            }
            if (ehTipoNumerico(t)) {
                return ehTipoInteiroAssinadoSql(t) ? QStringLiteral("BIGINT")
                                                   : QStringLiteral("DOUBLE");
            }
            static const QList<std::pair<QString, QString>> porTrecho = {
                {QStringLiteral("BLOB"), QStringLiteral("BLOB")},           {QStringLiteral("BYTEA"), QStringLiteral("BLOB")},
                {QStringLiteral("BINARY"), QStringLiteral("BLOB")},         {QStringLiteral("TIMESTAMP"), QStringLiteral("TIMESTAMP")},
                {QStringLiteral("DATETIME"), QStringLiteral("TIMESTAMP")},
            };
            for (const auto& [trecho, tipo] : porTrecho) {
                if (t.contains(trecho)) {
                    return tipo;
                }
            }
            return t == QLatin1StringView("DATE") || t == QLatin1StringView("TIME")
                       ? t
                       : QStringLiteral("VARCHAR");
        }

        QString tipoDoValorDuckDb(const QVariant& v) {
            static const QHash<int, QString> tipos = {
                {QMetaType::Bool, QStringLiteral("BOOLEAN")},     {QMetaType::Int, QStringLiteral("BIGINT")},
                {QMetaType::LongLong, QStringLiteral("BIGINT")},  {QMetaType::UInt, QStringLiteral("UBIGINT")},
                {QMetaType::ULongLong, QStringLiteral("UBIGINT")}, {QMetaType::Float, QStringLiteral("DOUBLE")},
                {QMetaType::Double, QStringLiteral("DOUBLE")},    {QMetaType::QByteArray, QStringLiteral("BLOB")},
            };
            return tipos.value(v.typeId(), QStringLiteral("VARCHAR"));
        }

        // SELECT a.*, b.* repeats names, and a table cannot: id, id_2, id_3 (as in the other stacks).
        QStringList nomesUnicosColunas(const QStringList& nomes) {
            QStringList unicos;
            QSet<QString> usados;
            for (const QString& nome : nomes) {
                const QString base = nome.isEmpty() ? QStringLiteral("coluna") : nome;
                QString candidato = base;
                for (int n = 2; usados.contains(candidato.toLower()); ++n) {
                    candidato = QStringLiteral("%1_%2").arg(base, QString::number(n));
                }
                usados.insert(candidato.toLower());
                unicos.append(candidato);
            }
            return unicos;
        }

        template <typename IntT>
        bool extrairInteiroExato(const QVariant& v, IntT& out) {
            const int tid = v.typeId();
            if (tid == QMetaType::Double || tid == QMetaType::Float ||
                tid == QMetaType::Bool || tid == QMetaType::QByteArray) {
                return false;
            }
            if constexpr (std::is_unsigned_v<IntT>) {
                if (tid == QMetaType::UInt || tid == QMetaType::ULongLong) {
                    out = v.toULongLong();
                    return true;
                }
                if (tid == QMetaType::Int || tid == QMetaType::LongLong) {
                    const qlonglong n = v.toLongLong();
                    if (n < 0) {
                        return false;
                    }
                    out = static_cast<qulonglong>(n);
                    return true;
                }
                bool ok = false;
                out = v.toString().toULongLong(&ok);
                return ok && QString::number(out) == v.toString(); // "0012" stays text
            } else {
                if (tid == QMetaType::Int || tid == QMetaType::LongLong) {
                    out = v.toLongLong();
                    return true;
                }
                if (tid == QMetaType::UInt || tid == QMetaType::ULongLong) {
                    const qulonglong u = v.toULongLong();
                    if (u > static_cast<qulonglong>((std::numeric_limits<qlonglong>::max)())) {
                        return false;
                    }
                    out = static_cast<qlonglong>(u);
                    return true;
                }
                bool ok = false;
                out = v.toString().toLongLong(&ok);
                return ok && QString::number(out) == v.toString();
            }
        }

        bool extrairUInt64Exato(const QVariant& v, qulonglong& out) {
            return extrairInteiroExato(v, out);
        }

        bool extrairInt64Exato(const QVariant& v, qlonglong& out) {
            return extrairInteiroExato(v, out);
        }

        bool extrairTextoTemporal(const QVariant& v, QString& out) {
            if (v.typeId() == QMetaType::QByteArray || v.typeId() == QMetaType::Bool) {
                return false;
            }
            out = v.toString().trimmed();
            return !out.isEmpty();
        }

        bool ehDateIsoValido(const QVariant& v) {
            if (v.typeId() == QMetaType::QDate) {
                return v.toDate().isValid();
            }
            QString s;
            return extrairTextoTemporal(v, s) && s.size() == 10 &&
                   QDate::fromString(s, Qt::ISODate).isValid();
        }

        bool ehTimeIsoValido(const QVariant& v) {
            if (v.typeId() == QMetaType::QTime) {
                return v.toTime().isValid();
            }
            QString s;
            return extrairTextoTemporal(v, s) && s.size() >= 8 &&
                   QTime::fromString(s, Qt::ISODateWithMs).isValid();
        }

        bool ehTimestampIsoValido(const QVariant& v) {
            if (v.typeId() == QMetaType::QDateTime) {
                return v.toDateTime().isValid();
            }
            if (v.typeId() == QMetaType::QDate) {
                return v.toDate().isValid();
            }
            QString s;
            if (!extrairTextoTemporal(v, s)) {
                return false;
            }
            if (s.size() == 10) {
                return QDate::fromString(s, Qt::ISODate).isValid();
            }
            if (s.size() < 19) {
                return false;
            }
            // Validate date + separator + time prefix (handles up to 6 fractional microsecond digits).
            if (s.at(10) != QLatin1Char(' ') && s.at(10) != QLatin1Char('T')) {
                return false;
            }
            if (!QDate::fromString(s.left(10), Qt::ISODate).isValid() ||
                !QTime::fromString(s.mid(11, 8), Qt::ISODate).isValid()) {
                return false;
            }
            if (s.size() == 19) {
                return true;
            }
            if (s.at(19) != QLatin1Char('.') || s.size() == 20 || s.size() > 26) {
                return false;
            }
            for (qsizetype i = 20; i < s.size(); ++i) {
                if (!s.at(i).isDigit()) {
                    return false;
                }
            }
            return true;
        }

        bool extrairDoubleExato(const QVariant& v, double& out) {
            if (v.typeId() == QMetaType::Double || v.typeId() == QMetaType::Float) {
                out = v.toDouble();
                return true;
            }
            // Do not silently round exact string decimals or >53-bit integers into DOUBLE.
            qlonglong n = 0;
            if (v.typeId() == QMetaType::QString || !extrairInt64Exato(v, n) || n < -kMaxInteiroDoubleExato ||
                n > kMaxInteiroDoubleExato) {
                return false;
            }
            out = static_cast<double>(n);
            return true;
        }

        bool passaDoDouble(const QVariant& v) {
            double d = 0.0;
            return v.typeId() != QMetaType::Double && v.typeId() != QMetaType::Float &&
                   !extrairDoubleExato(v, d);
        }

        bool salvarSnapshotWalSqlite(const QString& origem, const QString& destino,
                                     const TokenCancelamento& token, QString* erro) {
            if (token.cancelado()) {
                if (erro) {
                    *erro = t("error.cancelled");
                }
                return false;
            }
            int seq = 0;
            const QString staging =
                criarArquivoStaging(destino, QStringLiteral("snap"), &seq, erro);
            if (staging.isEmpty()) {
                return false;
            }

            const QString conn = QStringLiteral("mdb2sql_snap_%1").arg(seq);
            bool ok = false;
            QString erroLocal;
            {
                QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
                db.setDatabaseName(origem);
                db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
                if (!db.open()) {
                    erroLocal = textoDoErro(db.lastError());
                } else {
                    QSqlQuery q(db);
                    q.prepare(QStringLiteral("VACUUM INTO ?"));
                    q.addBindValue(staging);
                    if (q.exec()) {
                        ok = true;
                    } else {
                        erroLocal = textoDoErro(q.lastError());
                    }
                    db.close();
                }
            }
            QSqlDatabase::removeDatabase(conn);

            if (!ok || token.cancelado()) {
                QFile::remove(staging);
                if (erro) {
                    *erro = token.cancelado() ? t("error.cancelled") : erroLocal;
                }
                return false;
            }
            return moverStagingAtomico(staging, destino, erro);
        }

        QString formatarCelulaCsv(const QVariant& v) {
            if (!v.isValid() || v.isNull()) {
                return {};
            }
            if (v.typeId() == QMetaType::QByteArray) {
                return textoDeBytes(v.toByteArray());
            }
            return formatarEscalarSqlite(v);
        }

        QByteArray escaparCampoCsv(const QString& valor, QChar sep) {
            const bool precisaAspas = valor.contains(sep) || valor.contains(kAspaDupla) ||
                                      valor.contains(kQuebraLf) || valor.contains(kQuebraCr);
            if (!precisaAspas) {
                return valor.toUtf8();
            }
            QString s = valor;
            const QString duasAspas = QString(kAspaDupla) + QString(kAspaDupla);
            s.replace(kAspaDupla, duasAspas);
            return (kAspaDupla + s + kAspaDupla).toUtf8();
        }

        bool escreverBytes(QSaveFile& arquivo, const QByteArray& dados, QString* erro) {
            if (arquivo.write(dados) != dados.size()) {
                if (erro) {
                    *erro = arquivo.errorString();
                }
                return false;
            }
            return true;
        }

        bool escreverCabecalhoCsv(QSaveFile& arquivo, const QStringList& colunas, QChar sep,
                                  bool comBom, QString* erro) {
            static const QByteArray kBomUtf8 = QByteArray::fromHex("efbbbf");
            static const QByteArray kCrLf = QByteArray::fromHex("0d0a");
            if (comBom && !escreverBytes(arquivo, kBomUtf8, erro)) {
                return false;
            }
            const QByteArray sepBytes = QString(sep).toUtf8();
            for (qsizetype i = 0; i < colunas.size(); ++i) {
                if (i > 0 && !escreverBytes(arquivo, sepBytes, erro)) {
                    return false;
                }
                if (!escreverBytes(arquivo, escaparCampoCsv(colunas.at(i), sep), erro)) {
                    return false;
                }
            }
            return escreverBytes(arquivo, kCrLf, erro);
        }

        template <typename ValorCelula>
        bool escreverLinhaCsv(QSaveFile& arquivo, qsizetype nCols, ValorCelula valorCelula,
                              QChar sep, QString* erro) {
            static const QByteArray kCrLf = QByteArray::fromHex("0d0a");
            const QByteArray sepBytes = QString(sep).toUtf8();
            for (qsizetype c = 0; c < nCols; ++c) {
                if (c > 0 && !escreverBytes(arquivo, sepBytes, erro)) {
                    return false;
                }
                if (!escreverBytes(arquivo, escaparCampoCsv(formatarCelulaCsv(valorCelula(c)), sep),
                                   erro)) {
                    return false;
                }
            }
            return escreverBytes(arquivo, kCrLf, erro);
        }

        bool abrirArquivoCsv(QSaveFile& arquivo, const QStringList& colunas, QChar sep,
                             bool comBom, QString* erro) {
            if (!arquivo.open(QIODevice::WriteOnly)) {
                if (erro) {
                    *erro = arquivo.errorString();
                }
                return false;
            }
            if (!escreverCabecalhoCsv(arquivo, colunas, sep, comBom, erro)) {
                arquivo.cancelWriting();
                return false;
            }
            return true;
        }

        bool confirmarArquivo(QSaveFile& arquivo, QString* erro) {
            if (!arquivo.commit()) {
                if (erro) {
                    *erro = arquivo.errorString();
                }
                return false;
            }
            return true;
        }

        bool ehNomeDispositivoWindows(const QString& nomeUpper) {
            if (nomeUpper == QLatin1StringView("CON") || nomeUpper == QLatin1StringView("PRN") ||
                nomeUpper == QLatin1StringView("AUX") || nomeUpper == QLatin1StringView("NUL")) {
                return true;
            }
            if (nomeUpper.size() == 4 && (nomeUpper.startsWith(QLatin1StringView("COM")) ||
                                          nomeUpper.startsWith(QLatin1StringView("LPT")))) {
                const QChar dig = nomeUpper.at(3);
                return dig >= QLatin1Char('1') && dig <= QLatin1Char('9');
            }
            return false;
        }

        QString limparTroncoCsv(const QString& bruto) {
            QString s;
            s.reserve(bruto.size());
            for (const QChar ch : bruto) {
                if (ch == kBarraInvertida || ch == QLatin1Char('/') || ch == QLatin1Char(':') ||
                    ch == QLatin1Char('*') || ch == QLatin1Char('?') || ch == kAspaDupla ||
                    ch == QLatin1Char('<') || ch == QLatin1Char('>') || ch == QLatin1Char('|') ||
                    ch.unicode() < 0x20U) {
                    s.append(QLatin1Char('_'));
                } else {
                    s.append(ch);
                }
            }
            while (!s.isEmpty() && (s.endsWith(QLatin1Char('.')) || s.endsWith(QLatin1Char(' ')))) {
                s.chop(1);
            }
            s = s.trimmed();
            if (s.isEmpty()) {
                s = QStringLiteral("table");
            }
            const qsizetype ponto = s.indexOf(QLatin1Char('.'));
            const QString prefixo = (ponto >= 0 ? s.left(ponto) : s).toUpper();
            if (ehNomeDispositivoWindows(prefixo)) {
                s.prepend(QLatin1Char('_'));
            }
            return s;
        }

        bool gravarCursorParaTabelaDuckDb(const DuckDbApi& api, duckdb_connection_c conn,
                                          const QString& nomeTabela, ICursorDados& cursor,
                                          const TokenCancelamento& token, QString* erroOut) {
            const QStringList colunas = nomesUnicosColunas(cursor.colunas());
            const QStringList tiposDeclarados = cursor.tiposDeclarados();
            if (colunas.isEmpty()) {
                return true;
            }
            QStringList defs;
            QList<QString> tiposAlvo;
            QList<PromocaoDuckDb> promocoes;
            QList<bool> semTipo; // unknown type: the first value decides it
            for (qsizetype c = 0; c < colunas.size(); ++c) {
                const QString declarado = tiposDeclarados.value(c).trimmed().toUpper();
                const QString inicial = tipoInicialDuckDb(declarado);
                semTipo.append(inicial.isEmpty());
                tiposAlvo.append(inicial.isEmpty() ? QStringLiteral("VARCHAR") : inicial);
                promocoes.append(promocaoParaTipo(declarado));
                defs.append(QStringLiteral("%1 %2").arg(citarIdentificadorSql(colunas.at(c)),
                                                        tiposAlvo.last()));
            }

            const auto executarDdl = [&](const QString& ddl, const QString& fallbackMsg) -> bool {
                const QByteArray ddlUtf8 = ddl.toUtf8();
                duckdb_result_c resDdl{};
                if (api.query(conn, ddlUtf8.constData(), &resDdl) != DuckDBSuccessC) {
                    const char* msg = api.result_error(&resDdl);
                    if (erroOut) {
                        *erroOut = resumirErroMotor(msg ? QString::fromUtf8(msg) : fallbackMsg);
                    }
                    api.destroy_result(&resDdl);
                    return false;
                }
                api.destroy_result(&resDdl);
                return true;
            };

            if (!executarDdl(QStringLiteral("CREATE TABLE %1 (%2)")
                                 .arg(citarIdentificadorSql(nomeTabela),
                                      defs.join(QStringLiteral(", "))),
                             t("error.duck_table"))) {
                return false;
            }

            const QByteArray tabUtf8 = nomeTabela.toUtf8();
            duckdb_appender_c appender{};
            const auto abrirAppender = [&]() -> bool {
                if (api.appender_create(conn, nullptr, tabUtf8.constData(), &appender) !=
                    DuckDBSuccessC) {
                    const char* msg = api.appender_error(appender);
                    if (erroOut) {
                        *erroOut = resumirErroMotor(
                            msg ? QString::fromUtf8(msg)
                                : t("error.duck_appender"));
                    }
                    api.appender_destroy(&appender);
                    appender = {};
                    return false;
                }
                return true;
            };

            if (!abrirAppender()) {
                return false;
            }

            qint64 lidas = 0;
            bool ok = true;
            QVariantList linhaAtual;
            linhaAtual.resize(colunas.size());
            QList<bool> viuNegativo(colunas.size(), false);
            QList<bool> viuInteiroGrande(colunas.size(), false); // beyond what a DOUBLE holds exactly
            while (cursor.proximo()) {
                if ((lidas & 0xFF) == 0 && token.cancelado()) {
                    ok = false;
                    if (erroOut) {
                        *erroOut = t("error.export_cancelled");
                    }
                    break;
                }
                ++lidas;

                // Materialize row and widen DuckDB column types dynamically so mixed SQLite cells
                // never get silently turned into NULL.
                QList<QPair<qsizetype, QString>> ajustesTipo;
                for (qsizetype c = 0; c < colunas.size(); ++c) {
                    const QVariant v = cursor.valor(static_cast<int>(c));
                    linhaAtual[c] = v;
                    if (!v.isValid() || v.isNull()) {
                        continue;
                    }
                    if (!promocoes.at(c).tipo.isEmpty() &&
                        !cabeNaPromocao(formatarCelulaCsv(v), promocoes.at(c))) {
                        promocoes[c] = {};
                    }
                    if (std::exchange(semTipo[c], false)) {
                        const QString tipoValor = tipoDoValorDuckDb(v);
                        if (tipoValor != tiposAlvo.at(c)) {
                            ajustesTipo.append({c, tipoValor});
                        }
                        viuNegativo[c] = tipoValor == QLatin1StringView("BIGINT") && v.toLongLong() < 0;
                        viuInteiroGrande[c] = passaDoDouble(v);
                        continue;
                    }
                    const QString& tipo = tiposAlvo.at(c);
                    if (tipo == QLatin1StringView("BIGINT")) {
                        qlonglong n = 0;
                        if (extrairInt64Exato(v, n)) {
                            viuNegativo[c] = viuNegativo.at(c) || n < 0;
                            viuInteiroGrande[c] = viuInteiroGrande.at(c) || passaDoDouble(v);
                        } else {
                            qulonglong u = 0;
                            double d = 0.0;
                            if (extrairUInt64Exato(v, u)) {
                                if (!viuNegativo.at(c)) {
                                    ajustesTipo.append({c, QStringLiteral("UBIGINT")});
                                } else {
                                    ajustesTipo.append({c, QStringLiteral("VARCHAR")});
                                    promocoes[c] = promocaoParaTipo(QStringLiteral("HUGEINT"));
                                }
                            } else if (!viuInteiroGrande.at(c) && extrairDoubleExato(v, d)) {
                                ajustesTipo.append({c, QStringLiteral("DOUBLE")});
                            } else {
                                ajustesTipo.append({c, QStringLiteral("VARCHAR")});
                            }
                        }
                    } else if (tipo == QLatin1StringView("UBIGINT")) {
                        qulonglong u = 0;
                        if (!extrairUInt64Exato(v, u)) {
                            ajustesTipo.append({c, QStringLiteral("VARCHAR")});
                        }
                    } else if (tipo == QLatin1StringView("DOUBLE")) {
                        double d = 0.0;
                        if (!extrairDoubleExato(v, d)) {
                            ajustesTipo.append({c, QStringLiteral("VARCHAR")});
                        }
                    } else if (tipo == QLatin1StringView("BOOLEAN") &&
                               v.typeId() != QMetaType::Bool) {
                        ajustesTipo.append({c, QStringLiteral("VARCHAR")});
                    } else if (tipo == QLatin1StringView("BLOB") &&
                               v.typeId() != QMetaType::QByteArray) {
                        ajustesTipo.append({c, QStringLiteral("VARCHAR")});
                    } else if (tipo == QLatin1StringView("TIMESTAMP") &&
                               !ehTimestampIsoValido(v)) {
                        ajustesTipo.append({c, QStringLiteral("VARCHAR")});
                    } else if (tipo == QLatin1StringView("DATE") && !ehDateIsoValido(v)) {
                        ajustesTipo.append({c, QStringLiteral("VARCHAR")});
                    } else if (tipo == QLatin1StringView("TIME") && !ehTimeIsoValido(v)) {
                        ajustesTipo.append({c, QStringLiteral("VARCHAR")});
                    }
                }

                if (!ajustesTipo.isEmpty()) {
                    if (api.appender_flush(appender) != DuckDBSuccessC) {
                        ok = false;
                        const char* msg = api.appender_error(appender);
                        if (erroOut) {
                            *erroOut = resumirErroMotor(
                                msg ? QString::fromUtf8(msg)
                                    : t("error.duck_flush"));
                        }
                        break;
                    }
                    api.appender_destroy(&appender);
                    appender = {};
                    for (const auto& aj : ajustesTipo) {
                        const QString alterSql =
                            QStringLiteral("ALTER TABLE %1 ALTER COLUMN %2 SET DATA TYPE %3")
                                .arg(citarIdentificadorSql(nomeTabela),
                                     citarIdentificadorSql(colunas.at(aj.first)), aj.second);
                        if (!executarDdl(alterSql,
                                         t("error.duck_type"))) {
                            ok = false;
                            break;
                        }
                        tiposAlvo[aj.first] = aj.second;
                    }
                    if (!ok || !abrirAppender()) {
                        ok = false;
                        break;
                    }
                }

                for (qsizetype c = 0; c < colunas.size(); ++c) {
                    const QVariant& v = linhaAtual.at(c);
                    duckdb_state_c st = DuckDBSuccessC;
                    if (!v.isValid() || v.isNull()) {
                        st = api.append_null(appender);
                    } else if (tiposAlvo.at(c) == QLatin1StringView("BIGINT")) {
                        qlonglong n = 0;
                        extrairInt64Exato(v, n);
                        st = api.append_int64(appender, n);
                    } else if (tiposAlvo.at(c) == QLatin1StringView("UBIGINT")) {
                        qulonglong u = 0;
                        extrairUInt64Exato(v, u);
                        st = api.append_uint64(appender, u);
                    } else if (tiposAlvo.at(c) == QLatin1StringView("DOUBLE")) {
                        double d = 0.0;
                        extrairDoubleExato(v, d);
                        st = api.append_double(appender, d);
                    } else if (tiposAlvo.at(c) == QLatin1StringView("BOOLEAN")) {
                        st = api.append_bool(appender, v.toBool());
                    } else if (tiposAlvo.at(c) == QLatin1StringView("BLOB")) {
                        const QByteArray b = v.toByteArray();
                        st = api.append_blob(appender, b.constData(),
                                             static_cast<duckdb_idx_t>(b.size()));
                    } else {
                        const QByteArray u = formatarCelulaCsv(v).toUtf8();
                        st = api.append_varchar_length(appender, u.constData(),
                                                       static_cast<duckdb_idx_t>(u.size()));
                    }
                    if (st != DuckDBSuccessC) {
                        ok = false;
                        break;
                    }
                }
                if (!ok || api.appender_end_row(appender) != DuckDBSuccessC) {
                    ok = false;
                    const char* msg = api.appender_error(appender);
                    if (erroOut && erroOut->isEmpty()) {
                        *erroOut = resumirErroMotor(
                            msg ? QString::fromUtf8(msg)
                                : t("error.duck_row"));
                    }
                    break;
                }
            }
            if (ok && !cursor.erro().isEmpty()) {
                ok = false;
                if (erroOut) {
                    *erroOut = cursor.erro();
                }
            }
            if (appender.internal_ptr != nullptr) {
                if (ok && api.appender_flush(appender) != DuckDBSuccessC) {
                    ok = false;
                    const char* msg = api.appender_error(appender);
                    if (erroOut) {
                        *erroOut = resumirErroMotor(
                            msg ? QString::fromUtf8(msg)
                                : t("error.duck_finish"));
                    }
                }
                api.appender_destroy(&appender);
            }
            for (qsizetype c = 0; ok && c < colunas.size(); ++c) {
                if (!promocoes.at(c).tipo.isEmpty() &&
                    !executarDdl(QStringLiteral("ALTER TABLE %1 ALTER COLUMN %2 SET DATA TYPE %3")
                                     .arg(citarIdentificadorSql(nomeTabela),
                                          citarIdentificadorSql(colunas.at(c)), promocoes.at(c).tipo),
                                 t("error.duck_type"))) {
                    ok = false;
                }
            }
            return ok;
        }

        bool gravarCursorNaTabelaSqlite(QSqlDatabase& db, const QString& nomeTabela,
                                        ICursorDados& cursor, const TokenCancelamento& token,
                                        QString* erroOut) {
            const QStringList nomes = nomesUnicosColunas(cursor.colunas());
            if (nomes.isEmpty()) {
                return true;
            }
            // A column of unknown type is declared without one: SQLite then keeps every value as it came.
            const QStringList tipos = cursor.tiposDeclarados();
            QList<ColunaGravada> colunas;
            for (qsizetype c = 0; c < nomes.size(); ++c) {
                colunas.append({nomes.at(c), tipoSqliteDeclarado(tipos.value(c))});
            }
            GravadorSqlite gravador(
                db, nomeTabela.trimmed().isEmpty() ? QStringLiteral("resultado") : nomeTabela, colunas,
                token.inteirosLargos());
            const auto falhar = [erroOut](const QString& motivo) {
                if (erroOut) {
                    *erroOut = motivo;
                }
                return false;
            };
            if (!gravador.criar()) {
                return falhar(gravador.erro());
            }
            QVariantList linha(nomes.size());
            for (qint64 lidas = 0; cursor.proximo(); ++lidas) {
                if ((lidas & 0xFF) == 0 && token.cancelado()) {
                    return falhar(t("error.export_cancelled"));
                }
                for (qsizetype c = 0; c < nomes.size(); ++c) {
                    linha[c] = cursor.valor(static_cast<int>(c));
                }
                if (!gravador.inserir(linha)) {
                    return falhar(gravador.erro());
                }
            }
            return cursor.erro().isEmpty() || falhar(cursor.erro());
        }

        bool executarGravacaoSqliteAtomica(
            const QString& destino, const QString& prefixoStaging, const TokenCancelamento& token,
            QString* erroOut, const std::function<bool(QSqlDatabase&)>& corpo) {
            int seq = 0;
            const QString staging =
                criarArquivoStaging(destino, prefixoStaging, &seq, erroOut);
            if (staging.isEmpty()) {
                return false;
            }

            const QString connName = QStringLiteral("mdb2sql_sqlexp_%1").arg(seq);
            bool ok = true;
            {
                QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connName);
                db.setDatabaseName(staging);
                if (!db.open()) {
                    ok = false;
                    if (erroOut) {
                        *erroOut = textoDoErro(db.lastError());
                    }
                } else {
                    QSqlQuery q(db);
                    q.exec(QStringLiteral("PRAGMA synchronous = OFF"));
                    if (!q.exec(QStringLiteral("BEGIN TRANSACTION"))) {
                        ok = false;
                        if (erroOut) {
                            *erroOut = textoDoErro(q.lastError());
                        }
                    }
                    if (ok) {
                        ok = corpo(db);
                    }
                    if (InteirosLargos* largos = token.inteirosLargos(); largos && !largos->colunas.isEmpty()) {
                        if (!ok) {
                            largos->colunas.clear(); // another failure, or canceled: that is what the window shows
                        } else if (erroOut) {
                            *erroOut = t("error.wide");
                        }
                        ok = false; // nothing is written before the user chooses
                    }
                    if (ok) {
                        ok = q.exec(QStringLiteral("COMMIT"));
                        if (!ok && erroOut) {
                            *erroOut = textoDoErro(q.lastError());
                        }
                    } else {
                        q.exec(QStringLiteral("ROLLBACK"));
                    }
                    db.close();
                }
            }
            QSqlDatabase::removeDatabase(connName);
            if (!ok) {
                QFile::remove(staging);
                return false;
            }
            return moverStagingAtomico(staging, destino, erroOut);
        }

        bool gravarCursorParaSqliteUnico(const QString& nomeTabela, ICursorDados& cursor,
                                         const QString& destino, const TokenCancelamento& token,
                                         QString* erroOut) {
            return executarGravacaoSqliteAtomica(
                destino, QStringLiteral("cur2sql"), token, erroOut, [&](QSqlDatabase& db) {
                    return gravarCursorNaTabelaSqlite(db, nomeTabela, cursor, token, erroOut);
                });
        }

        bool renomearArquivoAtomico(const QString& origem, const QString& destino,
                                    bool removerOrigemSeFalhar, QString* erro) {
#ifdef Q_OS_WIN
            const std::wstring srcW = QDir::toNativeSeparators(origem).toStdWString();
            const std::wstring dstW = QDir::toNativeSeparators(destino).toStdWString();
            if (!MoveFileExW(srcW.c_str(), dstW.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                const DWORD code = GetLastError();
                if (removerOrigemSeFalhar) {
                    QFile::remove(origem);
                }
                if (erro) {
                    *erro = t("error.write_win32")
                                .arg(code)
                                .arg(destino);
                }
                return false;
            }
            return true;
#else
            std::error_code ec;
            const auto srcPath = std::filesystem::path(origem.toStdU16String());
            const auto dstPath = std::filesystem::path(destino.toStdU16String());
            std::filesystem::rename(srcPath, dstPath, ec);
            if (ec) {
                if (removerOrigemSeFalhar) {
                    QFile::remove(origem);
                }
                if (erro) {
                    *erro = QString::fromLocal8Bit(ec.message().c_str());
                }
                return false;
            }
            return true;
#endif
        }

    } // namespace

    QString criarArquivoStaging(const QString& destino, const QString& prefixo, int* seqOut,
                                QString* erro) {
        const QFileInfo destInfo(destino);
        const QDir destDir = destInfo.absoluteDir();
        if (!destDir.exists()) {
            if (erro) {
                *erro = t("error.no_folder")
                            .arg(destDir.absolutePath());
            }
            return {};
        }
        const int seq = contadorExportStaging.fetchAndAddRelaxed(1);
        if (seqOut) {
            *seqOut = seq;
        }
        const QString staging = destDir.filePath(QStringLiteral(".mdb2sql-%1-%2-%3.tmp")
                                                     .arg(prefixo)
                                                     .arg(QCoreApplication::applicationPid())
                                                     .arg(seq));
        QFile::remove(staging);
        return staging;
    }

    bool moverStagingAtomico(const QString& staging, const QString& destino, QString* erro) {
        return renomearArquivoAtomico(staging, destino, true, erro);
    }

    bool mesmoCaminho(const QString& a, const QString& b) {
        if (a.isEmpty() || b.isEmpty()) {
            return false;
        }
        const QString na = normalizarCaminho(a);
        const QString nb = normalizarCaminho(b);
#ifdef Q_OS_WIN
        return na.compare(nb, Qt::CaseInsensitive) == 0;
#else
        return na == nb;
#endif
    }

    QStringList nomesArquivosCsv(const QStringList& tabelas) {
        QStringList resultado;
        resultado.reserve(tabelas.size());
        QSet<QString> usados;
        for (const QString& t : tabelas) {
            const QString base = limparTroncoCsv(t);
            QString cand = base + QStringLiteral(".csv");
            int sufixo = 2;
            while (usados.contains(cand.toLower())) {
                cand = QStringLiteral("%1~%2.csv").arg(base).arg(sufixo);
                ++sufixo;
            }
            usados.insert(cand.toLower());
            resultado.append(cand);
        }
        return resultado;
    }

    bool exportarCursorCsv(ICursorDados& cursor, const QString& destino, QChar separador,
                           bool comBom, const TokenCancelamento& token, QString* erro) {
        const QStringList colunas = cursor.colunas();
        QSaveFile arquivo(destino);
        if (!abrirArquivoCsv(arquivo, colunas, separador, comBom, erro)) {
            return false;
        }
        const auto valor = [&cursor](qsizetype c) { return cursor.valor(static_cast<int>(c)); };
        qint64 lidas = 0;
        while (cursor.proximo()) {
            if ((lidas & 0xFF) == 0 && token.cancelado()) {
                if (erro) {
                    *erro = t("error.export_cancelled");
                }
                arquivo.cancelWriting();
                return false;
            }
            ++lidas;
            if (!escreverLinhaCsv(arquivo, colunas.size(), valor, separador, erro)) {
                arquivo.cancelWriting();
                return false;
            }
        }
        if (!cursor.erro().isEmpty()) {
            if (erro) {
                *erro = cursor.erro();
            }
            arquivo.cancelWriting();
            return false;
        }
        return confirmarArquivo(arquivo, erro);
    }

    bool exportarConsultaCsv(CatalogoSqlite& catalogo, const ConsultaPagina& req,
                             const QString& destino, QChar separador, bool comBom, QString* erro) {
        if (mesmoCaminho(catalogo.caminho(), destino)) {
            if (erro) {
                *erro =
                    t("error.save_open");
            }
            return false;
        }
        auto cursor = catalogo.abrirCursorConsulta(req);
        if (!cursor) {
            if (erro) {
                *erro = catalogo.erro();
            }
            return false;
        }
        return exportarCursorCsv(*cursor, destino, separador, comBom, {}, erro);
    }

    bool exportarSqlCsv(CatalogoSqlite& catalogo, const QString& sql, const QString& destino,
                        QChar separador, bool comBom, QString* erro) {
        if (mesmoCaminho(catalogo.caminho(), destino)) {
            if (erro) {
                *erro =
                    t("error.save_open");
            }
            return false;
        }
        auto cursor = catalogo.abrirCursorSql(sql);
        if (!cursor) {
            if (erro) {
                *erro = catalogo.erro();
            }
            return false;
        }
        return exportarCursorCsv(*cursor, destino, separador, comBom, {}, erro);
    }

    bool exportarPaginaCsv(const PaginaDados& pagina, const QString& destino, QChar separador,
                           bool comBom, QString* erro) {
        CursorPaginaDados cur(pagina);
        return exportarCursorCsv(cur, destino, separador, comBom, {}, erro);
    }

    bool exportarCursorXlsx(const QString& nomeBaseAba, ICursorDados& cursor,
                            const QString& destino, const TokenCancelamento& token, QString* erro) {
        EscritorXlsx xlsx;
        if (!xlsx.abrir(destino, erro)) {
            return false;
        }
        if (!xlsx.escreverCursor(nomeBaseAba, cursor, token, erro)) {
            xlsx.cancelar();
            return false;
        }
        return xlsx.finalizar(erro);
    }

    bool exportarPaginaXlsx(const QString& nomeBaseAba, const PaginaDados& pagina,
                            const QString& destino, const TokenCancelamento& token, QString* erro) {
        CursorPaginaDados cur(pagina);
        return exportarCursorXlsx(nomeBaseAba, cur, destino, token, erro);
    }

    bool exportarPaginasXlsx(const QList<QPair<QString, PaginaDados>>& abas,
                             const QString& destino, const TokenCancelamento& token,
                             QString* erro) {
        EscritorXlsx xlsx;
        if (!xlsx.abrir(destino, erro)) {
            return false;
        }
        for (const auto& par : abas) {
            if (token.cancelado()) {
                if (erro) {
                    *erro = t("error.export_cancelled");
                }
                xlsx.cancelar();
                return false;
            }
            if (!xlsx.escreverPagina(par.first, par.second, token, erro)) {
                xlsx.cancelar();
                return false;
            }
        }
        return xlsx.finalizar(erro);
    }

    namespace {

        bool validarBancoParaExportar(IMotorBanco& motor, const QString& destino, QString* erro) {
            if (!motor.aberto()) {
                if (erro) {
                    *erro = t("status.empty");
                }
                return false;
            }
            if (!destino.isEmpty() && mesmoCaminho(motor.caminho(), destino)) {
                if (erro) {
                    *erro =
                        t("error.save_open");
                }
                return false;
            }
            return true;
        }

        std::optional<QList<EntradaCatalogo>>
        obterEntradasParaExportar(IMotorBanco& motor, const QString& destino, QString* erro) {
            if (!validarBancoParaExportar(motor, destino, erro)) {
                return std::nullopt;
            }
            const auto entradas = motor.listarEntradas();
            if (!entradas) {
                if (erro) {
                    *erro = motor.erro();
                }
                return std::nullopt;
            }
            return entradas;
        }

        bool executarGravacaoDuckDbAtomica(
            const QString& destino, const QString& prefixoStaging, QString* erro,
            const std::function<bool(const DuckDbApi&, duckdb_connection_c)>& corpo) {
            const DuckDbApi& api = DuckDbApi::instancia();
            if (!api.disponivel()) {
                if (erro) {
                    *erro = api.erroCarregamento();
                }
                return false;
            }
            const QString staging = criarArquivoStaging(destino, prefixoStaging, nullptr, erro);
            if (staging.isEmpty()) {
                return false;
            }
            QFile::remove(staging + QStringLiteral(".wal"));

            duckdb_database_c db{};
            char* rawErr = nullptr;
            const QByteArray stageUtf8 = QDir::toNativeSeparators(staging).toUtf8();
            if (api.open_ext(stageUtf8.constData(), &db, duckdb_config_c{}, &rawErr) !=
                DuckDBSuccessC) {
                if (erro) {
                    *erro = resumirErroMotor(
                        rawErr ? QString::fromUtf8(rawErr)
                               : t("error.duck_create"));
                }
                if (rawErr) {
                    api.free_mem(rawErr);
                }
                return false;
            }
            if (rawErr) {
                api.free_mem(rawErr);
            }

            duckdb_connection_c conn{};
            bool ok = (api.connect_db(db, &conn) == DuckDBSuccessC);
            if (!ok && erro) {
                *erro = t("error.duck_target");
            }
            if (ok) {
                ok = corpo(api, conn);
            }
            if (ok) {
                // The close would drop a failed checkpoint (full disk) without a word, and the .wal goes away below.
                duckdb_result_c res{};
                ok = api.query(conn, "CHECKPOINT", &res) == DuckDBSuccessC;
                if (!ok && erro) {
                    const char* msg = api.result_error(&res);
                    *erro = resumirErroMotor(msg ? QString::fromUtf8(msg)
                                                 : t("error.duck_finish"));
                }
                api.destroy_result(&res);
            }
            if (conn.internal_ptr != nullptr) {
                api.disconnect_db(&conn);
            }
            api.close_db(&db);
            QFile::remove(staging + QStringLiteral(".wal"));

            if (!ok) {
                QFile::remove(staging);
                return false;
            }
            return moverStagingAtomico(staging, destino, erro);
        }

        bool percorrerVarreduraEntradas(
            IMotorBanco& motor, const QStringList& tabelas, const AbrirTabela& abrir,
            const TokenCancelamento& token, const CallbackProgressoExportacao& progresso,
            QString* erro,
            const std::function<bool(int indice, const QString& tabela, ICursorDados& cur)>&
                consumidor) {
            const int total = static_cast<int>(tabelas.size());
            for (int i = 0; i < total; ++i) {
                if (token.cancelado()) {
                    if (erro) {
                        *erro = t("error.export_cancelled");
                    }
                    return false;
                }
                const QString& tabela = tabelas.at(i);
                if (progresso) {
                    progresso(i + 1, total, tabela);
                }
                // A table or view that cannot be read stops the export (never a file with a table missing).
                auto cur = abrir(motor, tabela);
                if (!cur || !consumidor(i, tabela, *cur)) {
                    const QString motivo = cur ? cur->erro() : motor.erro();
                    if (erro && !motivo.isEmpty() && !token.cancelado()) {
                        *erro = QStringLiteral("%1: %2").arg(tabela, motivo);
                    }
                    return false;
                }
            }
            return true;
        }

    } // namespace

    bool exportarCursorDuckDb(const QString& nomeTabela, ICursorDados& cursor,
                              const QString& destino, const TokenCancelamento& token,
                              QString* erro) {
        const QString tabAlvo =
            nomeTabela.trimmed().isEmpty() ? QStringLiteral("resultado") : nomeTabela;
        return executarGravacaoDuckDbAtomica(
            destino, QStringLiteral("duckexp"), erro,
            [&](const DuckDbApi& api, duckdb_connection_c conn) {
                return gravarCursorParaTabelaDuckDb(api, conn, tabAlvo, cursor, token, erro);
            });
    }

    bool exportarPaginaDuckDb(const QString& nomeTabela, const PaginaDados& pagina,
                              const QString& destino, const TokenCancelamento& token,
                              QString* erro) {
        CursorPaginaDados cur(pagina);
        return exportarCursorDuckDb(nomeTabela, cur, destino, token, erro);
    }

    bool exportarCursorFormato(const QString& nomeBase, ICursorDados& cursor,
                               const QString& destino, QChar separadorCsv, bool comBomCsv,
                               const TokenCancelamento& token, QString* erro) {
        const QString ext = QFileInfo(destino).suffix().toLower();
        if (ext == QLatin1StringView("xlsx")) {
            return exportarCursorXlsx(nomeBase, cursor, destino, token, erro);
        }
        if (ext == QLatin1StringView("duckdb") || ext == QLatin1StringView("ddb")) {
            return exportarCursorDuckDb(nomeBase, cursor, destino, token, erro);
        }
        if (ext == QLatin1StringView("sqlite") || ext == QLatin1StringView("sqlite3") ||
            ext == QLatin1StringView("db")) {
            return gravarCursorParaSqliteUnico(nomeBase, cursor, destino, token, erro);
        }
        return exportarCursorCsv(cursor, destino, separadorCsv, comBomCsv, token, erro);
    }

    bool exportarPaginaFormato(const QString& nomeBase, const PaginaDados& pagina,
                               const QString& destino, QChar separadorCsv, bool comBomCsv,
                               const TokenCancelamento& token, QString* erro) {
        CursorPaginaDados cur(pagina);
        return exportarCursorFormato(nomeBase, cur, destino, separadorCsv, comBomCsv, token, erro);
    }

    namespace {

        std::unique_ptr<ICursorDados> abrirInteira(IMotorBanco& motor, const QString& tabela) {
            return motor.abrirCursorVarredura(tabela, nullptr);
        }

        QStringList nomesDe(const QList<EntradaCatalogo>& entradas) {
            QStringList nomes;
            for (const EntradaCatalogo& entrada : entradas) {
                nomes.append(entrada.nome);
            }
            return nomes;
        }

        bool gravarPlanilhas(IMotorBanco& motor, const QStringList& tabelas, const AbrirTabela& abrir, const QString& destino,
                             const TokenCancelamento& token, const CallbackProgressoExportacao& progresso, QString* erro) {
            EscritorXlsx xlsx;
            if (!xlsx.abrir(destino, erro)) {
                return false;
            }
            const bool ok = percorrerVarreduraEntradas(
                motor, tabelas, abrir, token, progresso, erro, [&](int, const QString& tabela, ICursorDados& cur) {
                    return xlsx.escreverCursor(tabela, cur, token, erro);
                });
            if (!ok) {
                xlsx.cancelar();
                return false;
            }
            return xlsx.finalizar(erro);
        }

        bool gravarDuckDb(IMotorBanco& motor, const QStringList& tabelas, const AbrirTabela& abrir, const QString& destino,
                          const TokenCancelamento& token, const CallbackProgressoExportacao& progresso, QString* erro) {
            return executarGravacaoDuckDbAtomica(
                destino, QStringLiteral("db2duck"), erro, [&](const DuckDbApi& api, duckdb_connection_c conn) {
                    return percorrerVarreduraEntradas(
                        motor, tabelas, abrir, token, progresso, erro, [&](int, const QString& tabela, ICursorDados& cur) {
                            return gravarCursorParaTabelaDuckDb(api, conn, tabela, cur, token, erro);
                        });
                });
        }

        bool gravarSqlite(IMotorBanco& motor, const QStringList& tabelas, const AbrirTabela& abrir, const QString& destino,
                          const TokenCancelamento& token, const CallbackProgressoExportacao& progresso, QString* erro) {
            return executarGravacaoSqliteAtomica(destino, QStringLiteral("db2sqlite"), token, erro, [&](QSqlDatabase& db) {
                return percorrerVarreduraEntradas(
                    motor, tabelas, abrir, token, progresso, erro, [&](int, const QString& tabela, ICursorDados& cur) {
                        return gravarCursorNaTabelaSqlite(db, tabela, cur, token, erro);
                    });
            });
        }

    } // namespace

    static bool gravarPastaCsv(IMotorBanco& motor, const QStringList& tabelas, const AbrirTabela& abrir, const QString& pastaDestino,
                               QChar separador, bool comBom, const TokenCancelamento& token,
                               const CallbackProgressoExportacao& progresso, QString* erro);

    bool exportarConjunto(IMotorBanco& motor, const QStringList& tabelas, const AbrirTabela& abrir, const QString& destino,
                          const TokenCancelamento& token, const CallbackProgressoExportacao& progresso, QString* erro) {
        if (QFileInfo(destino).isDir()) {
            return gravarPastaCsv(motor, tabelas, abrir, destino, QLatin1Char(','), true, token, progresso, erro);
        }
        if (!validarBancoParaExportar(motor, destino, erro)) {
            return false;
        }
        const QString ext = QFileInfo(destino).suffix().toLower();
        if (ext == QLatin1StringView("duckdb") || ext == QLatin1StringView("ddb")) {
            return gravarDuckDb(motor, tabelas, abrir, destino, token, progresso, erro);
        }
        if (ext == QLatin1StringView("sqlite") || ext == QLatin1StringView("sqlite3") || ext == QLatin1StringView("db")) {
            return gravarSqlite(motor, tabelas, abrir, destino, token, progresso, erro);
        }
        return gravarPlanilhas(motor, tabelas, abrir, destino, token, progresso, erro);
    }

    bool exportarBancoXlsx(IMotorBanco& motor, const QString& destino,
                           const TokenCancelamento& token,
                           const CallbackProgressoExportacao& progresso, QString* erro) {
        const auto entradas = obterEntradasParaExportar(motor, destino, erro);
        return entradas && gravarPlanilhas(motor, nomesDe(*entradas), abrirInteira, destino, token, progresso, erro);
    }

    namespace {

        QString nomeTabelaExportUnico(const QString& bruto, QSet<QString>& usados) {
            const QString base =
                bruto.trimmed().isEmpty() ? QStringLiteral("resultado") : bruto.trimmed();
            QString nome = base;
            int sufixo = 2;
            while (usados.contains(nome.toLower())) {
                nome = QStringLiteral("%1_%2").arg(base).arg(sufixo++);
            }
            usados.insert(nome.toLower());
            return nome;
        }

        bool percorrerAbasExportacao(
            const QList<QPair<QString, PaginaDados>>& abas, const TokenCancelamento& token,
            QString* erro,
            const std::function<bool(const QString&, ICursorDados&)>& gravarTabela) {
            QSet<QString> usados;
            for (const auto& par : abas) {
                if (token.cancelado()) {
                    if (erro) {
                        *erro = t("error.export_cancelled");
                    }
                    return false;
                }
                const QString nomeTab = nomeTabelaExportUnico(par.first, usados);
                CursorPaginaDados cur(par.second);
                if (!gravarTabela(nomeTab, cur)) {
                    return false;
                }
            }
            return true;
        }

    } // namespace

    bool exportarPaginasFormato(const QList<QPair<QString, PaginaDados>>& abas,
                                const QString& destino, const TokenCancelamento& token,
                                QString* erro) {
        if (QFileInfo(destino).isDir()) {
            QStringList nomes;
            for (const auto& [nome, pagina] : abas) {
                nomes.append(nome);
            }
            const QStringList arquivos = nomesArquivosCsv(nomes);
            for (qsizetype i = 0; i < abas.size(); ++i) {
                CursorPaginaDados cursor(abas.at(i).second);
                if (!exportarCursorCsv(cursor, QDir(destino).filePath(arquivos.at(i)), QLatin1Char(','), true, token, erro)) {
                    return false;
                }
            }
            return true;
        }
        const QString ext = QFileInfo(destino).suffix().toLower();
        if (ext == QLatin1StringView("duckdb") || ext == QLatin1StringView("ddb")) {
            return executarGravacaoDuckDbAtomica(
                destino, QStringLiteral("pages2duck"), erro,
                [&](const DuckDbApi& api, duckdb_connection_c conn) {
                    return percorrerAbasExportacao(
                        abas, token, erro, [&](const QString& nomeTab, ICursorDados& cur) {
                            return gravarCursorParaTabelaDuckDb(api, conn, nomeTab, cur, token, erro);
                        });
                });
        }
        if (ext == QLatin1StringView("sqlite") || ext == QLatin1StringView("sqlite3") ||
            ext == QLatin1StringView("db")) {
            return executarGravacaoSqliteAtomica(
                destino, QStringLiteral("pages2sql"), token, erro, [&](QSqlDatabase& db) {
                    return percorrerAbasExportacao(
                        abas, token, erro, [&](const QString& nomeTab, ICursorDados& cur) {
                            return gravarCursorNaTabelaSqlite(db, nomeTab, cur, token, erro);
                        });
                });
        }
        return exportarPaginasXlsx(abas, destino, token, erro);
    }

    bool exportarBancoDuckDb(IMotorBanco& motor, const QString& destino,
                             const TokenCancelamento& token,
                             const CallbackProgressoExportacao& progresso, QString* erro) {
        const auto entradas = obterEntradasParaExportar(motor, destino, erro);
        return entradas && gravarDuckDb(motor, nomesDe(*entradas), abrirInteira, destino, token, progresso, erro);
    }

    bool gravarBancoEmSqlite(IMotorBanco& motor, const QString& destino,
                             const TokenCancelamento& token,
                             const CallbackProgressoExportacao& progresso, QString* erro) {
        const auto entradas = obterEntradasParaExportar(motor, destino, erro);
        return entradas && gravarSqlite(motor, nomesDe(*entradas), abrirInteira, destino, token, progresso, erro);
    }

    bool exportarBancoSqlite(IMotorBanco& motor, const QString& destino,
                             const TokenCancelamento& token,
                             const CallbackProgressoExportacao& progresso, QString* erro) {
        if (!validarBancoParaExportar(motor, destino, erro)) {
            return false;
        }
        if (progresso) {
            progresso(1, 1, QFileInfo(destino).fileName());
        }
        return motor.salvarComoSqlite(destino, token, erro);
    }

    bool exportarBancoPastaCsv(IMotorBanco& motor, const QString& pastaDestino, QChar separador,
                               bool comBom, const TokenCancelamento& token,
                               const CallbackProgressoExportacao& progresso, QString* erro) {
        const auto entradas = obterEntradasParaExportar(motor, QString(), erro);
        return entradas && gravarPastaCsv(motor, nomesDe(*entradas), abrirInteira, pastaDestino, separador, comBom, token, progresso, erro);
    }

    bool gravarPastaCsv(IMotorBanco& motor, const QStringList& tabelas, const AbrirTabela& abrir, const QString& pastaDestino,
                        QChar separador, bool comBom, const TokenCancelamento& token,
                        const CallbackProgressoExportacao& progresso, QString* erro) {
        QDir dirAlvo(pastaDestino);
        if (!dirAlvo.exists() && !dirAlvo.mkpath(QStringLiteral("."))) {
            if (erro) {
                *erro = t("error.make_folder").arg(pastaDestino);
            }
            return false;
        }

        const QStringList arquivosCsv = nomesArquivosCsv(tabelas);

        const int seq = contadorExportStaging.fetchAndAddRelaxed(1);
        const QString nomeStaging =
            QStringLiteral(".mdb2sql-csvdir-%1-%2").arg(QCoreApplication::applicationPid()).arg(seq);
        const QString dirStagingPath = dirAlvo.filePath(nomeStaging);
        QDir dirStaging(dirStagingPath);
        if (!dirStaging.mkpath(QStringLiteral("."))) {
            if (erro) {
                *erro = t("error.temp_folder").arg(pastaDestino);
            }
            return false;
        }

        QList<int> indicesGravados;
        bool ok = percorrerVarreduraEntradas(
            motor, tabelas, abrir, token, progresso, erro,
            [&](int idx, const QString&, ICursorDados& cur) {
                const QString arqTemp = dirStaging.filePath(arquivosCsv.at(idx));
                if (!exportarCursorCsv(cur, arqTemp, separador, comBom, token, erro)) {
                    QFile::remove(arqTemp);
                    return false;
                }
                indicesGravados.append(idx);
                return true;
            });

        bool manterBackupStaging = false;
        if (ok) {
            QList<QPair<QString, QString>> backups;
            QList<QString> movidos;
            const QString dirBackupPath = dirStaging.filePath(QStringLiteral("backup"));
            QDir dirBackup(dirBackupPath);
            // Phase 1: reject directories and move pre-existing destination CSVs into staging backup
            // without deleting sources on rename failure.
            for (const int idx : indicesGravados) {
                const QString nomeArq = arquivosCsv.at(idx);
                const QString destinoFinal = dirAlvo.filePath(nomeArq);
                const QFileInfo destInfo(destinoFinal);
                if (destInfo.exists()) {
                    if (destInfo.isDir()) {
                        if (erro) {
                            *erro = t("error.folder_in_place")
                                        .arg(destinoFinal);
                        }
                        ok = false;
                        break;
                    }
                    if (!dirBackup.exists() && !dirBackup.mkpath(QStringLiteral("."))) {
                        if (erro) {
                            *erro = t("error.backup_folder")
                                        .arg(dirStagingPath);
                        }
                        ok = false;
                        break;
                    }
                    const QString bkpPath = dirBackup.filePath(nomeArq);
                    if (!renomearArquivoAtomico(destinoFinal, bkpPath, false, erro)) {
                        ok = false;
                        break;
                    }
                    backups.append({bkpPath, destinoFinal});
                }
            }
            // Phase 2: publish all newly staged CSVs.
            if (ok) {
                for (const int idx : indicesGravados) {
                    const QString nomeArq = arquivosCsv.at(idx);
                    const QString origemTemp = dirStaging.filePath(nomeArq);
                    const QString destinoFinal = dirAlvo.filePath(nomeArq);
                    if (!renomearArquivoAtomico(origemTemp, destinoFinal, false, erro)) {
                        ok = false;
                        break;
                    }
                    movidos.append(destinoFinal);
                }
            }
            // Rollback on any failure: remove newly published files and restore every backup
            // (never deleting backups on failed restore).
            if (!ok) {
                for (const QString& novo : movidos) {
                    if (!QFile::remove(novo) && QFileInfo::exists(novo)) {
                        manterBackupStaging = true;
                    }
                }
                for (const auto& par : backups) {
                    QString erroRestore;
                    if (!renomearArquivoAtomico(par.first, par.second, false, &erroRestore)) {
                        manterBackupStaging = true;
                    }
                }
                if (manterBackupStaging && erro) {
                    *erro = t("error.kept")
                                .arg(*erro, dirBackupPath);
                }
            }
        }
        if (!manterBackupStaging) {
            dirStaging.removeRecursively();
        }
        return ok;
    }

    bool salvarCopiaSqlite(const QString& origem, const QString& destino, QString* erro) {
        return salvarCopiaSqlite(origem, destino, {}, erro);
    }

    bool salvarCopiaSqlite(const QString& origem, const QString& destino,
                           const TokenCancelamento& token, QString* erro) {
        if (token.cancelado()) {
            if (erro) {
                *erro = t("error.cancelled");
            }
            return false;
        }
        if (origem.isEmpty() || !QFileInfo::exists(origem)) {
            if (erro) {
                *erro = t("error.source_missing");
            }
            return false;
        }
        if (mesmoCaminho(origem, destino)) {
            if (erro) {
                *erro = t("error.save_open");
            }
            return false;
        }
        const QFileInfo walInfo(origem + QStringLiteral("-wal"));
        if (walInfo.exists() && walInfo.size() > 0) {
            return salvarSnapshotWalSqlite(origem, destino, token, erro);
        }
        QFile in(origem);
        if (!in.open(QIODevice::ReadOnly)) {
            if (erro) {
                *erro = in.errorString();
            }
            return false;
        }
        QSaveFile out(destino);
        if (!out.open(QIODevice::WriteOnly)) {
            if (erro) {
                *erro = out.errorString();
            }
            return false;
        }
        while (!in.atEnd()) {
            if (token.cancelado()) {
                if (erro) {
                    *erro = t("error.cancelled");
                }
                out.cancelWriting();
                return false;
            }
            const QByteArray bloco = in.read(kTamanhoBlocoCopia);
            if (bloco.isEmpty() && in.error() != QFileDevice::NoError) {
                if (erro) {
                    *erro = in.errorString();
                }
                out.cancelWriting();
                return false;
            }
            if (!bloco.isEmpty() && !escreverBytes(out, bloco, erro)) {
                out.cancelWriting();
                return false;
            }
        }
        return confirmarArquivo(out, erro);
    }

} // namespace mdb2sql
