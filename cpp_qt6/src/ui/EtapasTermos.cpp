#include "ui/EtapasTermos.h"

#include "infra/PesquisaTermos.h"
#include "ui/DicaTexto.h"
#include "ui/Tema.h"
#include "ui/Textos.h"

#include <QFocusEvent>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>
#include <QWheelEvent>

#include <algorithm>

namespace mdb2sql {

    namespace {

        QString nomeModo(const OpcoesTermos& opcoes) {
            return opcoes.contem ? t("terms.contains") : t("terms.whole");
        }

    } // namespace

    BarraEtapasTermos::BarraEtapasTermos(QWidget* pai) : QWidget(pai) {
        setObjectName(QStringLiteral("barraEtapasTermos"));
        comNome(this, "terms.steps");
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
        hide();
    }

    void BarraEtapasTermos::definirEtapas(const QList<EtapaPesquisaTermos>& etapas) {
        etapas_ = etapas;
        const int maxScroll = std::max(
            0, static_cast<int>(etapas_.size()) * tema::alturaFaixaEtapa - std::max(0, height() - 1));
        rolagemY_ = std::min(rolagemY_, maxScroll);
        if (etapas_.isEmpty()) {
            linhaHover_ = -1;
            linhaFoco_ = -1;
            hoverRemover_ = false;
        } else if (linhaFoco_ >= static_cast<int>(etapas_.size())) {
            linhaFoco_ = static_cast<int>(etapas_.size()) - 1;
        }
        setAccessibleDescription(
            etapas_.isEmpty()
                ? QString()
                : t("terms.steps_active")
                      .arg(etapas_.size()));
        update();
    }

    int BarraEtapasTermos::quantidadeEtapas() const {
        return static_cast<int>(etapas_.size());
    }

    int BarraEtapasTermos::alturaDesejada() const {
        if (etapas_.isEmpty()) {
            return 0;
        }
        const int visiveis =
            std::min(static_cast<int>(etapas_.size()), tema::maxFaixasEtapaVisiveis);
        return visiveis * tema::alturaFaixaEtapa + 1;
    }

    QRect BarraEtapasTermos::retanguloRemover(int linha) const {
        const int topo = linha * tema::alturaFaixaEtapa - rolagemY_ +
                         (tema::alturaFaixaEtapa - tema::tamanhoBotaoRemoverEtapa) / 2;
        return QRect(width() - tema::margemInternaFaixaX - tema::tamanhoBotaoRemoverEtapa, topo,
                     tema::tamanhoBotaoRemoverEtapa, tema::tamanhoBotaoRemoverEtapa);
    }

    QPoint BarraEtapasTermos::pontoCorpoEtapa(int linha) const {
        const int y = linha * tema::alturaFaixaEtapa - rolagemY_ + tema::alturaFaixaEtapa / 2;
        return QPoint(tema::margemInternaFaixaX + 12, y);
    }

    QString BarraEtapasTermos::rotuloCurtoEtapa(int indice, const EtapaPesquisaTermos& etapa) {
        const ListaTermosParseada lista = parsearListaTermos(etapa.texto, etapa.opcoes);
        const QStringList cabeca = lista.termosOriginais.mid(0, 2);
        const qsizetype sobra = lista.termosOriginais.size() - cabeca.size();
        const QString sufixo =
            sobra > 0 ? QStringLiteral(" (+%1)").arg(sobra) : QString();
        return QStringLiteral("%1. %2: %3%4")
            .arg(indice + 1)
            .arg(nomeModo(etapa.opcoes), cabeca.join(QStringLiteral(", ")), sufixo);
    }

    QString BarraEtapasTermos::dicaCompletaEtapa(int indice, const EtapaPesquisaTermos& etapa) {
        const ListaTermosParseada lista = parsearListaTermos(etapa.texto, etapa.opcoes);
        return t("terms.step")
            .arg(indice + 1)
            .arg(nomeModo(etapa.opcoes), lista.termosOriginais.join(QStringLiteral(", ")));
    }

    QPair<int, bool> BarraEtapasTermos::localizarAlvo(const QPoint& pos) const {
        if (pos.x() < 0 || pos.x() >= width() || pos.y() < 0 || pos.y() >= height() - 1) {
            return {-1, false};
        }
        const int linha = (pos.y() + rolagemY_) / tema::alturaFaixaEtapa;
        if (linha < 0 || linha >= static_cast<int>(etapas_.size())) {
            return {-1, false};
        }
        return {linha, retanguloRemover(linha).contains(pos)};
    }

