// The box of the terms of the Advanced Search with the strips of its steps inside the top: hover shows the whole step, a
// click edits it, its x removes it.
#pragma once

#include "dominio/Tipos.h"

#include <QList>
#include <QPair>
#include <QPlainTextEdit>
#include <QPoint>
#include <QRect>
#include <QWidget>

namespace mdb2sql {

    class BarraEtapasTermos : public QWidget {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(BarraEtapasTermos)

    public:
        explicit BarraEtapasTermos(QWidget* pai = nullptr);

        void definirEtapas(const QList<EtapaPesquisaTermos>& etapas);
        [[nodiscard]] int quantidadeEtapas() const;
        [[nodiscard]] int alturaDesejada() const;
        [[nodiscard]] QRect retanguloRemover(int linha) const;
        [[nodiscard]] QPoint pontoCorpoEtapa(int linha) const;

        [[nodiscard]] static QString rotuloCurtoEtapa(int indice, const EtapaPesquisaTermos& etapa);
        [[nodiscard]] static QString dicaCompletaEtapa(int indice,
                                                       const EtapaPesquisaTermos& etapa);

    signals:
        void editarEtapaSolicitado(int indice);
        void removerEtapaSolicitado(int indice);

    protected:
        void paintEvent(QPaintEvent* evento) override;
        void mouseMoveEvent(QMouseEvent* evento) override;
        void mousePressEvent(QMouseEvent* evento) override;
        void leaveEvent(QEvent* evento) override;
        void wheelEvent(QWheelEvent* evento) override;
        void keyPressEvent(QKeyEvent* evento) override;
        void focusInEvent(QFocusEvent* evento) override;
        void focusOutEvent(QFocusEvent* evento) override;

    private:
        [[nodiscard]] QPair<int, bool> localizarAlvo(const QPoint& pos) const;
        void garantirLinhaVisivel(int linha);

        QList<EtapaPesquisaTermos> etapas_;
        int rolagemY_ = 0;
        int linhaHover_ = -1;
        int linhaFoco_ = -1;
        bool hoverRemover_ = false;
    };

    class EditorTermosComEtapas : public QPlainTextEdit {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(EditorTermosComEtapas)

    public:
        explicit EditorTermosComEtapas(QWidget* pai = nullptr);

        void definirEtapas(const QList<EtapaPesquisaTermos>& etapas);
        [[nodiscard]] BarraEtapasTermos* barraEtapas() const;

    signals:
        void pesquisaEnterSolicitada();

    protected:
        void resizeEvent(QResizeEvent* evento) override;
        void keyPressEvent(QKeyEvent* evento) override;

    private:
        void atualizarGeometriaBarra();

        BarraEtapasTermos* barra_ = nullptr;
        bool atualizandoMargem_ = false;
    };

} // namespace mdb2sql
