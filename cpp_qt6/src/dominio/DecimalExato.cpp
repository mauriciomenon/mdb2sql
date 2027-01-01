#include "dominio/DecimalExato.h"

namespace mdb2sql {

    bool decomporDecimalExato(const QString& texto, DecimalNormalizado& out) {
        const QString s = texto.trimmed();
        if (s.isEmpty()) {
            return false;
        }
        qsizetype i = 0;
        bool neg = false;
        if (s.at(i) == QLatin1Char('-') || s.at(i) == QLatin1Char('+')) {
            neg = (s.at(i) == QLatin1Char('-'));
            ++i;
        }
        if (i >= s.size()) {
            return false;
        }
        QString intPart;
        QString fracPart;
        bool viuPonto = false;
        for (; i < s.size(); ++i) {
            const QChar ch = s.at(i);
            if (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) {
                (viuPonto ? fracPart : intPart).append(ch);
            } else if (ch == QLatin1Char('.') && !viuPonto) {
                viuPonto = true;
            } else {
                return false;
            }
        }
        if (intPart.isEmpty() && fracPart.isEmpty()) {
            return false;
        }
        qsizetype firstNz = 0;
        while (firstNz < intPart.size() && intPart.at(firstNz) == QLatin1Char('0')) {
            ++firstNz;
        }
        intPart = intPart.mid(firstNz);
        while (!fracPart.isEmpty() && fracPart.endsWith(QLatin1Char('0'))) {
            fracPart.chop(1);
        }
        const bool zero = intPart.isEmpty() && fracPart.isEmpty();
        out.negativo = !zero && neg;
        out.inteiro = intPart.isEmpty() ? QStringLiteral("0") : intPart;
        out.fracao = fracPart;
        return true;
    }

    int compararDecimalExato(const DecimalNormalizado& a, const DecimalNormalizado& b) {
        if (a.negativo != b.negativo) {
            return a.negativo ? -1 : 1;
        }
        int mag = 0;
        if (a.inteiro.size() != b.inteiro.size()) {
            mag = (a.inteiro.size() < b.inteiro.size()) ? -1 : 1;
        } else if (a.inteiro != b.inteiro) {
            mag = (a.inteiro < b.inteiro) ? -1 : 1;
        } else if (a.fracao != b.fracao) {
            mag = (a.fracao < b.fracao) ? -1 : 1;
        }
        return a.negativo ? -mag : mag;
    }

} // namespace mdb2sql
