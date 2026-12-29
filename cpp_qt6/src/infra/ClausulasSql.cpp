#include "infra/ClausulasSql.h"

#include "dominio/Formatacao.h"
#include "infra/GravadorSqlite.h"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QSqlError>

#include <algorithm>

namespace mdb2sql {

    namespace {

        constexpr qsizetype kBytesCabecalhoSonda = 16;
        constexpr qsizetype kOffsetAssinaturaDuckDb = 8;
        constexpr qsizetype kMaxPrefixoErroDuckDb = 24;
        constexpr QLatin1Char kBarraInvertida(char(0x5C));
        constexpr QLatin1Char kQuebraLinha(char(0x0A));
        constexpr char16_t kPrimeiraLetraAcentuada = 0x00C0; // Latin-1 Supplement
        constexpr char16_t kUltimaLetraAcentuada = 0x017F;   // Latin Extended-A

        // a -> "aAàáâã...": the letter with every case and accent, for a GLOB class.
        const QHash<QChar, QString>& variantesPorLetra() {
            static const QHash<QChar, QString> tabela = [] {
                QHash<QChar, QString> t;
                for (char16_t u = kPrimeiraLetraAcentuada; u <= kUltimaLetraAcentuada; ++u) {
                    const QString base = normalizarTexto(QString(QChar(u)));
                    if (base.size() == 1 && base.at(0).isLetter() && base.at(0).unicode() < 0x80) {
                        t[base.at(0)].append(QChar(u));
                    }
                }
                return t;
            }();
            return tabela;
        }

        // SQLite has no accent folding: "acao" becomes *[aAàá...][cCçć...][aAàá...][oOòó...]*.
        QString padraoGlobSemAcento(const QString& palavraNormalizada) {
            QString padrao = QStringLiteral("*");
            for (const QChar ch : palavraNormalizada) {
                if (ch.isLetter()) {
                    padrao += QLatin1Char('[') + QString(ch) + QString(ch.toUpper()) +
                              variantesPorLetra().value(ch) + QLatin1Char(']');
                } else if (ch == QLatin1Char('*') || ch == QLatin1Char('?') ||
                           ch == QLatin1Char('[')) {
                    padrao += QLatin1Char('[') + QString(ch) + QLatin1Char(']');
                } else {
                    padrao += ch;
                }
            }
            return padrao + QLatin1Char('*');
        }

        // The text of a cell as the grid shows it: true and false in a BOOLEAN, every decimal of a DECIMAL(p,s).
        QString textoDaCelulaSqlite(const ColunaEsquema& col) {
            const QString citada = citarIdentificadorSql(col.nome);
            const QString texto = QStringLiteral("CAST(%1 AS TEXT)").arg(citada);
            if (ehTipoBooleanoSqlite(col.tipo)) {
                return QStringLiteral("CASE %1 WHEN 1 THEN 'true' WHEN 0 THEN 'false' ELSE %2 END").arg(citada, texto);
            }
            const int casas = casasDecimais(col.tipo);
            return casas < 0 ? texto : textoDecimalSqlite(citada, casas);
        }

    } // namespace

    QString textoDecimalSqlite(const QString& colunaCitada, int casas) {
        if (casas == 0) {
            return QStringLiteral("CAST(%1 AS TEXT)").arg(colunaCitada);
        }
        return QStringLiteral("CASE typeof(%1) WHEN 'integer' THEN %1 || '.%2' WHEN 'real' THEN CASE WHEN round(%1, %3) = %1 "
                              "THEN printf('%.*f', %3, %1) ELSE CAST(%1 AS TEXT) END ELSE %1 END")
            .arg(colunaCitada, QString(casas, QLatin1Char('0')), QString::number(casas));
    }

    int limitarTamanhoPagina(int valor, int padrao) {
        if (valor <= 0) {
            return padrao;
        }
        return std::clamp(valor, kLimiteLinhasMinimo, kLimiteLinhasMaximo);
    }

    QString escaparPadraoLike(const QString& termo) {
        QString out;
        out.reserve(termo.size() + 8);
        for (const QChar ch : termo) {
            if (ch == kBarraInvertida || ch == QLatin1Char('%') || ch == QLatin1Char('_')) {
                out.append(kBarraInvertida);
            }
            out.append(ch);
        }
        return out;
    }

