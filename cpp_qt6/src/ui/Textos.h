// Fixed texts of the widgets, menus and actions: set from a key now and again on every change of language.
#pragma once

#include "dominio/Idioma.h"

namespace mdb2sql {

    template <class W>
    W* comTexto(W* alvo, const char* chave) {
        traduzir(alvo, [alvo, chave] {
            if constexpr (requires { alvo->setText(QString()); }) {
                alvo->setText(t(chave));
            } else {
                alvo->setTitle(t(chave)); // a menu
            }
        });
        return alvo;
    }

    template <class W>
    W* comNome(W* alvo, const char* chave) { // for the screen readers
        traduzir(alvo, [alvo, chave] { alvo->setAccessibleName(t(chave)); });
        return alvo;
    }

    template <class W>
    W* comDica(W* alvo, const char* chave) {
        traduzir(alvo, [alvo, chave] { alvo->setToolTip(t(chave)); });
        return alvo;
    }

    template <class W>
    W* comFundo(W* alvo, const char* chave) { // the hint of an empty box
        traduzir(alvo, [alvo, chave] { alvo->setPlaceholderText(t(chave)); });
        return alvo;
    }

} // namespace mdb2sql
