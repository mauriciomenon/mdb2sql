// Collapsible session log panel with timestamped entries, Copy all and Clear buttons.
#pragma once

#include <QWidget>

class QPlainTextEdit;
class QPushButton;

namespace mdb2sql {

    class PainelLog : public QWidget {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(PainelLog)

    public:
        explicit PainelLog(QWidget* pai = nullptr);

        void registrar(const QString& nivel, const QString& mensagem);
        void copiarTudo() const;
        void limpar();

    private:
        QPlainTextEdit* areaTexto_ = nullptr;
        QPushButton* botaoCopiar_ = nullptr;
        QPushButton* botaoLimpar_ = nullptr;
    };

} // namespace mdb2sql
