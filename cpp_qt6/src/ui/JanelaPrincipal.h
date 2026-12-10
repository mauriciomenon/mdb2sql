// Main window skeleton of mdb2sql: top bar, table list with filter, four tabs (only Dados works),
// the line under the grid and the status bar box.
#pragma once

#include "infra/CatalogoSqlite.h"

#include <QMainWindow>

class QLabel;
class QLineEdit;
class QModelIndex;
class QPushButton;
class QSortFilterProxyModel;
class QStandardItemModel;
class QTableView;
class QTreeView;

namespace mdb2sql {

    class JanelaPrincipal : public QMainWindow {
        Q_OBJECT

    public:
        explicit JanelaPrincipal(QWidget* pai = nullptr);

        void abrirBanco(const QString& caminho);

    private:
        void escolherArquivo();
        void mostrarTabela(const QModelIndex& indiceProxy);
        void atualizarDicaFiltro();

        CatalogoSqlite catalogo_;
        QLineEdit* caminho_ = nullptr;
        QPushButton* abrir_ = nullptr;
        QPushButton* exportar_ = nullptr;
        QLineEdit* filtro_ = nullptr;
        QTreeView* listaTabelas_ = nullptr;
        QStandardItemModel* modeloTabelas_ = nullptr;
        QSortFilterProxyModel* proxyTabelas_ = nullptr;
        QTableView* grade_ = nullptr;
        QStandardItemModel* modeloGrade_ = nullptr;
        QLabel* linhaBaixo_ = nullptr;
        QLabel* mensagemStatus_ = nullptr;
    };

} // namespace mdb2sql
