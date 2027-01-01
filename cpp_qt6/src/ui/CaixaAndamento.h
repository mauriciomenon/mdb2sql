// The box of a long work (a save, an export, the Advanced Search): what it is doing, a bar and Cancel. The window behind it
// stays usable.
#pragma once

#include "ui/CaixaBase.h"
#include "ui/RotuloElidido.h"

#include <QProgressBar>
#include <QTimer>

#include <chrono>
#include <functional>

namespace mdb2sql {

    // The thin line of a wait; it moves without a measure until definirAndamento.
    inline QProgressBar* criarBarraDeEspera() {
        auto* barra = new QProgressBar;
        barra->setTextVisible(false);
        barra->setFixedHeight(tema::alturaBarraAndamento);
        barra->setRange(0, 0);
        return barra;
    }

    inline void definirAndamento(QProgressBar* barra, int atual, int total) {
        if (total > 1) {
            barra->setRange(0, total);
            barra->setValue(atual);
        }
    }

    class CaixaAndamento final : public QDialog {
    public:
        // Shows itself only if the work is still running after a moment: a fast one does not flash a box.
        CaixaAndamento(QWidget* pai, const QString& titulo, const QString& texto, const std::function<void()>& aoCancelar)
            : QDialog(pai) {
            constexpr std::chrono::milliseconds demora{300};
            constexpr int largura = 502; // the one of the other versions: it never changes with the name of the item
            setObjectName(QStringLiteral("caixaAndamento"));
            setWindowTitle(titulo);
            QVBoxLayout* raiz = criarRaiz(this, tema::espacoTextoBotoes);
            texto_ = new RotuloElidido(texto);
            barra_ = criarBarraDeEspera();
            auto* cancelar = new QPushButton(t("button.cancel"));
            igualarBotoes({cancelar}, emTodasAsLinguas("button.cancel"));
            connect(cancelar, &QPushButton::clicked, this, &QDialog::reject);
            connect(this, &QDialog::rejected, this, aoCancelar); // also Esc and the X
            raiz->addWidget(texto_);
            raiz->addWidget(barra_);
            raiz->addWidget(cancelar, 0, Qt::AlignRight);
            setFixedSize(largura, sizeHint().height());
            espera_.setSingleShot(true);
            connect(&espera_, &QTimer::timeout, this, &QWidget::show);
            espera_.start(demora);
        }

        void avancar(int atual, int total, const QString& texto) {
            texto_->setText(texto);
            definirAndamento(barra_, atual, total);
        }

        void encerrar() { // the work ended; also from inside aoCancelar
            espera_.stop();
            hide();
            deleteLater();
        }

    private:
        QTimer espera_;
        RotuloElidido* texto_ = nullptr;
        QProgressBar* barra_ = nullptr;
    };

} // namespace mdb2sql
