// The columns of a grid: the menu of the titles (fit, hide, show) and the box "Columns of <table>". Hiding a column only
// changes the screen: search, copies of rows and exports go on with every column.
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>

class QDialog;
class QMenu;
class QTableView;

namespace mdb2sql {

    class ColunasDaGrade final : public QObject {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(ColunasDaGrade)

    public:
        // `titulo`: the name of the table in the title of the box. The grid owns the object.
        ColunasDaGrade(QTableView* grade, std::function<QString()> titulo, int respiroDaCelula);

        [[nodiscard]] const QSet<QString>& ocultas() const { return ocultas_; }
        void ocultar(const QSet<QString>& nomes); // the last visible column stays
        // New rows in the model, put there by `trocar`. The same table keeps the widths and the hidden columns, by name;
        // another one starts with every column, as wide as its texts.
        void trocarLinhas(bool mesmaTabela, const std::function<void()>& trocar);
        void ajustarLarguras();
        void abrirCaixa();

        // The menu of the titles; `secao` is -1 outside the columns. The caller shows and deletes it.
        [[nodiscard]] QMenu* criarMenu(int secao);

    signals:
        void mudou();

    private:
        [[nodiscard]] int primeira() const; // 1 when the grid has the column of the marks
        [[nodiscard]] QStringList nomes() const;
        void aplicarOcultas();

        QTableView* grade_;
        std::function<QString()> titulo_;
        int respiroDaCelula_;
        QSet<QString> ocultas_;
        QHash<QString, int> larguras_; // the last one of each column, also while it is hidden
        QPointer<QDialog> caixa_;
    };

} // namespace mdb2sql
