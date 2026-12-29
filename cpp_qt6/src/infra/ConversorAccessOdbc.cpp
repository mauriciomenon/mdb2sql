#include "infra/ConversorAccessOdbc.h"

#include "dominio/Formatacao.h"
#include "infra/ClausulasSql.h"
#include "infra/Exportador.h"
#include "infra/GravadorSqlite.h"

#include <QAtomicInt>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>

#include <algorithm>
#include <vector>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <sql.h>
#include <sqlext.h>
#endif

namespace mdb2sql {

    namespace {

        constexpr auto kNomeDriverAccess = "Microsoft Access Driver (*.mdb, *.accdb)";

    } // namespace

    QString montarConexaoOdbcAccess(const QString& caminhoAccess) {
        QString dbq = QDir::toNativeSeparators(QFileInfo(caminhoAccess).absoluteFilePath());
        if (dbq.contains(QLatin1Char(';')) || dbq.contains(QLatin1Char('{')) ||
            dbq.contains(QLatin1Char('}'))) {
            dbq.replace(QStringLiteral("}"), QStringLiteral("}}"));
            dbq = QStringLiteral("{%1}").arg(dbq);
        }
        return QStringLiteral("Driver={%1};Dbq=%2;ReadOnly=1;")
            .arg(QLatin1StringView(kNomeDriverAccess), dbq);
    }

#ifndef Q_OS_WIN

    bool driverOdbcAccessInstalado() {
        return false;
    }

    ResultadoConversaoAccess converterAccessViaOdbc(
        const QString&, const QString&, const std::function<bool()>&,
        const std::function<void(int, int, const QString&)>&) {
        ResultadoConversaoAccess res;
        res.erro = QStringLiteral("ODBC Access disponível apenas no Windows.");
        return res;
    }

#else

    namespace {

        constexpr int kDigitosFloat = 7; // decimal digits an Access Single holds
        constexpr qsizetype kBlocoLeituraOdbcChars = 4096;
        constexpr qsizetype kBlocoLeituraOdbcBytes = 8192;
        QAtomicInt contadorSqliteOdbc;

        bool retornoOdbcOk(SQLRETURN rc) {
            return rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO;
        }

        QString extrairDiagnosticoOdbc(SQLSMALLINT tipoHandle, SQLHANDLE handle) {
            QStringList partes;
            SQLWCHAR sqlState[8]{};
            SQLINTEGER nativeErr = 0;
            SQLWCHAR msgBuf[1024]{};
            SQLSMALLINT msgLen = 0;
            for (SQLSMALLINT i = 1; i <= 4; ++i) {
                const SQLRETURN rc = SQLGetDiagRecW(
                    tipoHandle, handle, i, sqlState, &nativeErr, msgBuf,
                    static_cast<SQLSMALLINT>(sizeof(msgBuf) / sizeof(SQLWCHAR)), &msgLen);
                if (!retornoOdbcOk(rc) || msgLen <= 0) {
                    break;
                }
                partes.append(QString::fromWCharArray(reinterpret_cast<const wchar_t*>(msgBuf),
                                                      static_cast<qsizetype>(msgLen))
                                  .trimmed());
            }
            return partes.isEmpty() ? QStringLiteral("Erro ODBC desconhecido")
                                    : partes.join(QStringLiteral(" | "));
        }

