#include "dominio/Idioma.h"

#include "dominio/Formatacao.h"

#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>

#include <array>
#include <atomic>

namespace mdb2sql {

    namespace {

        using Catalogo = QHash<QString, QString>;

        constexpr std::array kLinguas = {Lingua::En, Lingua::PtBr, Lingua::Es}; // the order of the enum and of the menu
        std::atomic<Lingua> atual{Lingua::PtBr};

        Catalogo lerCatalogo(Lingua lingua) {
            QFile arquivo(QStringLiteral(":/idiomas/%1.json").arg(codigoDaLingua(lingua)));
            Catalogo catalogo;
            if (arquivo.open(QIODevice::ReadOnly)) {
                const QJsonObject textos = QJsonDocument::fromJson(arquivo.readAll()).object();
                catalogo.reserve(textos.size());
                for (auto it = textos.begin(); it != textos.end(); ++it) {
                    catalogo.insert(it.key(), it.value().toString());
                }
            }
            return catalogo;
        }

        // Read once and never changed: the database thread reads it while the window changes the language.
        const Catalogo& catalogoDe(Lingua lingua) {
            static const std::array<Catalogo, kLinguas.size()> catalogos = {
                lerCatalogo(Lingua::En), lerCatalogo(Lingua::PtBr), lerCatalogo(Lingua::Es)};
            return catalogos.at(static_cast<std::size_t>(lingua));
        }

    } // namespace

    Lingua linguaAtual() {
        return atual.load(std::memory_order_relaxed);
    }

    QString codigoDaLingua(Lingua lingua) {
        switch (lingua) {
        case Lingua::En:
            return QStringLiteral("en");
        case Lingua::Es:
            return QStringLiteral("es");
        case Lingua::PtBr:
            break;
        }
        return QStringLiteral("pt-BR");
    }

    Lingua linguaDoCodigo(const QString& codigo) {
        for (const Lingua lingua : kLinguas) {
            if (codigoDaLingua(lingua) == codigo) {
                return lingua;
            }
        }
        return Lingua::PtBr;
    }

    QString t(const QString& chave) {
        return catalogoDe(linguaAtual()).value(chave, chave); // a missing key shows itself (IdiomaTests finds it)
    }

    QString tn(const char* chave, qint64 n) {
        const QString plural = QLatin1StringView(chave);
        const Catalogo& catalogo = catalogoDe(linguaAtual());
        return n == 1 ? catalogo.value(plural + QLatin1StringView(".one"), t(plural)) : t(plural);
    }

    QString tq(const char* chave, qint64 n) {
        return tn(chave, n).arg(formatarNumeroMilhar(n));
    }

    QStringList emTodasAsLinguas(const char* chave) {
        QStringList textos;
        for (const Lingua lingua : kLinguas) {
            textos.append(catalogoDe(lingua).value(QLatin1StringView(chave)));
        }
        return textos;
    }

    Idioma& Idioma::instancia() {
        static Idioma idioma;
        return idioma;
    }

    void Idioma::definir(Lingua lingua) {
        if (atual.exchange(lingua, std::memory_order_relaxed) != lingua) {
            emit mudou();
        }
    }

} // namespace mdb2sql
