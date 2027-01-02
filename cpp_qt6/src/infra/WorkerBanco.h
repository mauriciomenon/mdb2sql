// Asynchronous database worker running on a dedicated QThread.
// Owns IMotorBanco (SQLite or DuckDB) + temporary Access SQLite file strictly inside the worker thread.
#pragma once

#include "dominio/Interfaces.h"
#include "dominio/TokenCancelamento.h"
#include "infra/PesquisaTermos.h"

#include <QDeadlineTimer>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QPair>
#include <QThread>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

namespace mdb2sql {

    class PastaTemporaria;

    class WorkerBanco : public QObject {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(WorkerBanco)

    public:
        WorkerBanco(const std::atomic<quint64>* geracaoBanco,
                    const std::atomic<quint64>* geracaoPagina,
                    const std::atomic<quint64>* geracaoEsquema,
                    const std::atomic<quint64>* geracaoSql,
                    const std::atomic<quint64>* geracaoTermos,
                    const std::atomic<quint64>* geracaoBusca);
        ~WorkerBanco() override;

    public slots:
        void encerrar();
        void limparSobras(); // files of runs that ended without cleaning
        void interromperMotor();
        void interromperPesquisaTermos();
        void interromperExportacao(); // never the page or the search that may be running
        bool interromperSql(quint64 geracaoSql); // only the query of that number; false: it does not run, or the engine cannot stop
        [[nodiscard]] bool motorInterrompivel() const;
        void rodarExportacao(const std::function<void()>& trabalho);
        // `lerDe`: the file saved from `caminho` (an Access one) that is read in its place; empty: `caminho` itself.
        void abrirBanco(quint64 geracao, const QString& caminho, const QString& lerDe = {});
        void fecharBanco(quint64 geracao);
        void retomarBancoAnterior(quint64 geracao);
        void contarProximo(quint64 geracao, const QStringList& nomes, int indice);
        void carregarPagina(quint64 geracaoBanco, quint64 geracaoPagina,
                            const mdb2sql::ConsultaPagina& consulta);
        void carregarEsquema(quint64 geracaoBanco, quint64 geracaoEsquema, const QString& tabela);
        // One table per call, so that a page asked for meanwhile does not wait for the whole search.
        void procurarProxima(quint64 geracaoBanco, quint64 geracaoBusca, const QString& busca, const QStringList& tabelas,
                             int indice, const QList<mdb2sql::EntradaCatalogo>& achadas);
        void executarSql(quint64 geracaoBanco, quint64 geracaoSql, const QString& sql, int limite);
        void pesquisarEtapasTermos(quint64 geracaoBanco, quint64 geracaoTermos,
                                   const QList<mdb2sql::EtapaPesquisaTermos>& etapas,
                                   const QString& tabelaRestrita);
        void lerAchadas(quint64 geracaoBanco, quint64 geracaoTermos, QList<mdb2sql::EtapaPesquisaTermos> etapas, const QString& tabela);
        void exportarTabelaCsv(quint64 geracaoBanco, const mdb2sql::ConsultaPagina& consulta,
                               const QString& destino, const mdb2sql::TokenCancelamento& token);
        void exportarSqlCsv(quint64 geracaoBanco, const QString& sql, const QString& destino,
                            const mdb2sql::TokenCancelamento& token);
        void exportarPaginaCsv(quint64 geracaoBanco, const mdb2sql::PaginaDados& pagina,
                               const QString& destino, const mdb2sql::TokenCancelamento& token);
        void exportarPaginasXlsx(quint64 geracaoBanco,
                                 const QList<QPair<QString, mdb2sql::PaginaDados>>& abas,
                                 const QString& destino, const mdb2sql::TokenCancelamento& token);
        // One sheet, table or file for each of `tabelas`, with the rows `abrir` gives. `destino`: a file or a folder (CSV).
        void exportarConjunto(quint64 geracaoBanco, const QStringList& tabelas,
                              const std::function<std::unique_ptr<mdb2sql::ICursorDados>(mdb2sql::IMotorBanco&, const QString&)>& abrir,
                              const QString& destino, const mdb2sql::TokenCancelamento& token);
        // Table, Column, Type and Nullable of every table.
        void exportarEsquemaDoBanco(quint64 geracaoBanco, const QStringList& tabelas, const QString& nome,
                                    const QString& destino, const mdb2sql::TokenCancelamento& token);
        void exportarBancoArquivo(quint64 geracaoBanco, const QString& destino,
                                  const mdb2sql::TokenCancelamento& token);
        void exportarBancoPastaCsv(quint64 geracaoBanco, const QString& pastaDestino,
                                   const mdb2sql::TokenCancelamento& token);
        void salvarCopiaSqlite(quint64 geracaoBanco, const QString& destino,
                               const mdb2sql::TokenCancelamento& token);

