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



        void registrar(NivelLog nivel, const QString& mensagem);
        void copiarTudo();
        void limpar();

        // The errors and warnings that came while the panel was hidden, the last one at the end.
        [[nodiscard]] const QStringList& naoLidos(NivelLog nivel) const { return naoLidos_.at(static_cast<std::size_t>(nivel)); }
        void marcarLidos() { naoLidos_ = {}; }
        bool esquecer(NivelLog nivel, const QString& texto) { return naoLidos_.at(static_cast<std::size_t>(nivel)).removeAll(texto) > 0; }

    signals:
        void recolher();
        void copiado();

    private:
        QPlainTextEdit* areaTexto_ = nullptr;
        QPushButton* botaoCopiar_ = nullptr;
        QPushButton* botaoLimpar_ = nullptr;
        std::array<QStringList, 3> naoLidos_;
    };

} // namespace mdb2sql