        QString mapearTipoSqlOdbc(SQLSMALLINT dataType, SQLINTEGER columnSize,
                                  SQLSMALLINT decimalDigits) {
            switch (dataType) {
                case SQL_BIT:
                    return QStringLiteral("BOOLEAN");
                case SQL_TINYINT:
                    return QStringLiteral("TINYINT");
                case SQL_SMALLINT:
                    return QStringLiteral("SMALLINT");
                case SQL_INTEGER:
                    return QStringLiteral("INTEGER");
                case SQL_BIGINT:
                    return QStringLiteral("BIGINT");
                case SQL_REAL:
                    return QStringLiteral("REAL");
                case SQL_FLOAT:
                case SQL_DOUBLE:
                    return QStringLiteral("DOUBLE");
                case SQL_DECIMAL:
                case SQL_NUMERIC:
                    return tipoDecimalSqlite(static_cast<int>(columnSize), decimalDigits);
                case SQL_BINARY:
                case SQL_VARBINARY:
                case SQL_LONGVARBINARY:
                    return QStringLiteral("BLOB");
                case SQL_TYPE_DATE:
                case 9: // SQL_DATE legacy
                    return QStringLiteral("DATE");
                case SQL_TYPE_TIME:
                case 10: // SQL_TIME legacy
                    return QStringLiteral("TIME");
                case SQL_TYPE_TIMESTAMP:
                case 11: // SQL_TIMESTAMP legacy
                    return QStringLiteral("DATETIME");
                default:
                    return QStringLiteral("TEXT");
            }
        }

        QString lerTextoColunaOdbc(SQLHSTMT stmt, SQLUSMALLINT col1Based, bool& ehNulo,
                                   bool& okOut) {
            ehNulo = false;
            okOut = true;
            QString acumulado;
            std::vector<SQLWCHAR> buf(kBlocoLeituraOdbcChars, 0);
            for (;;) {
                SQLLEN ind = 0;
                const SQLRETURN rc = SQLGetData(
                    stmt, col1Based, SQL_C_WCHAR, buf.data(),
                    static_cast<SQLLEN>(buf.size() * sizeof(SQLWCHAR)), &ind);
                if (rc == SQL_NO_DATA) {
                    break;
                }
                if (!retornoOdbcOk(rc)) {
                    okOut = false;
                    return {};
                }
                if (ind == SQL_NULL_DATA) {
                    ehNulo = true;
                    return {};
                }
                qsizetype charsLidos = 0;
                if (ind == SQL_NO_TOTAL ||
                    ind >= static_cast<SQLLEN>(buf.size() * sizeof(SQLWCHAR))) {
                    charsLidos = static_cast<qsizetype>(buf.size()) - 1;
                } else if (ind > 0) {
                    charsLidos =
                        static_cast<qsizetype>(ind / static_cast<SQLLEN>(sizeof(SQLWCHAR)));
                }
                if (charsLidos > 0) {
                    acumulado.append(QString::fromWCharArray(
                        reinterpret_cast<const wchar_t*>(buf.data()), charsLidos));
                }
                if (rc == SQL_SUCCESS) {
                    break;
                }
            }
            return acumulado.isNull() ? QStringLiteral("") : acumulado;
        }

        QByteArray lerBlobColunaOdbc(SQLHSTMT stmt, SQLUSMALLINT col1Based, bool& ehNulo,
                                     bool& okOut) {
            ehNulo = false;
            okOut = true;
            QByteArray acumulado;
            QByteArray buf(kBlocoLeituraOdbcBytes, char(0));
            for (;;) {
                SQLLEN ind = 0;
                const SQLRETURN rc = SQLGetData(stmt, col1Based, SQL_C_BINARY, buf.data(),
                                                static_cast<SQLLEN>(buf.size()), &ind);
                if (rc == SQL_NO_DATA) {
                    break;
                }
                if (!retornoOdbcOk(rc)) {
                    okOut = false;
                    return {};
                }
                if (ind == SQL_NULL_DATA) {
                    ehNulo = true;
                    return {};
                }
                qsizetype lidos = 0;
                if (ind == SQL_NO_TOTAL || ind > buf.size()) {
                    lidos = buf.size();
                } else if (ind > 0) {
                    lidos = static_cast<qsizetype>(ind);
                }
                if (lidos > 0) {
                    acumulado.append(buf.constData(), lidos);
                }
                if (rc == SQL_SUCCESS) {
                    break;
                }
            }
            return acumulado.isNull() ? QByteArray("", 0) : acumulado;
        }

