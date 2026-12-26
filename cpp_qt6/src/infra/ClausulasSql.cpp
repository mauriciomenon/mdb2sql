#include "infra/ClausulasSql.h"

#include "dominio/Formatacao.h"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QSet>

#include <algorithm>

namespace mdb2sql {

    namespace {

        constexpr qsizetype kBytesCabecalhoSonda = 16;
        constexpr qsizetype kOffsetAssinaturaDuckDb = 8;
        constexpr qsizetype kMaxPrefixoErroDuckDb = 24;
        constexpr QLatin1Char kBarraInvertida(char(0x5C));
        constexpr QLatin1Char kQuebraLinha(char(0x0A));

    } // namespace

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

        const QStringList palavras =
            req.busca.trimmed().split(QStringLiteral(" "), Qt::SkipEmptyParts);
        if (!palavras.isEmpty() && !esquema.isEmpty()) {
            const QString escapeStr(kBarraInvertida);
            const QString tmplCol =
                dialetoDuckDb
                    ? QStringLiteral("(UPPER(typeof(%1)) != 'BLOB' AND COALESCE(CAST(%1 AS VARCHAR), "
                                     "'') ILIKE ? ESCAPE '%2')")
                    : QStringLiteral("(typeof(%1) != 'blob' AND COALESCE(CAST(%1 AS TEXT), '') "
                                     "LIKE ? ESCAPE '%2')");
            for (const QString& palavra : palavras) {
                QStringList porColuna;
                const QString padrao = QStringLiteral("%%1%").arg(escaparPadraoLike(palavra));
                for (const ColunaEsquema& col : esquema) {
                    porColuna.append(tmplCol.arg(citarIdentificadorSql(col.nome), escapeStr));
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
