#include "dominio/Formatacao.h"

#include "dominio/Idioma.h"

#include <QLocale>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>

namespace mdb2sql {

    namespace {

        const QSet<QString>& palavrasTipoNumerico() {
            static const QSet<QString> tipos = {
                QStringLiteral("INT"),      QStringLiteral("INTEGER"),  QStringLiteral("TINYINT"),
                QStringLiteral("SMALLINT"), QStringLiteral("MEDIUMINT"), QStringLiteral("BIGINT"),
                QStringLiteral("INT2"),     QStringLiteral("INT4"),     QStringLiteral("INT8"),
                QStringLiteral("HUGEINT"),  QStringLiteral("UHUGEINT"), QStringLiteral("UTINYINT"),
                QStringLiteral("USMALLINT"), QStringLiteral("UINTEGER"), QStringLiteral("UBIGINT"),
                QStringLiteral("REAL"),     QStringLiteral("FLOAT"),    QStringLiteral("FLOAT4"),
                QStringLiteral("FLOAT8"),   QStringLiteral("DOUBLE"),   QStringLiteral("NUMERIC"),
                QStringLiteral("DECIMAL"),  QStringLiteral("DEC"),      QStringLiteral("NUMBER"),
                QStringLiteral("CURRENCY"), QStringLiteral("MONEY"),    QStringLiteral("SINGLE"),
                QStringLiteral("BYTE"),     QStringLiteral("COUNTER"),
                QStringLiteral("AUTOINCREMENT"),
            };
            return tipos;
        }

    } // namespace

    bool ehTipoNumerico(const QString& tipoDeclarado) {
        const QString up = tipoDeclarado.trimmed().toUpper();
        // INTEGER[], STRUCT(a INTEGER)... hold numbers but are not one.
        static const QStringList compostos = {QStringLiteral("STRUCT("), QStringLiteral("MAP("),
                                              QStringLiteral("UNION("), QStringLiteral("ENUM(")};
        if (up.isEmpty() || up.endsWith(QLatin1Char(']')) ||
            std::any_of(compostos.cbegin(), compostos.cend(),
                        [&up](const QString& c) { return up.startsWith(c); })) {
            return false;
        }
        const auto& tipos = palavrasTipoNumerico();
        qsizetype inicio = -1;
        for (qsizetype i = 0; i <= up.size(); ++i) {
            const bool ehPalavra =
                (i < up.size()) && (up.at(i).isLetterOrNumber() || up.at(i) == QLatin1Char('_'));
            if (ehPalavra && inicio < 0) {
                inicio = i;
            } else if (!ehPalavra && inicio >= 0) {
                if (tipos.contains(up.mid(inicio, i - inicio))) {
                    return true;
                }
                inicio = -1;
            }
        }
        return false;
    }

    int casasDecimais(const QString& tipoDeclarado) {
        static const QRegularExpression re(QStringLiteral(R"(^\s*(?:DECIMAL|NUMERIC)\s*\(\s*\d{1,2}\s*,\s*(\d{1,2})\s*\)\s*$)"),
                                           QRegularExpression::CaseInsensitiveOption);
        const QRegularExpressionMatch m = re.match(tipoDeclarado);
        return m.hasMatch() ? m.captured(1).toInt() : -1;
    }

    QString formatarEscalar(const QVariant& valor) {
        if (valor.typeId() == QMetaType::Double || valor.typeId() == QMetaType::Float) {
            const double d = valor.toDouble();
            if (std::isfinite(d) && std::floor(d) == d && std::abs(d) < 1e15) {
                return QString::number(static_cast<qint64>(d));
            }
            return QLocale::c().toString(d, 'g', QLocale::FloatingPointShortest);
        }
        return valor.toString();
    }

    QString textoDeBytes(const QByteArray& bytes) {
        const QString texto = QString::fromUtf8(bytes);
        const bool controle = std::any_of(texto.cbegin(), texto.cend(), [](QChar c) {
            return c < QLatin1Char(' ') && c != QLatin1Char('\t') && c != QLatin1Char('\n') && c != QLatin1Char('\r');
        });
        return controle || !QUtf8StringView(bytes).isValidUtf8() ? QString::fromLatin1(bytes.toHex().toUpper()) : texto;
    }

    QString normalizarTexto(const QString& texto) {
        const QString decomp = texto.normalized(QString::NormalizationForm_D);
        QString out;
        out.reserve(decomp.size());
        for (const QChar ch : decomp) {
            if (ch.category() != QChar::Mark_NonSpacing &&
                ch.category() != QChar::Mark_SpacingCombining) {
                out.append(ch.toLower());
            }
        }
        return out;
    }

    QString formatarNumeroMilhar(qint64 valor) {
        QString digitos = QString::number(valor);
        const QString separador = t("number.thousands");
        for (qsizetype i = digitos.size() - 3; i > (valor < 0 ? 1 : 0); i -= 3) {
            digitos.insert(i, separador);
        }
        return digitos;
    }

    double doubleDoSingle(float valor) {
        std::array<char, 32> texto{};
        const auto fim = std::to_chars(texto.data(), texto.data() + texto.size(), valor);
        return QByteArray(texto.data(), fim.ptr - texto.data()).toDouble();
    }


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

    QString citarIdentificadorSql(const QString& identificador) {
        QString texto = identificador;
        texto.replace(QLatin1Char('"'), QStringLiteral("\"\""));
        return QStringLiteral("\"%1\"").arg(texto);
    }

} // namespace mdb2sql
