// Independent Advanced Search tab widget:
// - Segmented target ("Nova pesquisa" | "No resultado"), "Limpar", "Voltar", "Pesquisar"
// - Compact 1-line faded step strips inside the top of the terms box (hover tooltip, click edit, 'x' remove)
// - 3 vertically resizable non-collapsible boxes (Terms | Results | Not found) + horizontal List|Grid splitter
// - Independent row markings ("So as marcadas", "Desmarcar todas", Space toggle) and export/copy/save prompts
#pragma once

#include "infra/PesquisaTermos.h"
#include "modelos/ModeloPaginaTabela.h"
#include "ui/Caixas.h"

#include <QHash>
#include <QPlainTextEdit>
#include <QSet>
#include <QWidget>

#include <optional>

class QButtonGroup;
class QCheckBox;
class QFocusEvent;
class QKeyEvent;
class QLabel;
class QListWidget;
class QMenu;
class QMouseEvent;
class QPaintEvent;
class QPushButton;
class QResizeEvent;
class QSortFilterProxyModel;
class QSplitter;
class QTableView;
class QWheelEvent;

namespace mdb2sql {

    class ColunasDaGrade;
    class DicaTermos;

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

    class PainelPesquisaAvancada : public QWidget {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(PainelPesquisaAvancada)

    public:
        enum class EscolhaMarcadas {
            Cancelar,
            SomenteMarcadas,
            ResultadoCompleto
        };

        explicit PainelPesquisaAvancada(QWidget* pai = nullptr);

        void definirBancoAberto(bool aberto);
        void definirTabelaAtual(const QString& tabela);
        void aplicarResultado(const ResultadoPesquisaTermos& resultado, qint64 duracaoMs);
        [[nodiscard]] bool podeExecutarPesquisa() const;
        void executarPesquisa();
        void cancelarPesquisa(); // what was on the screen before it comes back
        void limpar();
        void definirPreferencias(const PreferenciasPesquisa& preferencias); // the stored ones, for the next searches
        void definirContem(bool contem);
        [[nodiscard]] ColunasDaGrade* colunas() const;
        [[nodiscard]] bool obterSelecaoResultado(const ModeloPaginaTabela** modelo,
                                                 QModelIndex* indiceFonte) const;

        [[nodiscard]] bool temLinhasMarcadas() const;
        [[nodiscard]] int totalLinhasMarcadas() const;
        [[nodiscard]] QSet<qint64> marcasDaTabela(const QString& tabela) const;
        [[nodiscard]] PaginaDados paginaMarcadasPreferencial() const;
        [[nodiscard]] QList<QPair<QString, PaginaDados>> paginasMarcadasTodas() const;
        [[nodiscard]] QStringList tabelasEncontradas() const;
        [[nodiscard]] const QList<EtapaPesquisaTermos>& etapasDoResultado() const { return ultimoResultado_.etapas; }
        [[nodiscard]] bool temRelatorio() const { return !pesquisando_ && !ultimoResultado_.tabelas.isEmpty(); }
        // The report with every table of the result; with marked rows, first asks between all the rows and them.
        void pedirRelatorio(const QString& extensao);
        void definirMenuExportar(QMenu* menu); // of the Export button

        [[nodiscard]] EscolhaMarcadas perguntarEscopoMarcadas(const QString& titulo,
                                                              const QString& textoMarcadas,
                                                              const char* pergunta,
                                                              int qtdMarcadasExibida = -1);

        // Test hook to bypass the modal question during automated tests.
        void definirEscolhaMarcadasParaTeste(std::optional<EscolhaMarcadas> escolha);
        [[nodiscard]] int perguntasMarcadasExibidas() const;

        // Accessors used by UI tests.
        [[nodiscard]] EditorTermosComEtapas* editorTermos() const;
        [[nodiscard]] QPlainTextEdit* caixaNaoEncontrados() const;
        [[nodiscard]] QSplitter* divisorVertical() const;
        [[nodiscard]] QSplitter* divisorResultado() const;
        [[nodiscard]] QTableView* gradeResultado() const;
        [[nodiscard]] ModeloPaginaTabela* modeloResultado() const;
        [[nodiscard]] const QList<EtapaPesquisaTermos>& etapasAtivas() const;

