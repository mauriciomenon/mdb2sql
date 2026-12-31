// What the program keeps between runs: mdb2sql/cpp-qt6.ini in the settings folder of the user, or the file named in
// MDB2SQL_SETTINGS (tests and captures, as in the other versions).
#pragma once

#include "dominio/Idioma.h"
#include "dominio/Tipos.h"
#include "ui/Tema.h"

#include <QString>

namespace mdb2sql {

    // The search of the Data tab and, apart from it, the Advanced Search: the current table or all of them.
    struct PreferenciasGerais {
        tema::Modo modo = tema::Modo::Sistema;
        Lingua lingua = Lingua::PtBr;
        bool soTabelaAtual = false;
        int linhas = kLimitePaginaPadrao; // or kLinhasAjustadas
        bool exibirNulo = false;
        QString pastaPadrao; // where Open starts; empty: Downloads

        [[nodiscard]] bool operator==(const PreferenciasGerais&) const = default;
    };

    struct PreferenciasPesquisa {
        OpcoesTermos opcoes;
        bool soTabelaAtual = false;
    };

    // A value that is missing, or that this version does not know, comes back as the default.
    [[nodiscard]] PreferenciasGerais lerPreferencias();
    void gravarPreferencias(const PreferenciasGerais& preferencias);

    [[nodiscard]] PreferenciasPesquisa lerPreferenciasPesquisa();
    void gravarPreferenciasPesquisa(const PreferenciasPesquisa& preferencias);

    [[nodiscard]] QString pastaDeAbrir(const PreferenciasGerais& preferencias); // always an existing folder
    [[nodiscard]] QString ultimaPastaDeSalvar();                                // empty: none, or it is gone
    void guardarPastaDeSalvar(const QString& pasta);

} // namespace mdb2sql
