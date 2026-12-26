#include "dominio/Formatacao.h"

#include <QLocale>
#include <QSet>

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
        if (up.isEmpty()) {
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

    QString formatarNumeroMilhar(qint64 valor) {
        return QLocale(QLocale::Portuguese, QLocale::Brazil).toString(valor);
    }

    QString citarIdentificadorSql(const QString& identificador) {
        QString texto = identificador;
        texto.replace(QLatin1Char('"'), QStringLiteral("\"\""));
        return QStringLiteral("\"%1\"").arg(texto);
    }

} // namespace mdb2sql
