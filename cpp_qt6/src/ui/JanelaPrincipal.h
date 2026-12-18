// Main window of mdb2sql (C++/Qt6): async database viewer with Data, Schema and read-only SQL tabs.
#pragma once

#include "infra/WorkerBanco.h"
#include "modelos/ModeloListaTabelas.h"
#include "modelos/ModeloPaginaTabela.h"

#include <QMainWindow>

class QComboBox;
class QDragEnterEvent;
class QDropEvent;
class QLabel;
class QLineEdit;
class QModelIndex;
class QPlainTextEdit;
class QPushButton;
class QSortFilterProxyModel;
class QTabWidget;
class QTableView;
class QTimer;
class QTreeView;
class QWidget;

namespace mdb2sql {

    class JanelaPrincipal : public QMainWindow {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(JanelaPrincipal)

    public:
        explicit JanelaPrincipal(bool temaEscuroInicial, QWidget* pai = nullptr);

        void abrirBanco(const QString& caminho);

    protected:
        void dragEnterEvent(QDragEnterEvent* evento) override;
        void dropEvent(QDropEvent* evento) override;

    private:
        void montarMenus();
        QWidget* criarPainelTabelas();
        QWidget* criarAbaDados();
        QWidget* criarAbaSchema();
        QWidget* criarAbaSql();
        void conectarSinais();

        void escolherArquivo();
        void reabrirBanco();
        void fecharBanco();
        void alternarTema(bool escuro);

        void aoBancoAberto(const QString& caminho, const QList<EntradaCatalogo>& entradas);
        void aoErroBanco(const QString& mensagem);
        void aoContagemAtualizada(const QString& tabela, bool ok, qint64 linhas,
                                  const QString& erro);
        void aoTabelaSelecionada(const QModelIndex& indiceProxy);
        void solicitarPaginaAtual();
        void aoPaginaCarregada(const PaginaDados& pagina);
        void aoErroPagina(const QString& tabela, const QString& mensagem);
        void aoEsquemaCarregado(const QString& tabela, const QList<ColunaEsquema>& colunas);
        void aoErroEsquema(const QString& tabela, const QString& mensagem);
        void executarConsultaSql();
        void aoSqlExecutado(const PaginaDados& pagina, qint64 duracaoMs);
        void aoErroSql(const QString& mensagem);

        void aoCabecalhoClicado(int secao);
        void abrirMenuCelula(const QPoint& pos);
        void atualizarBarraFiltros();
        void atualizarControlesPaginacao();
        void atualizarDicaFiltro();
        void atualizarTituloJanela();

        ControladorBanco controlador_;
        QString caminhoAtual_;
        QString tabelaAtual_;
        QString colunaOrdem_;
        bool ordemDesc_ = false;
        qint64 deslocamentoAtual_ = 0;
        qint64 totalFiltradoAtual_ = 0;
        QList<FiltroValor> filtrosAtivos_;
        bool temaEscuro_ = false;

        QLineEdit* caminho_ = nullptr;
        QPushButton* botaoAbrir_ = nullptr;
        QPushButton* botaoReabrir_ = nullptr;
        QLineEdit* filtroTabelas_ = nullptr;
        QTreeView* listaTabelas_ = nullptr;
        ModeloListaTabelas* modeloTabelas_ = nullptr;
        QSortFilterProxyModel* proxyTabelas_ = nullptr;

        QTabWidget* abas_ = nullptr;
        QLineEdit* buscaDados_ = nullptr;
        QTimer* timerBusca_ = nullptr;
        QComboBox* seletorLinhas_ = nullptr;
        QPushButton* botaoAnterior_ = nullptr;
        QPushButton* botaoProxima_ = nullptr;
        QWidget* barraFiltros_ = nullptr;
        QLabel* textoFiltros_ = nullptr;
        QPushButton* botaoLimparFiltros_ = nullptr;
        QTableView* gradeDados_ = nullptr;
        ModeloPaginaTabela* modeloDados_ = nullptr;
        QLabel* rodapeDados_ = nullptr;

        QTableView* gradeSchema_ = nullptr;
        ModeloPaginaTabela* modeloSchema_ = nullptr;

        QPlainTextEdit* editorSql_ = nullptr;
        QPushButton* botaoExecutarSql_ = nullptr;
        QTableView* gradeSql_ = nullptr;
        ModeloPaginaTabela* modeloSql_ = nullptr;
        QLabel* rodapeSql_ = nullptr;

        QLabel* mensagemStatus_ = nullptr;
    };

} // namespace mdb2sql
