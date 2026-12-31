// What every dialog has in common: 20 px margins and buttons of one size at the bottom.
#pragma once

#include "dominio/Idioma.h"
#include "ui/Tema.h"

#include <QDialog>
#include <QHBoxLayout>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

namespace mdb2sql {

    // The longest text plus its padding, never narrower than the buttons of the top bar. `textos`: what else has to fit,
    // the other languages of the buttons.
    inline void igualarBotoes(const QList<QPushButton*>& botoes, const QStringList& textos = {}) {
        int largura = tema::larguraBotaoComum();
        const auto caber = [&largura](const QFontMetrics& metrica, const QString& texto) {
            largura = std::max(largura, metrica.horizontalAdvance(texto) + 2 * tema::respiroBotaoX);
        };
        for (const QPushButton* botao : botoes) {
            caber(botao->fontMetrics(), botao->text());
        }
        for (const QString& texto : textos) {
            caber(botoes.first()->fontMetrics(), texto);
        }
        for (QPushButton* botao : botoes) {
            botao->setFixedSize(largura, tema::alturaControle);
        }
    }

    inline QVBoxLayout* criarRaiz(QDialog* caixa, int espaco) {
        auto* raiz = new QVBoxLayout(caixa);
        raiz->setContentsMargins(tema::margemCaixa, tema::margemCaixa, tema::margemCaixa, tema::margemCaixa);
        raiz->setSpacing(espaco);
        return raiz;
    }

    // OK and Cancel at the right; Enter is OK.
    inline QHBoxLayout* linhaOkCancelar(QDialog* caixa) {
        auto* ok = new QPushButton(t("button.ok"));
        auto* cancelar = new QPushButton(t("button.cancel"));
        QObject::connect(ok, &QPushButton::clicked, caixa, &QDialog::accept);
        QObject::connect(cancelar, &QPushButton::clicked, caixa, &QDialog::reject);
        igualarBotoes({ok, cancelar}, emTodasAsLinguas("button.ok") + emTodasAsLinguas("button.cancel"));
        auto* linha = new QHBoxLayout;
        linha->setSpacing(tema::espacoGrupo);
        linha->addStretch(1);
        linha->addWidget(ok);
        linha->addWidget(cancelar);
        ok->setDefault(true);
        ok->setFocus();
        return linha;
    }

} // namespace mdb2sql