    void BarraEtapasTermos::paintEvent(QPaintEvent* /*evento*/) {
        if (etapas_.isEmpty()) {
            return;
        }
        const QPalette pal = palette();
        QPainter painter(this);
        painter.fillRect(rect(), pal.color(QPalette::AlternateBase));
        painter.setClipRect(0, 0, width(), std::max(0, height() - 1));

        const QFontMetrics fm = fontMetrics();
        for (int i = 0; i < static_cast<int>(etapas_.size()); ++i) {
            const int topo = i * tema::alturaFaixaEtapa - rolagemY_;
            if (topo + tema::alturaFaixaEtapa <= 0 || topo >= height() - 1) {
                continue;
            }
            const QRect faixa(0, topo, width(), tema::alturaFaixaEtapa);
            const bool destacada = (i == linhaHover_) || (hasFocus() && i == linhaFoco_);
            if (destacada) {
                QColor realce = pal.color(QPalette::Highlight);
                realce.setAlpha(hasFocus() && i == linhaFoco_ ? 56 : 38);
                painter.fillRect(faixa, realce);
            }
            const QRect rectX = retanguloRemover(i);
            const int disp = std::max(24, rectX.left() - tema::margemInternaFaixaX - 6);
            const QString rotulo =
                fm.elidedText(rotuloCurtoEtapa(i, etapas_.at(i)), Qt::ElideRight, disp);

            painter.setPen(pal.color(destacada ? QPalette::Text : QPalette::PlaceholderText));
            painter.drawText(QRect(tema::margemInternaFaixaX, topo, disp, tema::alturaFaixaEtapa),
                             Qt::AlignLeft | Qt::AlignVCenter, rotulo);

            if (i == linhaHover_ && hoverRemover_) {
                painter.save();
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                QColor fundoX = pal.color(QPalette::Mid);
                fundoX.setAlpha(140);
                painter.setBrush(fundoX);
                painter.drawRoundedRect(rectX, 3.0, 3.0);
                painter.restore();
            }
            painter.setPen(pal.color((i == linhaHover_ && hoverRemover_)
                                         ? QPalette::Text
                                         : QPalette::PlaceholderText));
            painter.drawText(rectX, Qt::AlignCenter, QStringLiteral("\u00D7"));
        }

        painter.setClipping(false);
        painter.fillRect(0, height() - 1, width(), 1, pal.color(QPalette::Mid));
    }

    void BarraEtapasTermos::mouseMoveEvent(QMouseEvent* evento) {
        const auto [linha, emRemover] = localizarAlvo(evento->pos());
        if (linha != linhaHover_ || emRemover != hoverRemover_) {
            linhaHover_ = linha;
            hoverRemover_ = emRemover;
            if (linha >= 0) {
                const QString dica = emRemover
                                         ? t("terms.step_remove").arg(linha + 1)
                                         : textoDeDica(dicaCompletaEtapa(linha, etapas_.at(linha)));
                setToolTip(dica);
                QToolTip::showText(evento->globalPosition().toPoint(), dica, this);
            } else {
                setToolTip({});
                QToolTip::hideText();
            }
            update();
        }
        QWidget::mouseMoveEvent(evento);
    }

    void BarraEtapasTermos::leaveEvent(QEvent* evento) {
        if (linhaHover_ != -1 || hoverRemover_) {
            linhaHover_ = -1;
            hoverRemover_ = false;
            update();
        }
        QWidget::leaveEvent(evento);
    }

    void BarraEtapasTermos::wheelEvent(QWheelEvent* evento) {
        const int maxScroll = std::max(
            0, static_cast<int>(etapas_.size()) * tema::alturaFaixaEtapa - std::max(0, height() - 1));
        const int giro = evento->angleDelta().y() != 0 ? evento->angleDelta().y() : evento->pixelDelta().y(); // a touchpad
        if (maxScroll <= 0 || giro == 0) {
            evento->ignore();
            return;
        }
        const int passo = (giro > 0 ? -1 : 1) * tema::alturaFaixaEtapa;
        rolagemY_ = std::clamp(rolagemY_ + passo, 0, maxScroll);
        update();
        evento->accept();
    }

    void BarraEtapasTermos::mousePressEvent(QMouseEvent* evento) {
        if (evento->button() == Qt::LeftButton) {
            const auto [linha, emRemover] = localizarAlvo(evento->pos());
            if (linha >= 0) {
                if (emRemover) {
                    emit removerEtapaSolicitado(linha);
                } else {
                    emit editarEtapaSolicitado(linha);
                }
                evento->accept();
                return;
            }
        }
        QWidget::mousePressEvent(evento);
    }