        QVariant lerValorTipadoOdbc(SQLHSTMT stmt, SQLUSMALLINT col1Based,
                                    const QString& tipoSqlite, bool& okOut) {
            okOut = true;
            if (ehTipoInteiroSqlite(tipoSqlite) || ehTipoBooleanoSqlite(tipoSqlite)) {
                SQLBIGINT val = 0;
                SQLLEN ind = 0;
                const SQLRETURN rc =
                    SQLGetData(stmt, col1Based, SQL_C_SBIGINT, &val, sizeof(val), &ind);
                if (!retornoOdbcOk(rc)) {
                    okOut = false;
                    return {};
                }
                return (ind == SQL_NULL_DATA) ? QVariant()
                                              : QVariant(static_cast<qlonglong>(val));
            }
            if (tipoSqlite == QLatin1StringView("REAL")) {
                // Single: 0.1 stays 0.1 (as mdbtools reads it), not the widened 0.10000000149011612.
                float val = 0.0F;
                SQLLEN ind = 0;
                const SQLRETURN rc =
                    SQLGetData(stmt, col1Based, SQL_C_FLOAT, &val, sizeof(val), &ind);
                if (!retornoOdbcOk(rc)) {
                    okOut = false;
                    return {};
                }
                return (ind == SQL_NULL_DATA)
                           ? QVariant()
                           : QVariant(QByteArray::number(val, 'g', kDigitosFloat).toDouble());
            }
            if (tipoSqlite == QLatin1StringView("DOUBLE")) {
                double val = 0.0;
                SQLLEN ind = 0;
                const SQLRETURN rc =
                    SQLGetData(stmt, col1Based, SQL_C_DOUBLE, &val, sizeof(val), &ind);
                if (!retornoOdbcOk(rc)) {
                    okOut = false;
                    return {};
                }
                return (ind == SQL_NULL_DATA) ? QVariant() : QVariant(val);
            }
            if (tipoSqlite == QLatin1StringView("BLOB")) {
                bool nulo = false;
                const QByteArray bytes = lerBlobColunaOdbc(stmt, col1Based, nulo, okOut);
                return (!okOut || nulo) ? QVariant() : QVariant(bytes);
            }
            bool nulo = false;
            const QString txt = lerTextoColunaOdbc(stmt, col1Based, nulo, okOut);
            return (!okOut || nulo) ? QVariant() : QVariant(txt);
        }

        struct ColOdbcInfo {
            QString nome;
            QString tipoSqlite;
        };

        struct TabOdbcInfo {
            QString nome;
            QList<ColOdbcInfo> colunas;
        };

        QString citarIdentAccess(const QString& nome) {
            QString s = nome;
            s.replace(QStringLiteral("]"), QStringLiteral("]]"));
            return QStringLiteral("[%1]").arg(s);
        }

    } // namespace

