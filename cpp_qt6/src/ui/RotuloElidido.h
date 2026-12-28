// One-line label that never makes the window wider: a long text ends in "..." and the tip shows it whole.
#pragma once

#include <QEvent>
#include <QHelpEvent>
#include <QLabel>
#include <QPainter>
#include <QStyle>
#include <QToolTip>

namespace mdb2sql {

    class RotuloElidido final : public QLabel {
    public:
        explicit RotuloElidido(const QString& texto = {}, QWidget* pai = nullptr)
            : QLabel(texto, pai) {
            // File and table names, engine errors: never read as HTML.
            setTextFormat(Qt::PlainText);
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        }

        [[nodiscard]] QSize minimumSizeHint() const override {
            return {0, QLabel::minimumSizeHint().height()};
        }

    protected:
        void paintEvent(QPaintEvent* /*evento*/) override {
            QPainter p(this);
            style()->drawItemText(&p, contentsRect(), Qt::AlignLeft | Qt::AlignVCenter, palette(),
                                  isEnabled(), textoVisivel(), foregroundRole());
        }

        bool event(QEvent* evento) override {
            if (evento->type() == QEvent::ToolTip && textoVisivel() != umaLinha()) {
                QToolTip::showText(static_cast<QHelpEvent*>(evento)->globalPos(),
                                   text().toHtmlEscaped(), this);
                return true;
            }
            return QLabel::event(evento);
        }

    private:
        [[nodiscard]] QString umaLinha() const {
            QString s = text();
            return s.replace(QLatin1Char('\n'), QLatin1Char(' '));
        }
        [[nodiscard]] QString textoVisivel() const {
            return fontMetrics().elidedText(umaLinha(), Qt::ElideRight, contentsRect().width());
        }
    };

} // namespace mdb2sql
