// Collapsible session log panel with timestamped entries, Copy all and Clear buttons; the arrow asks to collapse it.
#pragma once

#include <QWidget>

#include <array>

class QPlainTextEdit;
class QPushButton;

namespace mdb2sql {

    enum class NivelLog {
        Info,
        Aviso,
        Erro
    };

    class PainelLog : public QWidget {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(PainelLog)

    public:
        explicit PainelLog(QWidget* pai = nullptr);

        struct Alerta {
            QString texto; // the last one
            int naoLidos = 0;
        };

        void registrar(NivelLog nivel, const QString& mensagem);
        void copiarTudo();
        void limpar();

        // The errors and warnings that came while the panel was hidden.
        [[nodiscard]] const Alerta& alerta(NivelLog nivel) const { return alertas_.at(static_cast<std::size_t>(nivel)); }
        void marcarLidos() { alertas_ = {}; }
        void marcarLido(NivelLog nivel) { alertas_.at(static_cast<std::size_t>(nivel)) = {}; }

    signals:
        void recolher();
        void copiado();

    private:
        QPlainTextEdit* areaTexto_ = nullptr;
        QPushButton* botaoCopiar_ = nullptr;
        QPushButton* botaoLimpar_ = nullptr;
        std::array<Alerta, 3> alertas_;
    };

} // namespace mdb2sql
