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
#include <QStringDecoder>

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
        const QString kSentinelaNullMdb = QStringLiteral("\x01NULL\x01");
        const QString kDataInvalidaMdbtools = QStringLiteral("1900-01-00");

        // Incremental RFC 4180 CSV parser (O(1) RAM regardless of table size).
        class ParserCsvMdbStreaming {
        public:
            explicit ParserCsvMdbStreaming(
                std::function<bool(QList<CampoCsvMdb>&&)> aoLinha)
                : decodificador_(QStringDecoder::Utf8), aoLinha_(std::move(aoLinha)) {}

            bool alimentar(const QByteArray& bytes) {
                if (bytes.isEmpty()) {
                    return true;
                }
                return processarTexto(decodificador_.decode(bytes));
            }

            bool finalizar() {
                if (crPendente_) {
                    crPendente_ = false;
                    if (!emitirLinhaAtual()) {
                        return false;
                    }
                }
                if (iniciouCampo_ || !linhaAtual_.isEmpty()) {
                    if (!emitirLinhaAtual()) {
                        return false;
                    }
                }
                return true;
            }

        private:
            bool emitirLinhaAtual() {
                linhaAtual_.append({std::move(campo_), entreAspas_});
                campo_.clear();
                entreAspas_ = false;
                iniciouCampo_ = false;
                QList<CampoCsvMdb> pronta = std::move(linhaAtual_);
                linhaAtual_.clear();
                return aoLinha_(std::move(pronta));
            }

            bool processarTexto(const QString& texto) {
                for (const QChar c : texto) {
                    if (crPendente_) {
                        crPendente_ = false;
                        if (c == QLatin1Char('\n')) {
                            continue;
                        }
                    }
                    if (aspaPendente_) {
                        aspaPendente_ = false;
                        if (c == QLatin1Char('"')) {
                            campo_.append(QLatin1Char('"'));
                            continue;
                        }
                        dentroAspas_ = false;
                    }
                    if (dentroAspas_) {
                        if (c == QLatin1Char('"')) {
                            aspaPendente_ = true;
                        } else {
                            campo_.append(c);
                        }
                        continue;
                    }
                    if (!iniciouCampo_ && c == QLatin1Char('"')) {
                        dentroAspas_ = true;
                        entreAspas_ = true;
                        iniciouCampo_ = true;
                        continue;
                    }
                    if (c == QLatin1Char(',')) {
                        linhaAtual_.append({std::move(campo_), entreAspas_});
                        campo_.clear();
                        entreAspas_ = false;
                        iniciouCampo_ = false;
                        continue;
                    }
                    if (c == QLatin1Char('\r')) {
                        crPendente_ = true;
                        if (!emitirLinhaAtual()) {
                            return false;
                        }
                        continue;
                    }
                    if (c == QLatin1Char('\n')) {
                        if (!emitirLinhaAtual()) {
                            return false;
                        }
                        continue;
                    }
                    campo_.append(c);
                    iniciouCampo_ = true;
                }
                return true;
            }

            QStringDecoder decodificador_;
            std::function<bool(QList<CampoCsvMdb>&&)> aoLinha_;
            QList<CampoCsvMdb> linhaAtual_;
            QString campo_;
            bool entreAspas_ = false;
            bool dentroAspas_ = false;
            bool aspaPendente_ = false;
            bool iniciouCampo_ = false;
            bool crPendente_ = false;
        };

        void configurarAmbienteMdbtools(QProcess& proc, const QString& programa) {
#ifdef Q_OS_WIN
            Q_UNUSED(programa)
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
        }

        bool executarProcessoStreaming(const QString& programa, const QStringList& args,
                                       const std::function<bool()>& cancelado,
                                       const std::function<bool(const QByteArray&)>& aoBlocoStd,
                                       QByteArray& outErr, bool& foiCancelado, QString& erroMsg) {
            foiCancelado = false;
            outErr.clear();
            QProcess proc;
            proc.setProgram(programa);
            proc.setArguments(args);
            configurarAmbienteMdbtools(proc, programa);
            proc.start(QIODevice::ReadOnly);
            if (!proc.waitForStarted(5000)) {
                erroMsg = QStringLiteral("Falha ao iniciar %1: %2").arg(programa, proc.errorString());
                return false;
            }
            bool abortadoConsumidor = false;
            while (proc.state() != QProcess::NotRunning) {
                proc.waitForReadyRead(intervaloEsperaMs);
                const QByteArray chunk = proc.readAllStandardOutput();
                outErr.append(proc.readAllStandardError());
                if (!chunk.isEmpty() && !aoBlocoStd(chunk)) {
                    abortadoConsumidor = true;
                    proc.kill();
                    proc.waitForFinished(timeoutKillMs);
                    return false;
                }
                if (cancelado && cancelado()) {
                    proc.kill();
                    proc.waitForFinished(timeoutKillMs);
                    foiCancelado = true;
                    return false;
                }
            }
            const QByteArray restante = proc.readAllStandardOutput();
            outErr.append(proc.readAllStandardError());
            if (!abortadoConsumidor && !restante.isEmpty() && !aoBlocoStd(restante)) {
                return false;
            }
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
            outStd.clear();
            return executarProcessoStreaming(
                programa, args, cancelado,
                [&outStd](const QByteArray& bloco) {
                    outStd.append(bloco);
                    return true;
                },
                outErr, foiCancelado, erroMsg);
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
            t.startsWith(QStringLiteral("FLOAT"))) {
            return QStringLiteral("REAL");
        }
        if (t.startsWith(QStringLiteral("CURRENCY"))) {
            // Preserve exact fixed-point decimal scale and >53-bit digits (matches ODBC path).
            return QStringLiteral("TEXT");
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
                return QStringLiteral("TEXT");
            }
            return QStringLiteral("TEXT");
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
        QList<QList<CampoCsvMdb>> linhas;
        ParserCsvMdbStreaming parser([&linhas](QList<CampoCsvMdb>&& linha) {
            linhas.append(std::move(linha));
            return true;
        });
        parser.alimentar(bytes);
        parser.finalizar();
        return linhas;
    }

    QVariant converterCelulaMdb(const CampoCsvMdb& campo, const QString& tipoSqlite) {
        if (campo.texto == kSentinelaNullMdb) {
            return QVariant(); // SQL NULL signaled via mdb-export -0 sentinel
        }
        if (!campo.entreAspas && campo.texto.isEmpty()) {
            return QVariant(); // Legacy unquoted empty field (direct parsearCsvMdb callers)
        }
        if (tipoSqlite == QLatin1StringView("TIMESTAMP") &&
            campo.texto.startsWith(kDataInvalidaMdbtools)) {
            return QVariant(); // mdbtools 1.0.1 Linux emits 1900-01-00 for out-of-range dates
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
        // Preserve non-null empty string "" so Qt SQL never silently binds SQL NULL.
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

                // 2. Stream CSV directly from mdb-export into SQLite (O(1) RAM, -0 sentinel separates NULL from "").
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
                qint64 numLinha = 0;
                bool erroInsert = false;
                ParserCsvMdbStreaming parser([&](QList<CampoCsvMdb>&& row) {
                    const qint64 idxAtual = numLinha++;
                    if (idxAtual == 0) {
                        return true; // First line is header emitted by mdb-export.
                    }
                    if ((idxAtual & 0xFF) == 0 && cancelado && cancelado()) {
                        res.cancelado = true;
                        erroInsert = true;
                        return false;
                    }
                    for (qsizetype c = 0; c < nCols; ++c) {
                        if (c < row.size()) {
                            CampoCsvMdb cel = row.at(c);
                            // With -0 sentinel enabled, an empty unquoted field is a genuine ""
                            // string (not NULL); mark entreAspas so converterCelulaMdb preserves "".
                            if (cel.texto.isEmpty()) {
                                cel.entreAspas = true;
                            }
                            ins.bindValue(static_cast<int>(c),
                                          converterCelulaMdb(cel, tb.colunas.at(c).tipoSqlite));
                        } else {
                            ins.bindValue(static_cast<int>(c), QVariant());
                        }
                    }
                    if (!ins.exec()) {
                        res.erro = QStringLiteral("INSERT %1 (linha %2): %3")
                                       .arg(tb.nome)
                                       .arg(idxAtual)
                                       .arg(ins.lastError().text());
                        erroInsert = true;
                        return false;
                    }
                    return true;
                });

                QByteArray csvErr;
                const bool procOk = executarProcessoStreaming(
                    exeExport,
                    {QStringLiteral("-D"), QStringLiteral("%Y-%m-%d %H:%M:%S"),
                     QStringLiteral("-T"), QStringLiteral("%Y-%m-%d %H:%M:%S"),
                     QStringLiteral("-0"), kSentinelaNullMdb,
                     QStringLiteral("-b"), QStringLiteral("hex"), caminhoAccess, tb.nome},
                    cancelado,
                    [&parser](const QByteArray& bloco) { return parser.alimentar(bloco); },
                    csvErr, res.cancelado, res.erro);
                if (!procOk || erroInsert || !parser.finalizar() || erroInsert) {
                    sucesso = false;
                    break;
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
