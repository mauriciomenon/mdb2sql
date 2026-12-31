// The texts of the program in Portuguese (default), English and Spanish: one JSON per language in resources/idiomas, with
// the keys and the texts of the other versions. The language changes at once, without a restart.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

namespace mdb2sql {

    enum class Lingua {
        En,
        PtBr,
        Es
    };

    [[nodiscard]] Lingua linguaAtual();
    [[nodiscard]] QString codigoDaLingua(Lingua lingua); // "pt-BR", "en", "es", as stored in the settings
    [[nodiscard]] Lingua linguaDoCodigo(const QString& codigo); // unknown: Portuguese

    // The text of a key in the current language, with %1, %2... for QString::arg(). Any thread.
    [[nodiscard]] QString t(const QString& chave);
    [[nodiscard]] inline QString t(const char* chave) { return t(QString::fromLatin1(chave)); }

    // The text for n: the one of "<chave>.one", if there is one, when n is 1 ("Not found (%1)" is the same for every n).
    // tq() also puts n, with its thousands separator, in the place of %1.
    [[nodiscard]] QString tn(const char* chave, qint64 n);
    [[nodiscard]] QString tq(const char* chave, qint64 n);

    // The text in every language: a button has the width of the longest one and does not change with the language.
    [[nodiscard]] QStringList emTodasAsLinguas(const char* chave);

    class Idioma final : public QObject {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(Idioma)

    public:
        [[nodiscard]] static Idioma& instancia();
        void definir(Lingua lingua); // user interface thread

    signals:
        void mudou();

    private:
        Idioma() = default;
    };

    // Runs `aplicar` now and after every change of language, while `contexto` exists.
    template <class F>
    void traduzir(QObject* contexto, F aplicar) {
        aplicar();
        QObject::connect(&Idioma::instancia(), &Idioma::mudou, contexto, std::move(aplicar));
    }

} // namespace mdb2sql
