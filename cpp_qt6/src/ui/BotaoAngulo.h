// Flat button drawn as "^" (unchecked) or "v" (checked): shows, hides and collapses the Log.
#pragma once

#include "ui/Tema.h"

#include <QPainter>
#include <QToolButton>

namespace mdb2sql {

    class BotaoAngulo final : public QToolButton {
    public:
        explicit BotaoAngulo(const QString& nome, QWidget* pai = nullptr) : QToolButton(pai) {
            setAccessibleName(nome);
            setToolTip(nome);
            setCheckable(true);
            setProperty("angulo", true);
            setFixedSize(tema::larguraBotaoLogStatus, tema::tamanhoBotaoLogStatus);
        }

    protected:
        void paintEvent(QPaintEvent* evento) override {
            QToolButton::paintEvent(evento);
            QPainter p(this);
            tema::desenharAngulo(p, QRectF(rect()).center(), palette().color(QPalette::ButtonText), !isChecked(), 5.0);
        }
    };

} // namespace mdb2sql