    bool montarClausulasTabela(const ConsultaPagina& req, const QList<ColunaEsquema>& esquema,
                               bool dialetoDuckDb, ClausulasTabela& out, QString& erroOut) {
        out = {};
        QSet<QString> colunasValidas;
        for (const ColunaEsquema& col : esquema) {
            colunasValidas.insert(col.nome);
        }
        if (!req.colunaOrdem.isEmpty() && !colunasValidas.contains(req.colunaOrdem)) {
            erroOut = QStringLiteral("Coluna de ordenação inválida: %1").arg(req.colunaOrdem);
            return false;
        }
        for (const FiltroValor& filtro : req.filtros) {
            if (!colunasValidas.contains(filtro.coluna)) {
                erroOut = QStringLiteral("Coluna de filtro inválida: %1").arg(filtro.coluna);
                return false;
            }
        }

        QStringList condicoes;
        for (const FiltroValor& filtro : req.filtros) {
            const QString colCitada = citarIdentificadorSql(filtro.coluna);
            if (filtro.ehNulo) {
                condicoes.append(QStringLiteral("%1 IS NULL").arg(colCitada));
            } else if (dialetoDuckDb) {
                const int tid = filtro.valor.typeId();
                const bool tipadoDireto =
                    tid == QMetaType::Bool || tid == QMetaType::Int ||
                    tid == QMetaType::LongLong || tid == QMetaType::UInt ||
                    tid == QMetaType::ULongLong || tid == QMetaType::Double ||
                    tid == QMetaType::Float || tid == QMetaType::QByteArray;
                if (tipadoDireto) {
                    condicoes.append(QStringLiteral("%1 = ?").arg(colCitada));
                    out.parametros.append(filtro.valor);
                } else {
                    condicoes.append(QStringLiteral("CAST(%1 AS VARCHAR) = ?").arg(colCitada));
                    out.parametros.append(filtro.valor.toString());
                }
            } else {
                condicoes.append(QStringLiteral("%1 = ?").arg(colCitada));
                out.parametros.append(filtro.valor);
            }
        }

        // The rule of every stack: one cell holds all the words, in any order, without case or accents.
        const QStringList palavras =
            req.busca.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (!palavras.isEmpty() && !esquema.isEmpty()) {
            // SQLite: LIKE settles the ASCII cells; only a cell with other letters pays for the GLOB classes.
            const QString modelo =
                dialetoDuckDb
                    ? QStringLiteral("contains(lower(strip_accents(CAST(%1 AS VARCHAR))), "
                                     "lower(strip_accents(?)))")
                    : QStringLiteral("((%1) LIKE ? ESCAPE '%2' OR ((%1) GLOB '*[^ -~]*' AND (%1) GLOB ?))");
            QStringList celulas;
            for (const ColunaEsquema& col : esquema) {
                const QString citada = citarIdentificadorSql(col.nome);
                if (dialetoDuckDb && col.tipo.compare(QLatin1StringView("BLOB"),
                                                      Qt::CaseInsensitive) == 0) {
                    continue;
                }
                QStringList partes;
                if (!dialetoDuckDb) {
                    partes.append(QStringLiteral("typeof(%1) != 'blob'").arg(citada));
                }
                for (const QString& palavra : palavras) {
                    partes.append(dialetoDuckDb ? modelo.arg(citada)
                                                : modelo.arg(textoDaCelulaSqlite(col), QString(kBarraInvertida)));
                    if (dialetoDuckDb) {
                        out.parametros.append(palavra);
                    } else {
                        const QString normal = normalizarTexto(palavra);
                        out.parametros.append(QLatin1Char('%') + escaparPadraoLike(normal) +
                                              QLatin1Char('%'));
                        out.parametros.append(padraoGlobSemAcento(normal));
                    }
                }
                celulas.append(QStringLiteral("(%1)").arg(partes.join(QStringLiteral(" AND "))));
            }
            condicoes.append(celulas.isEmpty()
                                 ? QStringLiteral("1 = 0")
                                 : QStringLiteral("(%1)").arg(celulas.join(QStringLiteral(" OR "))));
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

    FormatoArquivoBanco detectarFormatoArquivoBanco(const QString& caminho) {
        const QFileInfo info(caminho);
        const QString ext = info.suffix().toLower();
        if (ext == QLatin1StringView("mdb") || ext == QLatin1StringView("accdb")) {
            return FormatoArquivoBanco::Access;
        }
        static const QByteArray kMagiaSqlite =
            QByteArray::fromHex("53514c69746520666f726d6174203300"); // "SQLite format 3\0"
        QFile arq(caminho);
        if (arq.open(QIODevice::ReadOnly)) {
            const QByteArray cab = arq.read(kBytesCabecalhoSonda);
            if (cab.size() >= kBytesCabecalhoSonda && cab.startsWith(kMagiaSqlite)) {
                return FormatoArquivoBanco::Sqlite;
            }
            if (cab.size() >= kOffsetAssinaturaDuckDb + 4 &&
                cab.mid(kOffsetAssinaturaDuckDb, 4) == QByteArrayView("DUCK", 4)) {
                return FormatoArquivoBanco::DuckDb;
            }
        }
        if (ext == QLatin1StringView("duckdb") || ext == QLatin1StringView("ddb")) {
            return FormatoArquivoBanco::DuckDb;
        }
        if (ext == QLatin1StringView("sqlite") || ext == QLatin1StringView("sqlite3") ||
            ext == QLatin1StringView("db") || ext == QLatin1StringView("s3db")) {
            return FormatoArquivoBanco::Sqlite;
        }
        return FormatoArquivoBanco::Desconhecido;
    }

    QString textoDoErro(const QSqlError& erro) {
        return resumirErroMotor(erro.databaseText().isEmpty() ? erro.text() : erro.databaseText());
    }

    QString resumirErroMotor(const QString& mensagem) {
        QString s = mensagem.trimmed();
        const qsizetype nl = s.indexOf(kQuebraLinha);
        if (nl >= 0) {
            s = s.left(nl);
        }
        const qsizetype linePos = s.indexOf(QStringLiteral("LINE "));
        if (linePos >= 0) {
            s = s.left(linePos);
        }
        const QString marcador = QStringLiteral(" Error: ");
        const qsizetype errPos = s.indexOf(marcador);
        if (errPos > 0 && errPos <= kMaxPrefixoErroDuckDb) {
            const QString kind = s.left(errPos);
            bool soLetrasEspacos = true;
            for (const QChar ch : kind) {
                if (!ch.isLetter() && ch != QLatin1Char(' ')) {
                    soLetrasEspacos = false;
                    break;
                }
            }
            if (soLetrasEspacos) {
                s = s.mid(errPos + marcador.size());
            }
        }
        return s.trimmed();
    }

} // namespace mdb2sql