    signals:
        void etapasPesquisaSolicitada(const QList<mdb2sql::EtapaPesquisaTermos>& etapas,
                                      const QString& tabelaRestrita);
        void pesquisaCancelada();
        void relatorioSolicitado(const QString& extensao, // empty `marcadas`: every row found, no row limit
                                 const QList<QPair<QString, mdb2sql::PaginaDados>>& marcadas);
        void disponibilidadePesquisaAlterada(bool disponivel);

    private:
        struct SnapshotEtapa {
            QList<EtapaPesquisaTermos> etapas;
            QString tabelaRestrita;
            ResultadoPesquisaTermos resultado;
            qint64 duracaoMs = 0;
        };

        [[nodiscard]] OpcoesTermos lerOpcoesAtuais() const;
        void aplicarOpcoesNosControles(const OpcoesTermos& op);
        void definirAlvoNoResultado(bool noResultado);
        void aoAlvoAlterado(bool noResultado);
        void sincronizarBarraEtapas();
        void atualizarContagemTermos();
        void atualizarEstadoBotoes();
        void atualizarControlesDeMarcas();
        void podarMarcas(const ResultadoPesquisaTermos& resultado);
        [[nodiscard]] QString resumoDoResultado(const ResultadoPesquisaTermos& resultado) const;
        void mostrarTitulos();
        void limparResultado();
        void limparMarcas();
        void retraduzir();
        bool pesquisando_ = false;
        ColunasDaGrade* colunas_ = nullptr;
        QString tabelaMostrada_;
        void atualizarInfoResultado();
        void abrirPreferencias();

        void iniciarPesquisa();
        void voltarEtapa();
        void editarEtapa(int indice);
        void removerEtapa(int indice);
        void dispararEtapas(const QList<EtapaPesquisaTermos>& etapas, const QString& restrita);

        void reconstruirListaTabelas(const QString& preservarTabela = {});
        void aoTabelaResultadoSelecionada(int linha);
        void aoMarcasModeloAlteradas();
        void alternarMarcaLinhaAtual();
        void desmarcarTodas();
        void copiarDadosResultado();
        [[nodiscard]] const ResultadoTabelaTermos* tabelaResultadoAtual() const;

        bool bancoAberto_ = false;
        QString tabelaAtual_;
        QString tabelaRestritaAtiva_;
        QString textoSincronizadoEtapa1_;
        QList<EtapaPesquisaTermos> etapasAtivas_;
        QList<SnapshotEtapa> historico_;
        ResultadoPesquisaTermos ultimoResultado_;
        qint64 ultimaDuracaoMs_ = 0;

        QHash<QString, QSet<qint64>> marcasPorTabela_;
        std::optional<EscolhaMarcadas> escolhaMarcadasTeste_;
        int contadorPerguntasMarcadas_ = 0;

        QButtonGroup* grupoAlvo_ = nullptr;
        QPushButton* botaoAlvoNova_ = nullptr;
        QPushButton* botaoAlvoResultado_ = nullptr;
        QPushButton* botaoModoExato_ = nullptr;
        QPushButton* botaoModoContem_ = nullptr;
        PreferenciasPesquisa preferencias_; // the mode is read from its buttons
        DicaTermos* dicaTermos_ = nullptr;
        QPushButton* botaoLimpar_ = nullptr;
        QPushButton* botaoVoltar_ = nullptr;
        QPushButton* botaoPesquisar_ = nullptr;

        QSplitter* divisorVertical_ = nullptr;
        QLabel* rotuloContagemTermos_ = nullptr;
        EditorTermosComEtapas* caixaTermos_ = nullptr;

        QLabel* resumo_ = nullptr;
        QLabel* infoResultado_ = nullptr;
        QCheckBox* checkSoMarcadas_ = nullptr;
        QPushButton* botaoDesmarcarTodas_ = nullptr;
        QPushButton* botaoCopiarDados_ = nullptr;
        QPushButton* botaoExportarCsv_ = nullptr;
        QPushButton* botaoSalvar_ = nullptr;
        QSplitter* divisorResultado_ = nullptr;
        QListWidget* listaTabelasHit_ = nullptr;
        QTableView* gradeResultado_ = nullptr;
        ModeloPaginaTabela* modeloResultado_ = nullptr;
        QSortFilterProxyModel* proxyResultado_ = nullptr;

        QLabel* rotuloTituloNaoEncontrados_ = nullptr;
        QPlainTextEdit* caixaNaoEncontrados_ = nullptr;
        QPushButton* botaoCopiarNaoEncontrados_ = nullptr;
    };

} // namespace mdb2sql