    signals:
        void progressoConversao(quint64 geracao, int atual, int total, const QString& tabela);
        void progressoExportacao(quint64 geracao, int atual, int total, const QString& item);
        void progressoTermos(quint64 geracaoBanco, quint64 geracaoTermos, int atual, int total, const QString& tabela);
        void temporariosRemovidos(int quantos); // files of runs that ended without cleaning
        void origemBancoAtualizada(quint64 geracao, bool ehConvertido,
                                   const QString& caminhoEfetivo);
        void motorAberto(quint64 geracao, const QString& descricaoMotor);
        void bancoAberto(quint64 geracao, const QString& caminho,
                         const QList<mdb2sql::EntradaCatalogo>& entradas);
        void erroBanco(quint64 geracao, const QString& mensagem);
        void contagemAtualizada(quint64 geracao, const QString& tabela, bool ok, qint64 linhas,
                                const QString& erro);
        void contagensConcluidas(quint64 geracao);
        void paginaCarregada(quint64 geracaoBanco, quint64 geracaoPagina,
                             const mdb2sql::PaginaDados& pagina);
        void erroPagina(quint64 geracaoBanco, quint64 geracaoPagina, const QString& tabela,
                        const QString& mensagem);
        void esquemaCarregado(quint64 geracaoBanco, quint64 geracaoEsquema, const QString& tabela,
                              const QList<mdb2sql::ColunaEsquema>& colunas);
        void erroEsquema(quint64 geracaoBanco, quint64 geracaoEsquema, const QString& tabela,
                         const QString& mensagem);
        void tabelasAchadas(quint64 geracaoBanco, quint64 geracaoBusca, const QList<mdb2sql::EntradaCatalogo>& tabelas);
        void tabelaNaoLida(quint64 geracaoBanco, quint64 geracaoBusca, const QString& tabela, const QString& erro);
        void sqlExecutado(quint64 geracaoBanco, quint64 geracaoSql,
                          const mdb2sql::PaginaDados& pagina, qint64 duracaoMs);
        void erroSql(quint64 geracaoBanco, quint64 geracaoSql, const QString& mensagem);
        void termosPesquisados(quint64 geracaoBanco, quint64 geracaoTermos,
                               const mdb2sql::ResultadoPesquisaTermos& resultado, qint64 duracaoMs);
        void achadasLidas(quint64 geracaoBanco, quint64 geracaoTermos, const mdb2sql::PaginaDados& pagina, const QString& erro);
        // `quantos`: the rows or, in the exports of several tables, the tables.
        void exportacaoConcluida(quint64 geracaoBanco, const QString& destino, bool ok,
                                 const QString& erro, qint64 quantos = 0);
        void copiaSqliteSalva(quint64 geracaoBanco, const QString& destino, bool ok,
                              const QString& erro);

