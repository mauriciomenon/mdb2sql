// Asynchronous database worker running on a dedicated QThread.
// CatalogoSqlite (and its QSqlDatabase handle) lives and dies strictly inside the worker thread.
#pragma once

#include "infra/CatalogoSqlite.h"

#include <QObject>
#include <QThread>

#include <atomic>

namespace mdb2sql {

    class WorkerBanco : public QObject {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(WorkerBanco)

    public:
        WorkerBanco(const std::atomic<quint64>* geracaoBanco,
                    const std::atomic<quint64>* geracaoPagina);
        ~WorkerBanco() override;

    public slots:
        void encerrar();
        void abrirBanco(quint64 geracao, const QString& caminho);
        void fecharBanco(quint64 geracao);
        void contarProximo(quint64 geracao, const QStringList& nomes, int indice);
        void carregarPagina(quint64 geracaoBanco, quint64 geracaoPagina,
                            const mdb2sql::ConsultaPagina& consulta);
        void carregarEsquema(quint64 geracaoBanco, quint64 geracaoEsquema, const QString& tabela);
        void executarSql(quint64 geracaoBanco, quint64 geracaoSql, const QString& sql, int limite);

    signals:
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
        void sqlExecutado(quint64 geracaoBanco, quint64 geracaoSql,
                          const mdb2sql::PaginaDados& pagina, qint64 duracaoMs);
        void erroSql(quint64 geracaoBanco, quint64 geracaoSql, const QString& mensagem);

    private:
        CatalogoSqlite catalogo_;
        const std::atomic<quint64>* geracaoBanco_ = nullptr;
        const std::atomic<quint64>* geracaoPagina_ = nullptr;
    };

    // UI-thread facade owning the QThread and generation counters.
    class ControladorBanco : public QObject {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(ControladorBanco)

    public:
        explicit ControladorBanco(QObject* pai = nullptr);
        ~ControladorBanco() override;

        quint64 abrirBanco(const QString& caminho);
        void fecharBanco();
        quint64 carregarPagina(const ConsultaPagina& consulta);
        quint64 carregarEsquema(const QString& tabela);
        quint64 executarSql(const QString& sql, int limite = 1000);

        [[nodiscard]] quint64 geracaoBancoAtual() const;
        [[nodiscard]] QThread* threadWorker() const;

    signals:
        void bancoAberto(const QString& caminho, const QList<mdb2sql::EntradaCatalogo>& entradas);
        void erroBanco(const QString& mensagem);
        void contagemAtualizada(const QString& tabela, bool ok, qint64 linhas, const QString& erro);
        void contagensConcluidas();
        void paginaCarregada(const mdb2sql::PaginaDados& pagina);
        void erroPagina(const QString& tabela, const QString& mensagem);
        void esquemaCarregado(const QString& tabela, const QList<mdb2sql::ColunaEsquema>& colunas);
        void erroEsquema(const QString& tabela, const QString& mensagem);
        void sqlExecutado(const mdb2sql::PaginaDados& pagina, qint64 duracaoMs);
        void erroSql(const QString& mensagem);

    private:
        QThread thread_;
        WorkerBanco* worker_ = nullptr; // owned by thread_ via QThread::finished -> deleteLater
        std::atomic<quint64> geracaoBanco_{0};
        std::atomic<quint64> geracaoPagina_{0};
        std::atomic<quint64> geracaoEsquema_{0};
        std::atomic<quint64> geracaoSql_{0};
    };

} // namespace mdb2sql
