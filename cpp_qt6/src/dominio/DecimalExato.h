// A decimal number as its digits, to compare numbers of any length without rounding.
#pragma once

#include <QString>

namespace mdb2sql {

    struct DecimalNormalizado {
        bool negativo = false;
        QString inteiro;
        QString fracao;
    };

    // False: the text is not a plain decimal number.
    [[nodiscard]] bool decomporDecimalExato(const QString& texto, DecimalNormalizado& out);

    // Negative, zero or positive, as a is less than, equal to or greater than b.
    [[nodiscard]] int compararDecimalExato(const DecimalNormalizado& a, const DecimalNormalizado& b);

} // namespace mdb2sql