    private:
        void removerTemporarioSeExistir();
        void falharAbertura(quint64 geracao, const QString& mensagem);
        void iniciarContagens(quint64 geracao);
        void anunciarAbertura(quint64 geracao);
        [[nodiscard]] bool prepararDestinoExportacao(quint64 geracaoBanco, const QString& destino,
                                                     const TokenCancelamento& token);
        void executarExportacaoCursor(
            quint64 geracaoBanco, const QString& nomeBase, const QString& destino,
            const TokenCancelamento& token,
            const std::function<std::unique_ptr<ICursorDados>()>& abrirCursor);
        [[nodiscard]] bool gravarBancoPorExtensao(quint64 geracaoBanco, const QString& destino,
                                                  const TokenCancelamento& token, QString* erroOut);

        [[nodiscard]] bool destinoConflitaComOrigem(const QString& destino) const;

        mutable QMutex mutexMotor_;
        std::unique_ptr<IMotorBanco> motor_;
        QString caminhoOriginal_;
        QString temporarioAtivo_;
        std::unique_ptr<PastaTemporaria> pastaTemporaria_; // made for the first Access file
        // What the window is told about the open file, kept for a cancel that arrives after the file opened.
        struct Abertura {
            quint64 geracao = 0;
            bool convertido = false;
            QString caminhoEfetivo;
            QString motor;
            QList<EntradaCatalogo> entradas;
        };
        Abertura ultimaAbertura_;
        const std::atomic<quint64>* geracaoBanco_ = nullptr;
        const std::atomic<quint64>* geracaoPagina_ = nullptr;
        const std::atomic<quint64>* geracaoEsquema_ = nullptr;
        const std::atomic<quint64>* geracaoSql_ = nullptr;
        const std::atomic<quint64>* geracaoTermos_ = nullptr;
        const std::atomic<quint64>* geracaoBusca_ = nullptr;
        std::atomic<bool> pesquisandoTermos_{false};
        std::atomic<bool> exportando_{false};
        std::optional<quint64> sqlEmExecucao_; // with mutexMotor_: the interrupt never falls on the next work
    };

    // UI-thread facade owning the QThread and generation counters.
    class ControladorBanco : public QObject {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(ControladorBanco)

    public:
        explicit ControladorBanco(QObject* pai = nullptr);
        ~ControladorBanco() override;

        quint64 abrirBanco(const QString& caminho, const QString& lerDe = {});
        void cancelarAbertura(); // the file that was open before goes on
        void fecharBanco();
        quint64 carregarPagina(const ConsultaPagina& consulta);
        quint64 carregarEsquema(const QString& tabela);
        // The tables with rows that have the words, and how many; a new search or cancelarBusca ends the one before.
        void procurarEmTodas(const QString& busca, const QStringList& tabelas);
        void cancelarBusca();
        quint64 executarSql(const QString& sql, int limite = 1000); // ends the one before
        void cancelarSql(); // its answer is not wanted any more; DuckDB also stops it
        // For what would wait for a long query. False: the engine cannot stop one (SQLite), and it goes on to its end.
        [[nodiscard]] bool cancelarSqlSeParar();
        quint64 pesquisarEtapasTermos(const QList<EtapaPesquisaTermos>& etapas,
                                      const QString& tabelaRestrita = {});
        quint64 pesquisarTermos(const QString& texto, const OpcoesTermos& opcoes,
                                const QString& tabelaRestrita = {});
        // Every row the steps find in one table, for the copy: also the ones a search leaves out of its result.
        void lerAchadas(const QList<EtapaPesquisaTermos>& etapas, const QString& tabela);
        void exportarTabelaCsv(const ConsultaPagina& consulta, const QString& destino);
        void exportarSqlCsv(const QString& sql, const QString& destino);
        void exportarPaginaCsv(const PaginaDados& pagina, const QString& destino);
        void exportarPaginasXlsx(const QList<QPair<QString, PaginaDados>>& abas,
                                 const QString& destino);
        void exportarAchadas(const QString& busca, const QStringList& tabelas, const QString& destino);
        // Every row the steps find in each table: the ones already read (`lidas`), else read again without a limit.
        void exportarRelatorioTermos(const QList<EtapaPesquisaTermos>& etapas, const QStringList& tabelas,
                                     const QHash<QString, PaginaDados>& lidas, const QString& destino);
        void exportarEsquemaDoBanco(const QStringList& tabelas, const QString& nome, const QString& destino);
        void exportarBancoArquivo(const QString& destino);
        void exportarBancoPastaCsv(const QString& pastaDestino);
        void salvarCopiaSqlite(const QString& destino);
        void cancelarExportacao();
        // After a save into SQLite ended without a file: the integers it asks about, and the same save with the answer.
        [[nodiscard]] QList<InteiroLargo> inteirosSemEscolha() const;
        void repetirExportacao(EscolhaInteiro escolha);
        void cancelarPesquisaTermos();
        // Cancels everything and waits for the worker; false = still busy at the deadline.
        [[nodiscard]] bool encerrar(QDeadlineTimer prazo);