    void BarraEtapasTermos::garantirLinhaVisivel(int linha) {
        if (linha < 0 || linha >= static_cast<int>(etapas_.size())) {
            return;
        }
        const int topo = linha * tema::alturaFaixaEtapa;
        const int fundo = topo + tema::alturaFaixaEtapa;
        const int areaH = std::max(1, height() - 1);
        if (topo < rolagemY_) {
            rolagemY_ = topo;
        } else if (fundo > rolagemY_ + areaH) {
            rolagemY_ = fundo - areaH;
        }
    }

    void BarraEtapasTermos::keyPressEvent(QKeyEvent* evento) {
        if (etapas_.isEmpty()) {
            QWidget::keyPressEvent(evento);
            return;
        }
        const int n = static_cast<int>(etapas_.size());
        if (linhaFoco_ < 0 || linhaFoco_ >= n) {
            linhaFoco_ = 0;
        }
        switch (evento->key()) {
            case Qt::Key_Up:
                linhaFoco_ = std::max(0, linhaFoco_ - 1);
                garantirLinhaVisivel(linhaFoco_);
                setAccessibleDescription(dicaCompletaEtapa(linhaFoco_, etapas_.at(linhaFoco_)));
                update();
                evento->accept();
                return;
            case Qt::Key_Down:
                linhaFoco_ = std::min(n - 1, linhaFoco_ + 1);
                garantirLinhaVisivel(linhaFoco_);
                setAccessibleDescription(dicaCompletaEtapa(linhaFoco_, etapas_.at(linhaFoco_)));
                update();
                evento->accept();
                return;
            case Qt::Key_Return:
            case Qt::Key_Enter:
            case Qt::Key_Space:
                emit editarEtapaSolicitado(linhaFoco_);
                evento->accept();
                return;
            case Qt::Key_Delete:
            case Qt::Key_Backspace:
                emit removerEtapaSolicitado(linhaFoco_);
                evento->accept();
                return;
            default:
                QWidget::keyPressEvent(evento);
                return;
        }
    }

    void BarraEtapasTermos::focusInEvent(QFocusEvent* evento) {
        if (!etapas_.isEmpty()) {
            if (linhaFoco_ < 0 || linhaFoco_ >= static_cast<int>(etapas_.size())) {
                linhaFoco_ = 0;
            }
            setAccessibleDescription(dicaCompletaEtapa(linhaFoco_, etapas_.at(linhaFoco_)));
        }
        update();
        QWidget::focusInEvent(evento);
    }

    void BarraEtapasTermos::focusOutEvent(QFocusEvent* evento) {
        update();
        QWidget::focusOutEvent(evento);
    }

    EditorTermosComEtapas::EditorTermosComEtapas(QWidget* pai) : QPlainTextEdit(pai) {
        barra_ = new BarraEtapasTermos(this);
    }

    void EditorTermosComEtapas::definirEtapas(const QList<EtapaPesquisaTermos>& etapas) {
        barra_->definirEtapas(etapas);
        atualizarGeometriaBarra();
    }

    BarraEtapasTermos* EditorTermosComEtapas::barraEtapas() const {
        return barra_;
    }

    void EditorTermosComEtapas::resizeEvent(QResizeEvent* evento) {
        QPlainTextEdit::resizeEvent(evento);
        atualizarGeometriaBarra();
    }

    void EditorTermosComEtapas::keyPressEvent(QKeyEvent* evento) {
        if (evento->key() == Qt::Key_Return || evento->key() == Qt::Key_Enter) {
            const Qt::KeyboardModifiers mods = evento->modifiers();
            if (mods == Qt::NoModifier) {
                emit pesquisaEnterSolicitada();
                evento->accept();
                return;
            }
            if (mods == Qt::ControlModifier || mods == Qt::ShiftModifier) {
                textCursor().insertText(QStringLiteral("\n"));
                evento->accept();
                return;
            }
        }
        QPlainTextEdit::keyPressEvent(evento);
    }

    void EditorTermosComEtapas::atualizarGeometriaBarra() {
        if (atualizandoMargem_) {
            return;
        }
        atualizandoMargem_ = true;
        const int altura = barra_->alturaDesejada();
        setViewportMargins(0, altura, 0, 0);
        if (altura > 0) {
            const QRect cr = contentsRect();
            barra_->setGeometry(cr.left(), cr.top(), cr.width(), altura);
            barra_->show();
            barra_->raise();
        } else {
            barra_->hide();
        }
        atualizandoMargem_ = false;
    }

} // namespace mdb2sql
