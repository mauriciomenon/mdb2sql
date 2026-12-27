#include "infra/Exportador.h"

#include "dominio/Formatacao.h"
#include "infra/CatalogoSqlite.h"
#include "infra/ClausulasSql.h"
#include "infra/DuckDbApi.h"
#include "infra/EscritorXlsx.h"

#include <QAtomicInt>
#include <QByteArray>
#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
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

        bool ehTipoAltaPrecisaoDuck(const QString& tipoUp) {
            return tipoUp == QLatin1StringView("HUGEINT") ||
                   tipoUp == QLatin1StringView("UHUGEINT") ||
                   tipoUp.startsWith(QLatin1StringView("DECIMAL(")) ||
                   tipoUp.startsWith(QLatin1StringView("NUMERIC(")) ||
                   tipoUp == QLatin1StringView("DECIMAL") ||
                   tipoUp == QLatin1StringView("NUMERIC");
        }

        // Only allow strictly canonicalized DuckDB types in post-load ALTER TABLE DDL.
        // Never interpolate untrusted schema strings (e.g., hostile SQLite pragma_table_info).
        QString normalizarPromocaoDuckDb(const QString& tipoUp) {
            if (tipoUp == QLatin1StringView("HUGEINT")) {
                return QStringLiteral("HUGEINT");
            }
            if (tipoUp == QLatin1StringView("UHUGEINT")) {
                return QStringLiteral("UHUGEINT");
            }
            constexpr QLatin1StringView kPrefixoDec("DECIMAL(");
            constexpr QLatin1StringView kPrefixoNum("NUMERIC(");
            qsizetype tamPrefixo = 0;
            if (tipoUp.startsWith(kPrefixoDec)) {
                tamPrefixo = kPrefixoDec.size();
            } else if (tipoUp.startsWith(kPrefixoNum)) {
                tamPrefixo = kPrefixoNum.size();
            } else {
                return {};
            }
            if (!tipoUp.endsWith(QLatin1Char(')'))) {
                return {};
            }
            const QString corpo =
                tipoUp.mid(tamPrefixo, tipoUp.size() - tamPrefixo - 1).trimmed();
            const QStringList partes = corpo.split(QLatin1Char(','));
            if (partes.isEmpty() || partes.size() > 2) {
                return {};
            }
            bool okP = false;
            const int prec = partes.at(0).trimmed().toInt(&okP);
            int esc = 0;
            bool okS = true;
            if (partes.size() == 2) {
                esc = partes.at(1).trimmed().toInt(&okS);
            }
            if (!okP || !okS || prec < 1 || prec > 38 || esc < 0 || esc > prec) {
                return {};
            }
            return QStringLiteral("DECIMAL(%1,%2)").arg(prec).arg(esc);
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
                const qulonglong parsed = v.toString().trimmed().toULongLong(&ok);
                if (ok) {
                    out = parsed;
                }
                return ok;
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
                const qlonglong parsed = v.toString().trimmed().toLongLong(&ok);
                if (ok) {
                    out = parsed;
                }
                return ok;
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

        bool extrairDoubleFinito(const QVariant& v, double& out) {
            if (v.typeId() == QMetaType::Bool || v.typeId() == QMetaType::QByteArray) {
                return false;
            }
            if (v.typeId() == QMetaType::Double || v.typeId() == QMetaType::Float) {
                const double d = v.toDouble();
                if (!std::isfinite(d)) {
                    return false;
                }
                out = d;
                return true;
            }
            if (v.typeId() == QMetaType::Int || v.typeId() == QMetaType::LongLong) {
                const qlonglong n = v.toLongLong();
                if (n < -kMaxInteiroDoubleExato || n > kMaxInteiroDoubleExato) {
                    return false;
                }
                out = static_cast<double>(n);
                return true;
            }
            if (v.typeId() == QMetaType::UInt || v.typeId() == QMetaType::ULongLong) {
                const qulonglong u = v.toULongLong();
                if (u > static_cast<qulonglong>(kMaxInteiroDoubleExato)) {
                    return false;
                }
                out = static_cast<double>(u);
                return true;
            }
            // Do not silently round exact string decimals or >53-bit integers into DOUBLE.
            return false;
        }

        bool salvarSnapshotWalSqlite(const QString& origem, const QString& destino,
                                     const TokenCancelamento& token, QString* erro) {
            if (token.cancelado()) {
                if (erro) {
                    *erro = QStringLiteral("Operacao cancelada.");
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
                    erroLocal = db.lastError().text();
                } else {
                    QSqlQuery q(db);
                    q.prepare(QStringLiteral("VACUUM INTO ?"));
                    q.addBindValue(staging);
                    if (q.exec()) {
                        ok = true;
                    } else {
                        erroLocal = q.lastError().text();
                    }
                    db.close();
                }
            }
            QSqlDatabase::removeDatabase(conn);

            if (!ok || token.cancelado()) {
                QFile::remove(staging);
                if (erro) {
                    *erro = token.cancelado() ? QStringLiteral("Operacao cancelada.") : erroLocal;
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
                return QString::fromLatin1(v.toByteArray().toHex());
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
                                          const QList<ColunaEsquema>* esquemaOpcional,
                                          const TokenCancelamento& token, QString* erroOut) {
            const QStringList colunas = cursor.colunas();
            const QList<bool> numericas = cursor.colunasNumericas();
            if (colunas.isEmpty()) {
                return true;
            }
            QStringList defs;
            QList<QString> tiposAlvo;
            QList<QPair<qsizetype, QString>> promocoesPosCarga;
            defs.reserve(colunas.size());
            tiposAlvo.reserve(colunas.size());
            for (qsizetype c = 0; c < colunas.size(); ++c) {
                QString tipoDuck = QStringLiteral("VARCHAR");
                if (esquemaOpcional) {
                    for (const ColunaEsquema& ce : *esquemaOpcional) {
                        if (ce.nome == colunas.at(c)) {
                            const QString tUp = ce.tipo.trimmed().toUpper();
                            if (tUp == QLatin1StringView("UBIGINT")) {
                                tipoDuck = QStringLiteral("UBIGINT");
                            } else if (ehTipoAltaPrecisaoDuck(tUp)) {
                                // Stream exact decimal/128-bit text via VARCHAR, then promote cleanly.
                                tipoDuck = QStringLiteral("VARCHAR");
                                const QString promSegura = normalizarPromocaoDuckDb(tUp);
                                if (!promSegura.isEmpty()) {
                                    promocoesPosCarga.append({c, promSegura});
                                }
                            } else if (ehTipoInteiroAssinadoSql(tUp)) {
                                tipoDuck = QStringLiteral("BIGINT");
                            } else if (ce.ehNumerica) {
                                tipoDuck = QStringLiteral("DOUBLE");
                            } else if (tUp.contains(QLatin1StringView("BLOB")) ||
                                       tUp.contains(QLatin1StringView("BYTEA")) ||
                                       tUp.contains(QLatin1StringView("BINARY"))) {
                                tipoDuck = QStringLiteral("BLOB");
                            } else if (tUp.contains(QLatin1StringView("TIMESTAMP")) ||
                                       tUp.contains(QLatin1StringView("DATETIME"))) {
                                tipoDuck = QStringLiteral("TIMESTAMP");
                            } else if (tUp == QLatin1StringView("DATE")) {
                                tipoDuck = QStringLiteral("DATE");
                            } else if (tUp == QLatin1StringView("TIME")) {
                                tipoDuck = QStringLiteral("TIME");
                            }
                            break;
                        }
                    }
                } else if (c < numericas.size() && numericas.at(c)) {
                    tipoDuck = QStringLiteral("BIGINT");
                }
                tiposAlvo.append(tipoDuck);
                defs.append(
                    QStringLiteral("%1 %2").arg(citarIdentificadorSql(colunas.at(c)), tipoDuck));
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
                             QStringLiteral("Erro ao criar tabela DuckDB"))) {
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
                                : QStringLiteral("Erro ao iniciar gravador DuckDB"));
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
            while (cursor.proximo()) {
                if ((lidas & 0xFF) == 0 && token.cancelado()) {
                    ok = false;
                    if (erroOut) {
                        *erroOut = QStringLiteral("Exportacao cancelada.");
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
                    const QString& tipo = tiposAlvo.at(c);
                    if (tipo == QLatin1StringView("BIGINT")) {
                        qlonglong n = 0;
                        if (extrairInt64Exato(v, n)) {
                            if (n < 0) {
                                viuNegativo[c] = true;
                            }
                        } else {
                            qulonglong u = 0;
                            double d = 0.0;
                            if (extrairUInt64Exato(v, u)) {
                                if (!viuNegativo.at(c)) {
                                    ajustesTipo.append({c, QStringLiteral("UBIGINT")});
                                } else {
                                    ajustesTipo.append({c, QStringLiteral("VARCHAR")});
                                    promocoesPosCarga.append({c, QStringLiteral("HUGEINT")});
                                }
                            } else if (extrairDoubleFinito(v, d)) {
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
                        if (!extrairDoubleFinito(v, d)) {
                            ajustesTipo.append({c, QStringLiteral("VARCHAR")});
                        }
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
                                    : QStringLiteral("Erro ao sincronizar gravador DuckDB"));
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
                                         QStringLiteral("Erro ao ajustar tipo de coluna DuckDB"))) {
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
                        extrairDoubleFinito(v, d);
                        st = api.append_double(appender, d);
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
                                : QStringLiteral("Erro ao gravar linha no DuckDB"));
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
                                : QStringLiteral("Erro ao finalizar gravacao DuckDB"));
                    }
                }
                api.appender_destroy(&appender);
            }
            if (ok && !promocoesPosCarga.isEmpty()) {
                for (const auto& prom : promocoesPosCarga) {
                    const QString alterSql =
                        QStringLiteral("ALTER TABLE %1 ALTER COLUMN %2 SET DATA TYPE %3")
                            .arg(citarIdentificadorSql(nomeTabela),
                                 citarIdentificadorSql(colunas.at(prom.first)), prom.second);
                    const QByteArray ddlUtf8 = alterSql.toUtf8();
                    duckdb_result_c resProm{};
                    // Best-effort promotion: keep exact VARCHAR if source had mixed dirty text.
                    api.query(conn, ddlUtf8.constData(), &resProm);
                    api.destroy_result(&resProm);
                }
            }
            return ok;
        }

        QVariant normalizarValorParaSqlite(const QVariant& v) {
            if (v.typeId() == QMetaType::ULongLong &&
                v.toULongLong() >
                    static_cast<qulonglong>((std::numeric_limits<qlonglong>::max)())) {
                return QString::number(v.toULongLong());
            }
            return v;
        }

        bool gravarCursorNaTabelaSqlite(QSqlDatabase& db, const QString& nomeTabela,
                                        ICursorDados& cursor, const TokenCancelamento& token,
                                        QString* erroOut) {
            const QStringList cols = cursor.colunas();
            if (cols.isEmpty()) {
                return true;
            }
            // Empty declared type gives SQLite BLOB/NONE affinity: every row preserves its exact
            // storage class (INTEGER, REAL, TEXT, BLOB, NULL) without rounding >53-bit ints or
            // coercing leading-zero strings on any row.
            QStringList defs;
            QStringList ph;
            defs.reserve(cols.size());
            ph.reserve(cols.size());
            for (qsizetype i = 0; i < cols.size(); ++i) {
                defs.append(citarIdentificadorSql(cols.at(i)));
                ph.append(QStringLiteral("?"));
            }

            const QString tabAlvo =
                nomeTabela.trimmed().isEmpty() ? QStringLiteral("resultado") : nomeTabela;
            QSqlQuery ddl(db);
            if (!ddl.exec(QStringLiteral("CREATE TABLE %1 (%2)")
                              .arg(citarIdentificadorSql(tabAlvo),
                                   defs.join(QStringLiteral(", "))))) {
                if (erroOut) {
                    *erroOut = ddl.lastError().text();
                }
                return false;
            }

            QSqlQuery ins(db);
            if (!ins.prepare(QStringLiteral("INSERT INTO %1 VALUES (%2)")
                                 .arg(citarIdentificadorSql(tabAlvo),
                                      ph.join(QStringLiteral(", "))))) {
                if (erroOut) {
                    *erroOut = ins.lastError().text();
                }
                return false;
            }

            qint64 lidas = 0;
            while (cursor.proximo()) {
                if ((lidas & 0xFF) == 0 && token.cancelado()) {
                    if (erroOut) {
                        *erroOut = QStringLiteral("Exportacao cancelada.");
                    }
                    return false;
                }
                ++lidas;
                for (qsizetype c = 0; c < cols.size(); ++c) {
                    ins.addBindValue(normalizarValorParaSqlite(cursor.valor(static_cast<int>(c))));
                }
                if (!ins.exec()) {
                    if (erroOut) {
                        *erroOut = ins.lastError().text();
                    }
                    return false;
                }
            }
            if (!cursor.erro().isEmpty()) {
                if (erroOut) {
                    *erroOut = cursor.erro();
                }
                return false;
            }
            return true;
        }

        bool executarGravacaoSqliteAtomica(
            const QString& destino, const QString& prefixoStaging, QString* erroOut,
            const std::function<bool(QSqlDatabase&)>& corpo) {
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
                        *erroOut = db.lastError().text();
                    }
                } else {
                    QSqlQuery q(db);
                    q.exec(QStringLiteral("PRAGMA synchronous = OFF"));
                    if (!q.exec(QStringLiteral("BEGIN TRANSACTION"))) {
                        ok = false;
                        if (erroOut) {
                            *erroOut = q.lastError().text();
                        }
                    }
                    if (ok) {
                        ok = corpo(db);
                    }
                    if (ok) {
                        ok = q.exec(QStringLiteral("COMMIT"));
                        if (!ok && erroOut) {
                            *erroOut = q.lastError().text();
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
                destino, QStringLiteral("cur2sql"), erroOut, [&](QSqlDatabase& db) {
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
                    *erro = QStringLiteral("Falha ao gravar arquivo de destino (erro Win32 %1): %2")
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
                *erro = QStringLiteral("Pasta de destino nao encontrada: %1")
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
                    *erro = QStringLiteral("Exportacao cancelada.");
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
                    QStringLiteral("Nao e possivel sobrescrever o arquivo atualmente aberto.");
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
                    QStringLiteral("Nao e possivel sobrescrever o arquivo atualmente aberto.");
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
                    *erro = QStringLiteral("Exportacao cancelada.");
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
                    *erro = QStringLiteral("Nenhum banco aberto");
                }
                return false;
            }
            if (!destino.isEmpty() && mesmoCaminho(motor.caminho(), destino)) {
                if (erro) {
                    *erro =
                        QStringLiteral("Nao e possivel sobrescrever o arquivo atualmente aberto.");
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
                               : QStringLiteral("Falha ao criar arquivo DuckDB"));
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
                *erro = QStringLiteral("Falha ao conectar ao arquivo DuckDB de destino.");
            }
            if (ok) {
                ok = corpo(api, conn);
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
            IMotorBanco& motor, const QList<EntradaCatalogo>& entradas, bool pularVisoes,
            bool pedirEsquema, const TokenCancelamento& token,
            const CallbackProgressoExportacao& progresso, QString* erro,
            const std::function<bool(int indice, const EntradaCatalogo& ent, ICursorDados& cur,
                                     const QList<ColunaEsquema>& esq)>& consumidor) {
            const int total = static_cast<int>(entradas.size());
            for (int i = 0; i < total; ++i) {
                if (token.cancelado()) {
                    if (erro) {
                        *erro = QStringLiteral("Exportacao cancelada.");
                    }
                    return false;
                }
                const EntradaCatalogo& ent = entradas.at(i);
                if (pularVisoes && ent.visao) {
                    continue;
                }
                if (progresso) {
                    progresso(i + 1, total, ent.nome);
                }
                QList<ColunaEsquema> esq;
                auto cur = motor.abrirCursorVarredura(ent.nome, pedirEsquema ? &esq : nullptr);
                if (!cur) {
                    if (ent.visao) {
                        continue;
                    }
                    if (erro) {
                        *erro = QStringLiteral("%1: %2").arg(ent.nome, motor.erro());
                    }
                    return false;
                }
                if (!consumidor(i, ent, *cur, esq)) {
                    // Only skip broken-view cursor read errors; never swallow disk/writer failures.
                    if (ent.visao && !token.cancelado() && !cur->erro().isEmpty()) {
                        if (erro) {
                            erro->clear();
                        }
                        continue;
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
                return gravarCursorParaTabelaDuckDb(api, conn, tabAlvo, cursor, nullptr, token,
                                                    erro);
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

    bool exportarBancoXlsx(IMotorBanco& motor, const QString& destino,
                           const TokenCancelamento& token,
                           const CallbackProgressoExportacao& progresso, QString* erro) {
        const auto entradas = obterEntradasParaExportar(motor, destino, erro);
        if (!entradas) {
            return false;
        }

        EscritorXlsx xlsx;
        if (!xlsx.abrir(destino, erro)) {
            return false;
        }
        const bool ok = percorrerVarreduraEntradas(
            motor, *entradas, false, false, token, progresso, erro,
            [&](int, const EntradaCatalogo& ent, ICursorDados& cur, const QList<ColunaEsquema>&) {
                return xlsx.escreverCursor(ent.nome, cur, token, erro);
            });
        if (!ok) {
            xlsx.cancelar();
            return false;
        }
        return xlsx.finalizar(erro);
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

        QList<ColunaEsquema> inferirEsquemaPaginaDuckDb(const PaginaDados& pagina) {
            QList<ColunaEsquema> esq;
            esq.reserve(pagina.colunas.size());
            for (qsizetype c = 0; c < pagina.colunas.size(); ++c) {
                ColunaEsquema col;
                col.nome = pagina.colunas.at(c);
                col.ehNumerica =
                    (c < pagina.ehNumerica.size()) ? pagina.ehNumerica.at(c) : false;
                bool viuBlob = false;
                bool viuOutro = false;
                for (const QVariantList& row : pagina.linhas) {
                    const QVariant v = row.value(c);
                    if (!v.isValid() || v.isNull()) {
                        continue;
                    }
                    if (v.typeId() == QMetaType::QByteArray) {
                        viuBlob = true;
                    } else {
                        viuOutro = true;
                    }
                }
                if (viuBlob && !viuOutro) {
                    col.tipo = QStringLiteral("BLOB");
                    col.ehNumerica = false;
                } else if (col.ehNumerica) {
                    col.tipo = QStringLiteral("BIGINT");
                } else {
                    col.tipo = QStringLiteral("VARCHAR");
                }
                esq.append(std::move(col));
            }
            return esq;
        }

        bool percorrerAbasExportacao(
            const QList<QPair<QString, PaginaDados>>& abas, const TokenCancelamento& token,
            QString* erro,
            const std::function<bool(const QString&, const PaginaDados&, ICursorDados&)>&
                gravarTabela) {
            QSet<QString> usados;
            for (const auto& par : abas) {
                if (token.cancelado()) {
                    if (erro) {
                        *erro = QStringLiteral("Exportacao cancelada.");
                    }
                    return false;
                }
                const QString nomeTab = nomeTabelaExportUnico(par.first, usados);
                CursorPaginaDados cur(par.second);
                if (!gravarTabela(nomeTab, par.second, cur)) {
                    return false;
                }
            }
            return true;
        }

    } // namespace

    bool exportarPaginasFormato(const QList<QPair<QString, PaginaDados>>& abas,
                                const QString& destino, const TokenCancelamento& token,
                                QString* erro) {
        const QString ext = QFileInfo(destino).suffix().toLower();
        if (ext == QLatin1StringView("duckdb") || ext == QLatin1StringView("ddb")) {
            return executarGravacaoDuckDbAtomica(
                destino, QStringLiteral("pages2duck"), erro,
                [&](const DuckDbApi& api, duckdb_connection_c conn) {
                    return percorrerAbasExportacao(
                        abas, token, erro,
                        [&](const QString& nomeTab, const PaginaDados& pag, ICursorDados& cur) {
                            const QList<ColunaEsquema> esq = inferirEsquemaPaginaDuckDb(pag);
                            return gravarCursorParaTabelaDuckDb(api, conn, nomeTab, cur, &esq,
                                                                token, erro);
                        });
                });
        }
        if (ext == QLatin1StringView("sqlite") || ext == QLatin1StringView("sqlite3") ||
            ext == QLatin1StringView("db")) {
            return executarGravacaoSqliteAtomica(
                destino, QStringLiteral("pages2sql"), erro, [&](QSqlDatabase& db) {
                    return percorrerAbasExportacao(
                        abas, token, erro,
                        [&](const QString& nomeTab, const PaginaDados&, ICursorDados& cur) {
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
        if (!entradas) {
            return false;
        }

        return executarGravacaoDuckDbAtomica(
            destino, QStringLiteral("db2duck"), erro,
            [&](const DuckDbApi& api, duckdb_connection_c conn) {
                return percorrerVarreduraEntradas(
                    motor, *entradas, false, true, token, progresso, erro,
                    [&](int, const EntradaCatalogo& ent, ICursorDados& cur,
                        const QList<ColunaEsquema>& esq) {
                        if (!gravarCursorParaTabelaDuckDb(api, conn, ent.nome, cur, &esq, token,
                                                          erro)) {
                            if (ent.visao && !token.cancelado() && !cur.erro().isEmpty()) {
                                // Drop partial table if a broken view failed mid-read.
                                const QByteArray dropSql =
                                    QStringLiteral("DROP TABLE IF EXISTS %1")
                                        .arg(citarIdentificadorSql(ent.nome))
                                        .toUtf8();
                                duckdb_result_c dropRes{};
                                api.query(conn, dropSql.constData(), &dropRes);
                                api.destroy_result(&dropRes);
                            }
                            return false;
                        }
                        return true;
                    });
            });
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
        if (!entradas) {
            return false;
        }

        QDir dirAlvo(pastaDestino);
        if (!dirAlvo.exists() && !dirAlvo.mkpath(QStringLiteral("."))) {
            if (erro) {
                *erro = QStringLiteral("Nao foi possivel criar a pasta: %1").arg(pastaDestino);
            }
            return false;
        }

        QStringList nomesTabelas;
        for (const EntradaCatalogo& ent : *entradas) {
            nomesTabelas.append(ent.nome);
        }
        const QStringList arquivosCsv = nomesArquivosCsv(nomesTabelas);

        const int seq = contadorExportStaging.fetchAndAddRelaxed(1);
        const QString nomeStaging =
            QStringLiteral(".mdb2sql-csvdir-%1-%2").arg(QCoreApplication::applicationPid()).arg(seq);
        const QString dirStagingPath = dirAlvo.filePath(nomeStaging);
        QDir dirStaging(dirStagingPath);
        if (!dirStaging.mkpath(QStringLiteral("."))) {
            if (erro) {
                *erro = QStringLiteral("Falha ao criar pasta temporaria em %1").arg(pastaDestino);
            }
            return false;
        }

        QList<int> indicesGravados;
        bool ok = percorrerVarreduraEntradas(
            motor, *entradas, false, false, token, progresso, erro,
            [&](int idx, const EntradaCatalogo&, ICursorDados& cur, const QList<ColunaEsquema>&) {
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
                            *erro = QStringLiteral(
                                        "Destino conflita com uma pasta existente: %1")
                                        .arg(destinoFinal);
                        }
                        ok = false;
                        break;
                    }
                    if (!dirBackup.exists() && !dirBackup.mkpath(QStringLiteral("."))) {
                        if (erro) {
                            *erro = QStringLiteral("Falha ao criar pasta de backup em %1")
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
                    *erro = QStringLiteral("%1 (arquivos anteriores preservados em %2)")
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
                *erro = QStringLiteral("Operacao cancelada.");
            }
            return false;
        }
        if (origem.isEmpty() || !QFileInfo::exists(origem)) {
            if (erro) {
                *erro = QStringLiteral("Arquivo de origem nao encontrado.");
            }
            return false;
        }
        if (mesmoCaminho(origem, destino)) {
            if (erro) {
                *erro = QStringLiteral("Nao e possivel sobrescrever o arquivo atualmente aberto.");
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
                    *erro = QStringLiteral("Operacao cancelada.");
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