    bool driverOdbcAccessInstalado() {
        SQLHENV env = SQL_NULL_HENV;
        if (!retornoOdbcOk(SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &env))) {
            return false;
        }
        SQLSetEnvAttr(env, SQL_ATTR_ODBC_VERSION, reinterpret_cast<SQLPOINTER>(SQL_OV_ODBC3), 0);
        bool encontrado = false;
        SQLWCHAR desc[512]{};
        SQLSMALLINT descLen = 0;
        SQLSMALLINT dir = SQL_FETCH_FIRST;
        while (retornoOdbcOk(SQLDriversW(env, dir, desc,
                                         static_cast<SQLSMALLINT>(sizeof(desc) / sizeof(SQLWCHAR)),
                                         &descLen, nullptr, 0, nullptr))) {
            dir = SQL_FETCH_NEXT;
            const qsizetype maxChars = static_cast<qsizetype>(std::size(desc)) - 1;
            const qsizetype lenSeguro =
                std::clamp(static_cast<qsizetype>(descLen), qsizetype{0}, maxChars);
            const QString nome =
                QString::fromWCharArray(reinterpret_cast<const wchar_t*>(desc), lenSeguro)
                    .trimmed();
            if (nome.compare(QLatin1StringView(kNomeDriverAccess), Qt::CaseInsensitive) == 0) {
                encontrado = true;
                break;
            }
        }
        SQLFreeHandle(SQL_HANDLE_ENV, env);
        return encontrado;
    }

    ResultadoConversaoAccess converterAccessViaOdbc(
        const QString& caminhoAccess, const QString& destinoSqlite,
        const std::function<bool()>& cancelado,
        const std::function<void(int, int, const QString&)>& progresso) {
        ResultadoConversaoAccess res;
        res.backendUsado = QStringLiteral("Access (ODBC)");

        SQLHENV env = SQL_NULL_HENV;
        if (!retornoOdbcOk(SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &env))) {
            res.erro = QStringLiteral("Falha ao alocar ambiente ODBC.");
            return res;
        }
        SQLSetEnvAttr(env, SQL_ATTR_ODBC_VERSION, reinterpret_cast<SQLPOINTER>(SQL_OV_ODBC3), 0);

        SQLHDBC dbc = SQL_NULL_HDBC;
        if (!retornoOdbcOk(SQLAllocHandle(SQL_HANDLE_DBC, env, &dbc))) {
            res.erro = extrairDiagnosticoOdbc(SQL_HANDLE_ENV, env);
            SQLFreeHandle(SQL_HANDLE_ENV, env);
            return res;
        }
        SQLSetConnectAttr(dbc, SQL_ATTR_ACCESS_MODE,
                          reinterpret_cast<SQLPOINTER>(SQL_MODE_READ_ONLY), 0);

        const std::wstring connWide = montarConexaoOdbcAccess(caminhoAccess).toStdWString();
        SQLWCHAR outConn[1024]{};
        SQLSMALLINT outConnLen = 0;
        const SQLRETURN rcConn = SQLDriverConnectW(
            dbc, nullptr, const_cast<SQLWCHAR*>(reinterpret_cast<const SQLWCHAR*>(connWide.c_str())),
            static_cast<SQLSMALLINT>(connWide.size()), outConn,
            static_cast<SQLSMALLINT>(sizeof(outConn) / sizeof(SQLWCHAR)), &outConnLen,
            SQL_DRIVER_NOPROMPT);
        if (!retornoOdbcOk(rcConn)) {
            res.erro = extrairDiagnosticoOdbc(SQL_HANDLE_DBC, dbc);
            SQLFreeHandle(SQL_HANDLE_DBC, dbc);
            SQLFreeHandle(SQL_HANDLE_ENV, env);
            return res;
        }

        auto fecharOdbc = [&]() {
            if (dbc != SQL_NULL_HDBC) {
                SQLDisconnect(dbc);
                SQLFreeHandle(SQL_HANDLE_DBC, dbc);
                dbc = SQL_NULL_HDBC;
            }
            if (env != SQL_NULL_HENV) {
                SQLFreeHandle(SQL_HANDLE_ENV, env);
                env = SQL_NULL_HENV;
            }
        };

        // 1. Enumerate user tables via SQLTablesW
        QStringList nomesTabelas;
        {
            SQLHSTMT stmtTabs = SQL_NULL_HSTMT;
            if (!retornoOdbcOk(SQLAllocHandle(SQL_HANDLE_STMT, dbc, &stmtTabs))) {
                res.erro = extrairDiagnosticoOdbc(SQL_HANDLE_DBC, dbc);
                fecharOdbc();
                return res;
            }
            std::wstring tipoTable = L"TABLE";
            if (!retornoOdbcOk(SQLTablesW(
                    stmtTabs, nullptr, 0, nullptr, 0, nullptr, 0,
                    reinterpret_cast<SQLWCHAR*>(tipoTable.data()),
                    static_cast<SQLSMALLINT>(tipoTable.size())))) {
                res.erro = extrairDiagnosticoOdbc(SQL_HANDLE_STMT, stmtTabs);
                SQLFreeHandle(SQL_HANDLE_STMT, stmtTabs);
                fecharOdbc();
                return res;
            }
            for (;;) {
                const SQLRETURN rcTab = SQLFetch(stmtTabs);
                if (rcTab == SQL_NO_DATA) {
                    break;
                }
                if (!retornoOdbcOk(rcTab)) {
                    res.erro = extrairDiagnosticoOdbc(SQL_HANDLE_STMT, stmtTabs);
                    SQLFreeHandle(SQL_HANDLE_STMT, stmtTabs);
                    fecharOdbc();
                    return res;
                }
                bool nulo = false;
                bool okCol = true;
                const QString nome = lerTextoColunaOdbc(stmtTabs, 3, nulo, okCol);
                if (!okCol) {
                    res.erro = extrairDiagnosticoOdbc(SQL_HANDLE_STMT, stmtTabs);
                    SQLFreeHandle(SQL_HANDLE_STMT, stmtTabs);
                    fecharOdbc();
                    return res;
                }
                if (nulo || nome.isEmpty() ||
                    nome.startsWith(QStringLiteral("MSys"), Qt::CaseInsensitive) ||
                    nome.startsWith(QLatin1Char('~'))) {
                    continue;
                }
                nomesTabelas.append(nome);
            }
            SQLFreeHandle(SQL_HANDLE_STMT, stmtTabs);
        }
        std::sort(nomesTabelas.begin(), nomesTabelas.end(), [](const QString& a, const QString& b) {
            return a.compare(b, Qt::CaseInsensitive) < 0;
        });

        // 2. Enumerate columns per table via SQLColumnsW (filter exact TABLE_NAME to prevent _/% wildcard matches)
        QList<TabOdbcInfo> tabelas;
        tabelas.reserve(nomesTabelas.size());
        for (const QString& nomeTab : nomesTabelas) {
            if (cancelado && cancelado()) {
                res.cancelado = true;
                fecharOdbc();
                return res;
            }
            SQLHSTMT stmtCols = SQL_NULL_HSTMT;
            if (!retornoOdbcOk(SQLAllocHandle(SQL_HANDLE_STMT, dbc, &stmtCols))) {
                res.erro = extrairDiagnosticoOdbc(SQL_HANDLE_DBC, dbc);
                fecharOdbc();
                return res;
            }
            std::wstring wTab = nomeTab.toStdWString();
            TabOdbcInfo infoTab;
            infoTab.nome = nomeTab;
            if (!retornoOdbcOk(SQLColumnsW(
                    stmtCols, nullptr, 0, nullptr, 0,
                    reinterpret_cast<SQLWCHAR*>(wTab.data()),
                    static_cast<SQLSMALLINT>(wTab.size()), nullptr, 0))) {
                res.erro = extrairDiagnosticoOdbc(SQL_HANDLE_STMT, stmtCols);
                SQLFreeHandle(SQL_HANDLE_STMT, stmtCols);
                fecharOdbc();
                return res;
            }
            for (;;) {
                const SQLRETURN rcCol = SQLFetch(stmtCols);
                if (rcCol == SQL_NO_DATA) {
                    break;
                }
                if (!retornoOdbcOk(rcCol)) {
                    res.erro = extrairDiagnosticoOdbc(SQL_HANDLE_STMT, stmtCols);
                    SQLFreeHandle(SQL_HANDLE_STMT, stmtCols);
                    fecharOdbc();
                    return res;
                }
                bool tabNulo = false;
                bool okTab = true;
                const QString tabRetornada = lerTextoColunaOdbc(stmtCols, 3, tabNulo, okTab);
                if (!okTab) {
                    res.erro = extrairDiagnosticoOdbc(SQL_HANDLE_STMT, stmtCols);
                    SQLFreeHandle(SQL_HANDLE_STMT, stmtCols);
                    fecharOdbc();
                    return res;
                }
                if (tabNulo || tabRetornada.compare(nomeTab, Qt::CaseInsensitive) != 0) {
                    continue;
                }
                bool nulo = false;
                bool okNome = true;
                const QString nomeCol = lerTextoColunaOdbc(stmtCols, 4, nulo, okNome);
                if (!okNome) {
                    res.erro = extrairDiagnosticoOdbc(SQL_HANDLE_STMT, stmtCols);
                    SQLFreeHandle(SQL_HANDLE_STMT, stmtCols);
                    fecharOdbc();
                    return res;
                }
                SQLSMALLINT dataType = SQL_VARCHAR;
                SQLLEN indType = 0;
                if (!retornoOdbcOk(SQLGetData(stmtCols, 5, SQL_C_SSHORT, &dataType,
                                              sizeof(dataType), &indType))) {
                    res.erro = extrairDiagnosticoOdbc(SQL_HANDLE_STMT, stmtCols);
                    SQLFreeHandle(SQL_HANDLE_STMT, stmtCols);
                    fecharOdbc();
                    return res;
                }
                SQLINTEGER colSize = 0;
                SQLLEN indSize = 0;
                if (retornoOdbcOk(SQLGetData(stmtCols, 7, SQL_C_SLONG, &colSize, sizeof(colSize),
                                             &indSize)) &&
                    indSize == SQL_NULL_DATA) {
                    colSize = 0;
                }
                SQLSMALLINT decDigits = -1;
                SQLLEN indDec = 0;
                if (retornoOdbcOk(SQLGetData(stmtCols, 9, SQL_C_SSHORT, &decDigits,
                                             sizeof(decDigits), &indDec)) &&
                    indDec == SQL_NULL_DATA) {
                    decDigits = -1;
                }
                if (!nulo && !nomeCol.isEmpty()) {
                    infoTab.colunas.append(
                        {nomeCol, mapearTipoSqlOdbc(dataType, colSize, decDigits)});
                }
            }
            SQLFreeHandle(SQL_HANDLE_STMT, stmtCols);
            if (!infoTab.colunas.isEmpty()) {
                tabelas.append(std::move(infoTab));
            }
        }

        // 3. Stream rows into an atomic staging SQLite file in one transaction
        const QString stagingSqlite =
            criarArquivoStaging(destinoSqlite, QStringLiteral("odbc"), nullptr, &res.erro);
        if (stagingSqlite.isEmpty()) {
            fecharOdbc();
            return res;
        }
        const QString connName =
            QStringLiteral("mdb2sql_odbc_conv_%1").arg(contadorSqliteOdbc.fetchAndAddRelaxed(1));
        bool sucesso = true;
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connName);
            db.setDatabaseName(stagingSqlite);
            if (!db.open()) {
                res.erro = textoDoErro(db.lastError());
                sucesso = false;
            } else {
                {
                    QSqlQuery pragma(db);
                    pragma.exec(QStringLiteral("PRAGMA synchronous = OFF"));
                    pragma.exec(QStringLiteral("PRAGMA journal_mode = OFF"));
                    pragma.exec(QStringLiteral("PRAGMA temp_store = MEMORY"));
                    pragma.exec(QStringLiteral("PRAGMA cache_size = -64000"));
                }
                if (!db.transaction()) {
                    res.erro = textoDoErro(db.lastError());
                    sucesso = false;
                }

                const int totalTabs = static_cast<int>(tabelas.size());
                for (int idxTab = 0; sucesso && idxTab < totalTabs; ++idxTab) {
                    const TabOdbcInfo& tb = tabelas.at(idxTab);
                    if (cancelado && cancelado()) {
                        res.cancelado = true;
                        sucesso = false;
                        break;
                    }
                    if (progresso) {
                        progresso(idxTab + 1, totalTabs, tb.nome);
                    }

                    QStringList selectCols;
                    QList<ColunaGravada> colunas;
                    for (const ColOdbcInfo& col : tb.colunas) {
                        selectCols.append(citarIdentAccess(col.nome));
                        colunas.append({col.nome, col.tipoSqlite});
                    }
                    GravadorSqlite gravador(db, tb.nome, colunas);
                    if (!gravador.criar()) {
                        res.erro = gravador.erro();
                        sucesso = false;
                        break;
                    }

                    SQLHSTMT stmtRows = SQL_NULL_HSTMT;
                    if (!retornoOdbcOk(SQLAllocHandle(SQL_HANDLE_STMT, dbc, &stmtRows))) {
                        res.erro = extrairDiagnosticoOdbc(SQL_HANDLE_DBC, dbc);
                        sucesso = false;
                        break;
                    }

                    const std::wstring sqlSel =
                        QStringLiteral("SELECT %1 FROM %2")
                            .arg(selectCols.join(QStringLiteral(", ")), citarIdentAccess(tb.nome))
                            .toStdWString();
                    if (!retornoOdbcOk(SQLExecDirectW(
                            stmtRows,
                            const_cast<SQLWCHAR*>(reinterpret_cast<const SQLWCHAR*>(sqlSel.c_str())),
                            static_cast<SQLINTEGER>(sqlSel.size())))) {
                        res.erro = extrairDiagnosticoOdbc(SQL_HANDLE_STMT, stmtRows);
                        SQLFreeHandle(SQL_HANDLE_STMT, stmtRows);
                        sucesso = false;
                        break;
                    }

                    qint64 lidas = 0;
                    const qsizetype nCols = tb.colunas.size();
                    for (;;) {
                        const SQLRETURN rcFetch = SQLFetch(stmtRows);
                        if (rcFetch == SQL_NO_DATA) {
                            break;
                        }
                        if (!retornoOdbcOk(rcFetch)) {
                            res.erro = extrairDiagnosticoOdbc(SQL_HANDLE_STMT, stmtRows);
                            sucesso = false;
                            break;
                        }
                        if ((lidas & 0xFF) == 0 && cancelado && cancelado()) {
                            res.cancelado = true;
                            sucesso = false;
                            break;
                        }
                        ++lidas;
                        QVariantList linha(nCols);
                        for (qsizetype c = 0; c < nCols; ++c) {
                            bool okVal = true;
                            const QVariant val = lerValorTipadoOdbc(
                                stmtRows, static_cast<SQLUSMALLINT>(c + 1),
                                tb.colunas.at(c).tipoSqlite, okVal);
                            if (!okVal) {
                                res.erro = extrairDiagnosticoOdbc(SQL_HANDLE_STMT, stmtRows);
                                sucesso = false;
                                break;
                            }
                            linha[c] = val;
                        }
                        if (!sucesso) {
                            break;
                        }
                        if (!gravador.inserir(linha)) {
                            res.erro = gravador.erro();
                            sucesso = false;
                            break;
                        }
                    }
                    SQLFreeHandle(SQL_HANDLE_STMT, stmtRows);
                    if (sucesso) {
                        ++res.tabelasConvertidas;
                    }
                }

                if (sucesso) {
                    if (!db.commit()) {
                        res.erro = textoDoErro(db.lastError());
                        sucesso = false;
                    }
                } else {
                    db.rollback();
                }
                db.close();
            }
        }
        QSqlDatabase::removeDatabase(connName);
        fecharOdbc();

        if (!sucesso) {
            QFile::remove(stagingSqlite);
            return res;
        }
        if (!moverStagingAtomico(stagingSqlite, destinoSqlite, &res.erro)) {
            return res;
        }
        res.ok = true;
        return res;
    }

#endif

} // namespace mdb2sql
