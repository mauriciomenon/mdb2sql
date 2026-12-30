// Examples of the Advanced Search, the same in every version, and the hint that shows them in the empty terms box.
#pragma once

#include <QStringView>
#include <QWidget>

#include <array>

class QPlainTextEdit;

namespace mdb2sql {

    struct ExemploTermo {
        bool contem = false;
        QStringView termo;
        QStringView acha;
        QStringView naoAcha;
    };

    inline constexpr int kExemplosPorModo = 3;
    inline constexpr std::array<ExemploTermo, 2 * kExemplosPorModo> kExemplosTermos = {{
        {false, u"ABC-123", u"ABC-123, abc-123", u"ABC-1234, AB"},
        {false, u"ação", u"Ação, ACAO", u"reação, ações"},
        {false, u"U9A", u"U9A, u9a", u"U19A, U9A1"},
        {true, u"ABC", u"ABC-123, xabcx", u"AB-C, A BC"},
        {true, u"ação", u"Reação, ACAO 1", u"aça, ações"},
        {true, u"U9", u"U9A, XU9", u"U19A, U 9"},
    }};

    // One block per mode, side by side: the rule and its examples in aligned columns. In a narrow box only the block of the
    // chosen mode. The mouse goes through to the box.
    class DicaTermos final : public QWidget {
    public:
        explicit DicaTermos(QPlainTextEdit* editor);

        void definirContem(bool contem);

    protected:
        bool eventFilter(QObject* alvo, QEvent* evento) override;
        void paintEvent(QPaintEvent* evento) override;

    private:
        bool contem_ = false;
    };

} // namespace mdb2sql
