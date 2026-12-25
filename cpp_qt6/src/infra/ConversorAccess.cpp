#include "infra/ConversorAccess.h"

#include "infra/ConversorAccessOdbc.h"
#include "infra/Exportador.h"

#include <QAtomicInt>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace mdb2sql {

    namespace {

        constexpr int intervaloEsperaMs = 50;
        constexpr int timeoutKillMs = 2000;

        QAtomicInt contadorTemp;
        QAtomicInt contadorConv;

        QString citarIdent(const QString& nome) {
            QString s = nome;
            s.replace(QLatin1Char('"'), QStringLiteral("\"\""));
            return QStringLiteral("\"%1\"").arg(s);
        }

        QString caminhoExecutavel(const QString& dir, const QString& base) {
#ifdef Q_OS_WIN
            const QString nome = base + QStringLiteral(".exe");
#else
            const QString nome = base;
#endif
            return dir.isEmpty() ? nome : QDir(dir).filePath(nome);
        }

        bool pastaTemMdbtools(const QString& dir) {
            if (dir.isEmpty()) {
                return false;
            }
            return QFileInfo::exists(caminhoExecutavel(dir, QStringLiteral("mdb-schema"))) &&
                   QFileInfo::exists(caminhoExecutavel(dir, QStringLiteral("mdb-export")));
        }

        bool executarProcessoCancelavel(const QString& programa, const QStringList& args,
                                        const std::function<bool()>& cancelado, QByteArray& outStd,
                                        QByteArray& outErr, bool& foiCancelado, QString& erroMsg) {
            foiCancelado = false;
            outStd.clear();
            outErr.clear();
            QProcess proc;
            proc.setProgram(programa);
            proc.setArguments(args);
#ifdef Q_OS_WIN
            proc.setCreateProcessArgumentsModifier(
                [](QProcess::CreateProcessArguments* cpa) { cpa->flags |= CREATE_NO_WINDOW; });
#else
            const QString dirFerramenta = QFileInfo(programa).absolutePath();
            if (!dirFerramenta.isEmpty()) {
                QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
#ifdef Q_OS_MACOS
                const QString varLib = QStringLiteral("DYLD_LIBRARY_PATH");
#else
                const QString varLib = QStringLiteral("LD_LIBRARY_PATH");
#endif
                const QString atual = env.value(varLib);
                env.insert(varLib, atual.isEmpty() ? dirFerramenta
                                                   : dirFerramenta + QLatin1Char(':') + atual);
                proc.setProcessEnvironment(env);
            }
#endif
            proc.start(QIODevice::ReadOnly);
            if (!proc.waitForStarted(5000)) {
                erroMsg = QStringLiteral("Falha ao iniciar %1: %2").arg(programa, proc.errorString());
                return false;
            }
            // Drain stdout/stderr continuously to prevent pipe-buffer deadlock on large tables.
            while (proc.state() != QProcess::NotRunning) {
                proc.waitForReadyRead(intervaloEsperaMs);
                outStd.append(proc.readAllStandardOutput());
                outErr.append(proc.readAllStandardError());
                if (cancelado && cancelado()) {
                    proc.kill();
                    proc.waitForFinished(timeoutKillMs);
                    foiCancelado = true;
                    return false;
                }
            }
            outStd.append(proc.readAllStandardOutput());
            outErr.append(proc.readAllStandardError());
            if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
                const QString errTxt = QString::fromUtf8(outErr).trimmed();
                erroMsg = QStringLiteral("%1 falhou (codigo %2): %3")
                              .arg(QFileInfo(programa).fileName())
                              .arg(proc.exitCode())
                              .arg(errTxt.isEmpty() ? proc.errorString() : errTxt);
                return false;
            }
            return true;
        }

    } // namespace

    bool ehArquivoAccess(const QString& caminho) {
        const QString ext = QFileInfo(caminho).suffix().toLower();
        return ext == QLatin1StringView("accdb") || ext == QLatin1StringView("mdb");
    }

    QString mapearTipoAccessParaSqlite(const QString& tipoAccess) {
        const QString t = tipoAccess.trimmed().toUpper();
        if (t.startsWith(QStringLiteral("BIG INTEGER")) ||
            t.startsWith(QStringLiteral("LONG INTEGER")) ||
            t.startsWith(QStringLiteral("INTEGER")) || t.startsWith(QStringLiteral("BYTE")) ||
            t.startsWith(QStringLiteral("BOOLEAN"))) {
            return QStringLiteral("INTEGER");
        }
        if (t.startsWith(QStringLiteral("DOUBLE")) || t.startsWith(QStringLiteral("SINGLE")) ||
            t.startsWith(QStringLiteral("CURRENCY")) || t.startsWith(QStringLiteral("FLOAT"))) {
            return QStringLiteral("REAL");
        }
        if (t.startsWith(QStringLiteral("NUMERIC")) || t.startsWith(QStringLiteral("DECIMAL"))) {
            static const QRegularExpression rePrecEscala(
                QStringLiteral(R"(\(\s*(\d+)\s*,\s*(\d+)\s*\))"));
            const QRegularExpressionMatch m = rePrecEscala.match(t);
            if (m.hasMatch()) {
                const int prec = m.captured(1).toInt();
                const int escala = m.captured(2).toInt();
                if (escala == 0) {
                    return (prec > 0 && prec <= 18) ? QStringLiteral("INTEGER")
                                                    : QStringLiteral("TEXT");
                }
                return QStringLiteral("REAL");
            }
            return QStringLiteral("REAL");
        }
        if (t.startsWith(QStringLiteral("DATETIME"))) {
            return QStringLiteral("TIMESTAMP");
        }
        if (t.startsWith(QStringLiteral("OLE")) || t.startsWith(QStringLiteral("BINARY")) ||
            t.startsWith(QStringLiteral("VARBINARY"))) {
            return QStringLiteral("BLOB");
        }
        return QStringLiteral("TEXT");
    }

    QList<TabelaAccess> parsearSchemaAccess(const QString& textoSchema) {
        QList<TabelaAccess> tabelas;
        bool emTabela = false;
        TabelaAccess atual;

        const QStringList linhas = textoSchema.split(QLatin1Char('\n'));
        for (const QString& raw : linhas) {
            const QString linha = raw.endsWith(QLatin1Char('\r')) ? raw.chopped(1) : raw;
            if (linha.startsWith(QStringLiteral("CREATE TABLE ["))) {
                const qsizetype fim = linha.lastIndexOf(QLatin1Char(']'));
                if (fim > 14) {
                    emTabela = true;
                    atual = TabelaAccess{};
                    atual.nome = linha.mid(14, fim - 14);
                }
                continue;
            }
            if (!emTabela) {
                continue;
            }
            const QString trimmed = linha.trimmed();
            if (trimmed.startsWith(QStringLiteral(");"))) {
                tabelas.append(std::move(atual));
                emTabela = false;
                continue;
            }
            if (trimmed.startsWith(QLatin1Char('['))) {
                const qsizetype fim = trimmed.indexOf(QLatin1Char(']'));
                if (fim > 1) {
                    const QString nomeCol = trimmed.mid(1, fim - 1);
                    QString resto = trimmed.mid(fim + 1).trimmed();
                    if (resto.endsWith(QLatin1Char(','))) {
                        resto.chop(1);
                    }
                    atual.colunas.append({nomeCol, mapearTipoAccessParaSqlite(resto)});
                }
            }
        }
        return tabelas;
    }

    QList<QList<CampoCsvMdb>> parsearCsvMdb(const QByteArray& bytes) {
        const QString texto = QString::fromUtf8(bytes);
        QList<QList<CampoCsvMdb>> linhas;
        QList<CampoCsvMdb> linhaAtual;
        QString campo;
        bool entreAspas = false;
        bool dentroAspas = false;
        bool iniciouCampo = false;

        const qsizetype n = texto.size();
        for (qsizetype i = 0; i < n; ++i) {
            const QChar c = texto.at(i);
            if (dentroAspas) {
                if (c == QLatin1Char('"')) {
                    if (i + 1 < n && texto.at(i + 1) == QLatin1Char('"')) {
                        campo.append(QLatin1Char('"'));
                        ++i;
                    } else {
                        dentroAspas = false;
                    }
                } else {
                    campo.append(c);
                }
                continue;
            }

            if (!iniciouCampo && c == QLatin1Char('"')) {
                dentroAspas = true;
                entreAspas = true;
                iniciouCampo = true;
                continue;
            }
            if (c == QLatin1Char(',')) {
                linhaAtual.append({std::move(campo), entreAspas});
                campo.clear();
                entreAspas = false;
                iniciouCampo = false;
                continue;
            }
            if (c == QLatin1Char('\r')) {
                if (i + 1 < n && texto.at(i + 1) == QLatin1Char('\n')) {
                    ++i;
                }
                linhaAtual.append({std::move(campo), entreAspas});
                campo.clear();
                entreAspas = false;
                iniciouCampo = false;
                linhas.append(std::move(linhaAtual));
                linhaAtual.clear();
                continue;
            }
            if (c == QLatin1Char('\n')) {
                linhaAtual.append({std::move(campo), entreAspas});
                campo.clear();
                entreAspas = false;
                iniciouCampo = false;
                linhas.append(std::move(linhaAtual));
                linhaAtual.clear();
                continue;
            }
            campo.append(c);
            iniciouCampo = true;
        }
        if (iniciouCampo || !linhaAtual.isEmpty()) {
            linhaAtual.append({std::move(campo), entreAspas});
            linhas.append(std::move(linhaAtual));
        }
        return linhas;
    }

    QVariant converterCelulaMdb(const CampoCsvMdb& campo, const QString& tipoSqlite) {
        if (!campo.entreAspas && campo.texto.isEmpty()) {
            return QVariant(); // SQL NULL
        }
        if (tipoSqlite == QLatin1StringView("BLOB")) {
            QString hex = campo.texto.trimmed();
            if (hex.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive)) {
                hex = hex.mid(2);
            }
            return QByteArray::fromHex(hex.toLatin1());
        }
        if (tipoSqlite == QLatin1StringView("INTEGER")) {
            bool ok = false;
            const qint64 v = campo.texto.trimmed().toLongLong(&ok);
            if (ok) {
                return v;
            }
        } else if (tipoSqlite == QLatin1StringView("REAL")) {
            bool ok = false;
            const double d = QLocale::c().toDouble(campo.texto.trimmed(), &ok);
            if (ok) {
                return d;
            }
        }
        // Quoted "" is an empty string, never NULL: Qt SQL binds a null QString as SQL NULL,
        // so return a non-null empty QString.
        return campo.texto.isNull() ? QStringLiteral("") : campo.texto;
    }

    QString localizarMdbtools(const QString& dirOpcional) {
        if (pastaTemMdbtools(dirOpcional)) {
            return dirOpcional;
        }
        const QString envDir = QString::fromLocal8Bit(qgetenv("MDB2SQL_MDBTOOLS_DIR")).trimmed();
        if (pastaTemMdbtools(envDir)) {
            return envDir;
        }
        const QString appDir = QCoreApplication::applicationDirPath();
        const QStringList candidatos = {
            appDir,
            QDir(appDir).filePath(QStringLiteral("mdbtools")),
        };
        for (const QString& c : candidatos) {
            const QString limpo = QDir::cleanPath(c);
            if (pastaTemMdbtools(limpo)) {
                return limpo;
            }
        }
        const QString schemaNoPath = QStandardPaths::findExecutable(QStringLiteral("mdb-schema"));
        const QString exportNoPath = QStandardPaths::findExecutable(QStringLiteral("mdb-export"));
        if (!schemaNoPath.isEmpty() && !exportNoPath.isEmpty()) {
            return QFileInfo(schemaNoPath).absolutePath();
        }
        return {};
    }

    QString criarCaminhoTemporarioSqlite() {
        const QString base =
            QStandardPaths::writableLocation(QStandardPaths::TempLocation) +
            QStringLiteral("/mdb2sql-cpp");
        QDir().mkpath(base);
        const qint64 pid = QCoreApplication::applicationPid();
        const int seq = contadorTemp.fetchAndAddRelaxed(1);
        return QDir(base).filePath(QStringLiteral("conv-%1-%2.sqlite").arg(pid).arg(seq));
    }

    ResultadoConversaoAccess converterAccessParaSqlite(
        const QString& caminhoAccess, const QString& destinoSqlite, const QString& dirMdbtools,
        const std::function<bool()>& cancelado,
        const std::function<void(int, int, const QString&)>& progresso) {
        ResultadoConversaoAccess res;
        const QFileInfo info(caminhoAccess);
        if (!info.exists() || !info.isFile()) {
            res.erro = QStringLiteral("Arquivo Access nao encontrado: %1").arg(caminhoAccess);
            return res;
        }
        const QString toolsDir = localizarMdbtools(dirMdbtools);
        if (toolsDir.isEmpty()) {
            res.erro = QStringLiteral(
                "mdbtools (mdb-schema / mdb-export) nao encontrado. Defina MDB2SQL_MDBTOOLS_DIR "
                "ou adicione mdbtools ao PATH.");
            return res;
        }

        const QString exeSchema = caminhoExecutavel(toolsDir, QStringLiteral("mdb-schema"));
        const QString exeExport = caminhoExecutavel(toolsDir, QStringLiteral("mdb-export"));

        QByteArray schemaOut;
        QByteArray schemaErr;
        if (!executarProcessoCancelavel(
                exeSchema,
                {QStringLiteral("--no-relations"), QStringLiteral("--no-indexes"),
                 QStringLiteral("--no-not-null"), QStringLiteral("--no-default-values"),
                 caminhoAccess, QStringLiteral("access")},
                cancelado, schemaOut, schemaErr, res.cancelado, res.erro)) {
            return res;
        }

        const QList<TabelaAccess> tabelas = parsearSchemaAccess(QString::fromUtf8(schemaOut));
        const QString stagingSqlite =
            criarArquivoStaging(destinoSqlite, QStringLiteral("mdb"), nullptr, &res.erro);
        if (stagingSqlite.isEmpty()) {
            return res;
        }

        const QString connName =
            QStringLiteral("mdb2sql_conv_%1").arg(contadorConv.fetchAndAddRelaxed(1));
        bool sucesso = false;
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connName);
            db.setDatabaseName(stagingSqlite);
            if (!db.open()) {
                res.erro = db.lastError().text();
                db = QSqlDatabase();
                QSqlDatabase::removeDatabase(connName);
                QFile::remove(stagingSqlite);
                return res;
            }
            {
                QSqlQuery pragma(db);
                pragma.exec(QStringLiteral("PRAGMA synchronous = OFF"));
                pragma.exec(QStringLiteral("PRAGMA journal_mode = MEMORY"));
            }
            if (!db.transaction()) {
                res.erro = db.lastError().text();
                db.close();
                db = QSqlDatabase();
                QSqlDatabase::removeDatabase(connName);
                QFile::remove(stagingSqlite);
                return res;
            }

            const int total = static_cast<int>(tabelas.size());
            sucesso = true;
            for (int t = 0; t < total; ++t) {
                if (cancelado && cancelado()) {
                    res.cancelado = true;
                    sucesso = false;
                    break;
                }
                const TabelaAccess& tb = tabelas.at(t);
                if (progresso) {
                    progresso(t + 1, total, tb.nome);
                }

                // 1. CREATE TABLE with typed columns
                QStringList defs;
                QStringList placeholders;
                defs.reserve(tb.colunas.size());
                placeholders.reserve(tb.colunas.size());
                for (const ColunaAccess& c : tb.colunas) {
                    defs.append(QStringLiteral("%1 %2").arg(citarIdent(c.nome), c.tipoSqlite));
                    placeholders.append(QStringLiteral("?"));
                }
                {
                    QSqlQuery ddl(db);
                    const QString createSql =
                        QStringLiteral("CREATE TABLE %1 (%2)")
                            .arg(citarIdent(tb.nome), defs.join(QStringLiteral(", ")));
                    if (!ddl.exec(createSql)) {
                        res.erro = QStringLiteral("CREATE TABLE %1: %2")
                                       .arg(tb.nome, ddl.lastError().text());
                        sucesso = false;
                        break;
                    }
                }
                if (tb.colunas.isEmpty()) {
                    ++res.tabelasConvertidas;
                    continue;
                }

                // 2. Export CSV via mdb-export
                QByteArray csvOut;
                QByteArray csvErr;
                if (!executarProcessoCancelavel(
                        exeExport,
                        {QStringLiteral("-D"), QStringLiteral("%Y-%m-%d %H:%M:%S"),
                         QStringLiteral("-T"), QStringLiteral("%Y-%m-%d %H:%M:%S"),
                         QStringLiteral("-b"), QStringLiteral("hex"), caminhoAccess, tb.nome},
                        cancelado, csvOut, csvErr, res.cancelado, res.erro)) {
                    sucesso = false;
                    break;
                }

                const QList<QList<CampoCsvMdb>> linhas = parsearCsvMdb(csvOut);
                // First line is header emitted by mdb-export.
                if (linhas.size() > 1) {
                    QSqlQuery ins(db);
                    const QString insSql =
                        QStringLiteral("INSERT INTO %1 VALUES (%2)")
                            .arg(citarIdent(tb.nome), placeholders.join(QStringLiteral(", ")));
                    if (!ins.prepare(insSql)) {
                        res.erro = ins.lastError().text();
                        sucesso = false;
                        break;
                    }
                    const qsizetype nCols = tb.colunas.size();
                    for (qsizetype r = 1; r < linhas.size(); ++r) {
                        if ((r & 0xFF) == 0 && cancelado && cancelado()) {
                            res.cancelado = true;
                            sucesso = false;
                            break;
                        }
                        const QList<CampoCsvMdb>& row = linhas.at(r);
                        for (qsizetype c = 0; c < nCols; ++c) {
                            if (c < row.size()) {
                                ins.bindValue(static_cast<int>(c),
                                              converterCelulaMdb(row.at(c),
                                                                 tb.colunas.at(c).tipoSqlite));
                            } else {
                                ins.bindValue(static_cast<int>(c), QVariant());
                            }
                        }
                        if (!ins.exec()) {
                            res.erro = QStringLiteral("INSERT %1 (linha %2): %3")
                                           .arg(tb.nome)
                                           .arg(r)
                                           .arg(ins.lastError().text());
                            sucesso = false;
                            break;
                        }
                    }
                    if (!sucesso) {
                        break;
                    }
                }
                ++res.tabelasConvertidas;
            }

            if (sucesso) {
                if (!db.commit()) {
                    res.erro = db.lastError().text();
                    sucesso = false;
                }
            } else {
                db.rollback();
            }
            db.close();
        }
        QSqlDatabase::removeDatabase(connName);

        if (!sucesso) {
            QFile::remove(stagingSqlite);
            return res;
        }
        if (!moverStagingAtomico(stagingSqlite, destinoSqlite, &res.erro)) {
            return res;
        }
        res.backendUsado = QStringLiteral("Access (mdbtools)");
        res.ok = true;
        return res;
    }

    ResultadoConversaoAccess converterAccessComFallback(
        const QString& caminhoAccess, const QString& destinoSqlite,
        const QString& dirMdbtoolsOpcional, const std::function<bool()>& cancelado,
        const std::function<void(int, int, const QString&)>& progresso) {
        QString erroOdbc;
        if (driverOdbcAccessInstalado()) {
            ResultadoConversaoAccess resOdbc =
                converterAccessViaOdbc(caminhoAccess, destinoSqlite, cancelado, progresso);
            if (resOdbc.ok || resOdbc.cancelado) {
                return resOdbc;
            }
            erroOdbc = resOdbc.erro;
        }

        const QString dirMdb = localizarMdbtools(dirMdbtoolsOpcional);
        if (dirMdb.isEmpty()) {
            ResultadoConversaoAccess falha;
            falha.erro = erroOdbc.isEmpty()
                             ? QStringLiteral(
                                   "Para abrir arquivos Access (.mdb/.accdb), instale o driver "
                                   "Microsoft Access Database Engine 64 bits (ODBC) ou coloque "
                                   "mdb-schema e mdb-export na subpasta mdbtools.")
                             : QStringLiteral("ODBC Access falhou (%1) e mdbtools nao foi encontrado.")
                                   .arg(erroOdbc);
            return falha;
        }
        return converterAccessParaSqlite(caminhoAccess, destinoSqlite, dirMdb, cancelado,
                                         progresso);
    }

} // namespace mdb2sql
