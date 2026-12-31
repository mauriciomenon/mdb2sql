// The box of a save or an export that takes long: what it is writing, a bar and Cancel. The window behind it stays usable.
#pragma once

#include "ui/CaixaBase.h"
#include "ui/RotuloElidido.h"

#include <QProgressBar>
#include <QTimer>

#include <chrono>

namespace mdb2sql {

    class CaixaAndamento final : public QDialog {
    public:
        // Shows itself only if the work is still running after a moment: a fast one does not flash a box.
        CaixaAndamento(QWidget* pai, const QString& titulo, const QString& texto, const std::function<void()>& aoCancelar)
            : QDialog(pai) {
            constexpr std::chrono::milliseconds espera{300};
            constexpr int largura = 502; // the one of the other versions: it never changes with the name of the item
            setObjectName(QStringLiteral("caixaAndamento"));
            setAttribute(Qt::WA_DeleteOnClose);
            setWindowTitle(titulo);
            QVBoxLayout* raiz = criarRaiz(this, tema::espacoTextoBotoes);
            texto_ = new RotuloElidido(texto);
            barra_ = new QProgressBar;
            barra_->setTextVisible(false);
            barra_->setFixedHeight(tema::alturaBarraAndamento);
            barra_->setRange(0, 0); // moves without a measure until the first table is counted
            auto* cancelar = new QPushButton(t("button.cancel"));
            igualarBotoes({cancelar}, emTodasAsLinguas("button.cancel"));
            connect(cancelar, &QPushButton::clicked, this, &QDialog::reject);
            connect(this, &QDialog::rejected, this, aoCancelar); // also Esc and the X
            raiz->addWidget(texto_);
            raiz->addWidget(barra_);
            raiz->addWidget(cancelar, 0, Qt::AlignRight);
            setFixedSize(largura, sizeHint().height());
            QTimer::singleShot(espera, this, &QWidget::show);
        }

        void avancar(int atual, int total, const QString& texto) {
            texto_->setText(texto);
            if (total > 1) {
                barra_->setRange(0, total);
                barra_->setValue(atual);
            }
        }

    private:
        RotuloElidido* texto_ = nullptr;
        QProgressBar* barra_ = nullptr;
    };

} // namespace mdb2sql
