#include "dominio/Arquivos.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QSet>

namespace mdb2sql {

    namespace {

        constexpr QChar kAspaDupla(char(0x22));
        constexpr QChar kBarraInvertida(char(0x5C));

        QString normalizarCaminho(const QString& caminho) {
            const QFileInfo info(caminho);
            QString canon = info.canonicalFilePath();
            if (canon.isEmpty()) {
                canon = QDir::cleanPath(info.absoluteFilePath());
            }
            return canon;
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
                s = QStringLiteral("_"); // as in the other versions
            }
            const qsizetype ponto = s.indexOf(QLatin1Char('.'));
            const QString prefixo = (ponto >= 0 ? s.left(ponto) : s).toUpper();
            if (ehNomeDispositivoWindows(prefixo)) {
                s.prepend(QLatin1Char('_'));
            }
            return s;
        }

    } // namespace

    std::optional<FormatoArquivo> formatoDaExtensao(const QString& extensao) {
        static const QHash<QString, FormatoArquivo> formatos = {
            {QStringLiteral("csv"), FormatoArquivo::Csv},         {QStringLiteral("xlsx"), FormatoArquivo::Excel},
            {QStringLiteral("duckdb"), FormatoArquivo::DuckDb},   {QStringLiteral("ddb"), FormatoArquivo::DuckDb},
            {QStringLiteral("sqlite"), FormatoArquivo::Sqlite},   {QStringLiteral("db"), FormatoArquivo::Sqlite},
            {QStringLiteral("sqlite3"), FormatoArquivo::Sqlite},  {QStringLiteral("s3db"), FormatoArquivo::Sqlite},
            {QStringLiteral("db3"), FormatoArquivo::Sqlite},
        };
        const auto it = formatos.constFind(extensao.toLower());
        return it == formatos.cend() ? std::nullopt : std::optional(*it);
    }

    FormatoArquivo formatoDoArquivo(const QString& caminho) {
        return formatoDaExtensao(QFileInfo(caminho).suffix()).value_or(FormatoArquivo::Sqlite);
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
                cand = QStringLiteral("%1 (%2).csv").arg(base).arg(sufixo);
                ++sufixo;
            }
            usados.insert(cand.toLower());
            resultado.append(cand);
        }
        return resultado;
    }

    bool ehArquivoAccess(const QString& caminho) {
        const QString ext = QFileInfo(caminho).suffix().toLower();
        return ext == QLatin1StringView("accdb") || ext == QLatin1StringView("mdb");
    }

} // namespace mdb2sql
