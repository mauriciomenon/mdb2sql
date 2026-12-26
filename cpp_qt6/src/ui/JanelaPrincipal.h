// Main window of mdb2sql (C++/Qt6): async database viewer with Data, Schema and read-only SQL tabs.
#pragma once

#include "infra/WorkerBanco.h"
#include "modelos/ModeloListaTabelas.h"
#include "modelos/ModeloPaginaTabela.h"

#include <QMainWindow>
#include <QPointer>

class QAction;
class QActionGroup;
class QCloseEvent;
class QComboBox;
class QDialog;
class QDragEnterEvent;
class QDropEvent;
class QLabel;
class QLineEdit;
class QMenu;
class QModelIndex;
class QPlainTextEdit;
class QPushButton;
class QSortFilterProxyModel;
class QTabWidget;
class QTableView;
class QTimer;
class QToolButton;
class QTreeView;
class QWidget;

namespace mdb2sql {

    class PainelLog;
    class PainelPesquisaAvancada;

    class JanelaPrincipal : public QMainWindow {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(JanelaPrincipal)

    public:
        explicit JanelaPrincipal(bool temaEscuroInicial, QWidget* pai = nullptr);

        void abrirBanco(const QString& caminho);
        QMenu* createPopupMenu() override { return nullptr; }

    protected:
        void closeEvent(QCloseEvent* evento) override;
        void dragEnterEvent(QDragEnterEvent* evento) override;
        void dropEvent(QDropEvent* evento) override;

    private:
        enum class AcaoAposSalvar {
            Nenhuma,
            FecharJanela,
            FecharBanco,
            AbrirBanco
        };

        void montarMenus();
        QWidget* criarPainelTabelas();
        QWidget* criarAbaDados();
        QWidget* criarAbaSchema();
        QWidget* criarAbaSql();
        void conectarSinais();

        void escolherArquivo();
        void reabrirBanco();
        void fecharBanco();
        void salvarComoSqlite();
        void exportarTabelaAtualCsv();
        void exportarSqlAtualCsv();
        void exportarBancoXlsxMenu();
        void exportarBancoDuckDbMenu();
        void exportarBancoPastaCsvMenu();
        void exportarTermosCsv(const PaginaDados& pagina);
        void exportarTermosMultiplasPaginas(const QList<QPair<QString, PaginaDados>>& abas);
        void atualizarAcoesSql();
        [[nodiscard]] bool obterSelecaoGradeAtiva(const ModeloPaginaTabela** modelo,
                                                  QModelIndex* indice) const;
        void copiarCelulaAtiva() const;
        void copiarLinhaAtiva(bool comCabecalho) const;
        void focarBuscaDados();
        void limparFiltrosAtivos();
        void mostrarSobre();
        [[nodiscard]] bool confirmarMarcadasPesquisaAvancada(const QString& titulo,
                                                             const QString& rotuloCompleto);
        [[nodiscard]] bool confirmarDescarteConversao(AcaoAposSalvar acao,
                                                      const QString& caminhoAlvo = {});
        [[nodiscard]] ConsultaPagina montarConsultaAtual() const;
        void alternarTema(bool escuro);
        void definirVisibilidadeLog(bool visivel);

        void aoProgressoConversao(int atual, int total, const QString& tabela);
        void aoProgressoExportacao(int atual, int total, const QString& item);
        void aoOrigemBancoAtualizada(bool ehConvertido, const QString& caminhoEfetivo);
        void aoMotorAberto(const QString& descricaoMotor);
        void aoBancoAberto(const QString& caminho, const QList<EntradaCatalogo>& entradas);
        void aoErroBanco(const QString& mensagem);
        void aoContagemAtualizada(const QString& tabela, bool ok, qint64 linhas,
                                  const QString& erro);
        void aoContagensConcluidas();
        void aoTabelaSelecionada(const QModelIndex& indiceProxy);
        void solicitarPaginaAtual();
        void aoPaginaCarregada(const PaginaDados& pagina);
        void aoErroPagina(const QString& tabela, const QString& mensagem);
        void aoEsquemaCarregado(const QString& tabela, const QList<ColunaEsquema>& colunas);
        void aoErroEsquema(const QString& tabela, const QString& mensagem);
        void executarConsultaSql();
        void aoSqlExecutado(const PaginaDados& pagina, qint64 duracaoMs);
        void aoErroSql(const QString& mensagem);
        void aoTermosPesquisados(const ResultadoPesquisaTermos& resultado, qint64 duracaoMs);
        void aoExportacaoConcluida(const QString& destino, bool ok, const QString& erro);
        void aoCopiaSqliteSalva(const QString& destino, bool ok, const QString& erro);

        void aoCabecalhoClicado(int secao);
        void abrirMenuCelula(const QPoint& pos);
        void atualizarBarraFiltros();
        void atualizarControlesPaginacao();
        void atualizarDicaFiltro();
        void atualizarAcoesExportacao();
        void atualizarTituloJanela();

        ControladorBanco controlador_;
        QString caminhoAtual_;
        QString caminhoEfetivo_;
        QString descricaoMotor_;
        bool conversaoNaoSalva_ = false;
        bool exportacaoEmAndamento_ = false;
        AcaoAposSalvar acaoAposSalvar_ = AcaoAposSalvar::Nenhuma;
        QString caminhoAposSalvar_;
        QString sqlEmExecucao_;
        QString ultimaSqlExecutada_;
        QString tabelaAtual_;
        QString colunaOrdem_;
        bool ordemDesc_ = false;
        qint64 deslocamentoAtual_ = 0;
        qint64 totalFiltradoAtual_ = 0;
        QList<FiltroValor> filtrosAtivos_;
        bool temaEscuro_ = false;

        QLineEdit* caminho_ = nullptr;
        QPushButton* botaoAbrir_ = nullptr;
        QPushButton* botaoExportar_ = nullptr;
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

        PainelPesquisaAvancada* painelTermos_ = nullptr;
        PainelLog* painelLog_ = nullptr;

        QMenu* menuExportar_ = nullptr;
        QAction* acaoReabrir_ = nullptr;
        QAction* acaoFechar_ = nullptr;
        QAction* acaoSalvarSqlite_ = nullptr;
        QAction* acaoExportarTabelaCsv_ = nullptr;
        QAction* acaoExportarSqlCsv_ = nullptr;
        QAction* acaoExportarBancoXlsx_ = nullptr;
        QAction* acaoExportarBancoDuckDb_ = nullptr;
        QAction* acaoExportarPastaCsv_ = nullptr;
        QAction* acaoLimparFiltros_ = nullptr;
        QAction* acaoExecutarSql_ = nullptr;
        QAction* acaoExecutarTermos_ = nullptr;
        QAction* acaoToggleLog_ = nullptr;
        QList<QAction*> acoesLinhas_;

        QToolButton* botaoLogStatus_ = nullptr;
        QLabel* mensagemStatus_ = nullptr;
        QLabel* rotuloMotorStatus_ = nullptr;
        QPointer<QDialog> dialogoSobre_;
    };

} // namespace mdb2sql
