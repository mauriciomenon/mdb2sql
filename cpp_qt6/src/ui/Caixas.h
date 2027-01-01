// The dialogs of the program in one place, with the measures of the other versions: 20 px margins, 14 px from the text to
// the buttons, buttons of one size at the bottom right corner.
#pragma once

#include "ui/Preferencias.h"

#include <QString>
#include <QStringList>

class QComboBox;
class QDialog;
class QWidget;

namespace mdb2sql {

    struct Pergunta {
        QString titulo;
        QString texto; // plain text; a line break stays
        QStringList botoes;
        int padrao = 0;             // Enter
        int escape = 0;             // Esc and the X
        int botoesAEsquerda = 0;    // the first ones, at the bottom left corner
        bool larguraDeSaida = false; // the questions on exit have one width in every version
    };

    // Returns the index of the chosen button.
    [[nodiscard]] int perguntar(QWidget* pai, const Pergunta& pergunta);

    // Advanced Search > Preferences...: valid for the next searches. False when canceled.
    [[nodiscard]] bool editarPreferenciasPesquisa(QWidget* pai, PreferenciasPesquisa& preferencias);

    // Settings > Preferences...: what the menu has and the defaults of the Advanced Search. False when canceled.
    [[nodiscard]] bool editarPreferencias(QWidget* pai, PreferenciasGerais& geral, PreferenciasPesquisa& pesquisa,
                                          bool abrirNaPesquisa);

    // Rows: 50, 100, 500, 1000 and Fit to window, in the Data tab and in the preferences.
    void preencherOpcoesDeLinhas(QComboBox* lista);

    // The ? of the Advanced Search: how the terms are compared, with examples.
    void mostrarAjudaPesquisa(QWidget* pai);

    // Help > About, not shown yet; it deletes itself when closed.
    [[nodiscard]] QDialog* criarSobre(QWidget* pai);

} // namespace mdb2sql