        [[nodiscard]] quint64 geracaoBancoAtual() const;
        [[nodiscard]] QThread* threadWorker() const;

    signals:
        void progressoConversao(int atual, int total, const QString& tabela);
        void progressoExportacao(int atual, int total, const QString& item);
        void progressoTermos(int atual, int total, const QString& tabela);
        void temporariosRemovidos(int quantos);
        void origemBancoAtualizada(bool ehConvertido, const QString& caminhoEfetivo);
        void motorAberto(const QString& descricaoMotor);
        void bancoAberto(const QString& caminho, const QList<mdb2sql::EntradaCatalogo>& entradas);
        void erroBanco(const QString& mensagem);
        void contagemAtualizada(const QString& tabela, bool ok, qint64 linhas, const QString& erro);
        void contagensConcluidas();
        void paginaCarregada(const mdb2sql::PaginaDados& pagina);
        void erroPagina(const QString& tabela, const QString& mensagem);
        void esquemaCarregado(const QString& tabela, const QList<mdb2sql::ColunaEsquema>& colunas);
        void erroEsquema(const QString& tabela, const QString& mensagem);
        void tabelasAchadas(const QList<mdb2sql::EntradaCatalogo>& tabelas);
        void tabelaNaoLida(const QString& tabela, const QString& erro); // left out of the search in all the tables or of the schema
        void sqlExecutado(const mdb2sql::PaginaDados& pagina, qint64 duracaoMs);
        void erroSql(const QString& mensagem);
        void termosPesquisados(const mdb2sql::ResultadoPesquisaTermos& resultado, qint64 duracaoMs);
        void achadasLidas(const mdb2sql::PaginaDados& pagina, const QString& erro);
        void exportacaoConcluida(const QString& destino, bool ok, const QString& erro, qint64 quantos);
        void copiaSqliteSalva(const QString& destino, bool ok, const QString& erro);

    private:
        using TrabalhoExportacao =
            std::function<void(WorkerBanco&, quint64, const TokenCancelamento&)>;
        void iniciarExportacao(TrabalhoExportacao trabalho,
                               EscolhaInteiro escolha = EscolhaInteiro::Perguntar);
        void pararSql(quint64 geracaoSql);

        QThread thread_;
        WorkerBanco* worker_ = nullptr; // deleted after thread_ ends
        std::atomic<quint64> geracaoBanco_{0};
        std::atomic<quint64> geracaoPagina_{0};
        std::atomic<quint64> geracaoEsquema_{0};
        std::atomic<quint64> geracaoSql_{0};
        std::atomic<quint64> geracaoTermos_{0};
        std::atomic<quint64> geracaoBusca_{0};
        QList<TokenCancelamento> tokensExportacao_;
        TrabalhoExportacao ultimaExportacao_;
        TokenCancelamento ultimoToken_;
    };

} // namespace mdb2sql
