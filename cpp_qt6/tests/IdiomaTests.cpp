// The three languages: same keys, same places for the values, every key of the source in the catalog and none left over.
#include "dominio/Formatacao.h"
#include "dominio/Idioma.h"

#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QTest>

using mdb2sql::Idioma;
using mdb2sql::Lingua;

namespace {

    QJsonObject lerCatalogo(const QString& codigo) {
        QFile arquivo(QStringLiteral(":/idiomas/%1.json").arg(codigo));
        return arquivo.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(arquivo.readAll()).object() : QJsonObject();
    }

    QSet<QString> lugares(const QString& texto) {
        static const QRegularExpression re(QStringLiteral("%[1-9]"));
        QSet<QString> achados;
        for (auto it = re.globalMatch(texto); it.hasNext();) {
            achados.insert(it.next().captured());
        }
        return achados;
    }

    // Every string of the source that looks like a key ("status.loaded"), also the ones chosen by a condition.
    QSet<QString> textosDoFonte() {
        static const QRegularExpression re(QStringLiteral(R"re("([a-z0-9]+(?:\.[a-zA-Z0-9_-]+)+)")re"));
        QSet<QString> textos;
        QDirIterator arquivos(QStringLiteral(MDB2SQL_SOURCE_DIR "/src"), {QStringLiteral("*.cpp"), QStringLiteral("*.h")},
                              QDir::Files, QDirIterator::Subdirectories);
        while (arquivos.hasNext()) {
            QFile arquivo(arquivos.next());
            if (arquivo.open(QIODevice::ReadOnly)) {
                for (auto it = re.globalMatch(QString::fromUtf8(arquivo.readAll())); it.hasNext();) {
                    textos.insert(it.next().captured(1));
                }
            }
        }
        return textos;
    }

} // namespace

class IdiomaTests : public QObject {
    Q_OBJECT

private slots:
    void cleanup() { Idioma::instancia().definir(Lingua::PtBr); }

    void catalogosComAsMesmasChavesELugares() {
        const QJsonObject portugues = lerCatalogo(QStringLiteral("pt-BR"));
        QVERIFY(portugues.size() > 200);
        for (const QString& codigo : {QStringLiteral("en"), QStringLiteral("es")}) {
            const QJsonObject outro = lerCatalogo(codigo);
            QCOMPARE(outro.keys(), portugues.keys());
            for (const QString& chave : portugues.keys()) {
                const QString texto = outro.value(chave).toString();
                QVERIFY2(!texto.isEmpty(), qPrintable(codigo + QLatin1Char(' ') + chave));
                QVERIFY2(lugares(texto) == lugares(portugues.value(chave).toString()), qPrintable(codigo + QLatin1Char(' ') + chave));
            }
        }
    }

    void todaChaveDoFonteExisteENenhumaSobra() {
        const QStringList chaves = lerCatalogo(QStringLiteral("pt-BR")).keys();
        const QSet<QString> doFonte = textosDoFonte();
        QVERIFY(doFonte.size() > 100);
        QSet<QString> grupos;
        QStringList sobram;
        for (const QString& chave : chaves) {
            grupos.insert(chave.section(QLatin1Char('.'), 0, 0));
            const QString base = chave.endsWith(QLatin1StringView(".one")) ? chave.chopped(4) : chave; // the plural names both
            if (!doFonte.contains(base) && !doFonte.contains(chave)) {
                sobram.append(chave);
            }
        }
        QStringList faltam;
        for (const QString& texto : doFonte) {
            if (grupos.contains(texto.section(QLatin1Char('.'), 0, 0)) && !chaves.contains(texto)) {
                faltam.append(texto);
            }
        }
        QCOMPARE(faltam, QStringList());
        QCOMPARE(sobram, QStringList());
    }

    void trocaNaHoraComPluralEMilhar() {
        QString visto;
        QObject contexto;
        mdb2sql::traduzir(&contexto, [&visto] { visto = mdb2sql::t("tab.data"); });
        QCOMPARE(visto, QStringLiteral("Dados"));
        QCOMPARE(mdb2sql::tq("sql.rows", 1), QStringLiteral("1 linha"));
        QCOMPARE(mdb2sql::tq("sql.rows", 0), QStringLiteral("0 linhas"));
        QCOMPARE(mdb2sql::tq("terms.not_found", 1), QStringLiteral("Não encontrados (1)")); // no form of its own for one
        QCOMPARE(mdb2sql::formatarNumeroMilhar(-1234567), QStringLiteral("-1.234.567"));
        Idioma::instancia().definir(Lingua::En);
        QCOMPARE(visto, QStringLiteral("Data"));
        QCOMPARE(mdb2sql::tq("sql.rows", 2500), QStringLiteral("2,500 rows"));
        QCOMPARE(mdb2sql::formatarNumeroMilhar(999), QStringLiteral("999"));
        QCOMPARE(mdb2sql::formatarNumeroMilhar(-100), QStringLiteral("-100"));
        QCOMPARE(mdb2sql::formatarNumeroMilhar(1000), QStringLiteral("1,000"));
        Idioma::instancia().definir(Lingua::Es);
        QCOMPARE(visto, QStringLiteral("Datos"));
        QCOMPARE(mdb2sql::linguaDoCodigo(QStringLiteral("xx")), Lingua::PtBr);
        QCOMPARE(mdb2sql::linguaDoCodigo(QStringLiteral("es")), Lingua::Es);
    }
};

QTEST_GUILESS_MAIN(IdiomaTests)
#include "IdiomaTests.moc"
