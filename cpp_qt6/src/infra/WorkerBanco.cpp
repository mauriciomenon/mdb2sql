#include "infra/WorkerBanco.h"

#include <QElapsedTimer>
#include <QMetaObject>

namespace mdb2sql {

    namespace {

        void registrarTiposMeta() {
            static const bool registrado = [] {
                qRegisterMetaType<mdb2sql::EntradaCatalogo>("mdb2sql::EntradaCatalogo");
                qRegisterMetaType<QList<mdb2sql::EntradaCatalogo>>(
                    "QList<mdb2sql::EntradaCatalogo>");
                qRegisterMetaType<mdb2sql::ColunaEsquema>("mdb2sql::ColunaEsquema");
                qRegisterMetaType<QList<mdb2sql::ColunaEsquema>>("QList<mdb2sql::ColunaEsquema>");
                qRegisterMetaType<mdb2sql::FiltroValor>("mdb2sql::FiltroValor");
                qRegisterMetaType<mdb2sql::ConsultaPagina>("mdb2sql::ConsultaPagina");
                qRegisterMetaType<mdb2sql::PaginaDados>("mdb2sql::PaginaDados");
                qRegisterMetaType<mdb2sql::ResultadoContagem>("mdb2sql::ResultadoContagem");
                return true;
            }();
            (void)registrado;
        }

    } // namespace

    WorkerBanco::WorkerBanco(const std::atomic<quint64>* geracaoBanco,
                             const std::atomic<quint64>* geracaoPagina)
        : geracaoBanco_(geracaoBanco), geracaoPagina_(geracaoPagina) {}

    WorkerBanco::~WorkerBanco() {
        catalogo_.fechar();
    }

    void WorkerBanco::encerrar() {
        catalogo_.fechar();
    }

    void WorkerBanco::abrirBanco(quint64 geracao, const QString& caminho) {
        if (geracao != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        if (!catalogo_.abrir(caminho)) {
            emit erroBanco(geracao, catalogo_.erro());
            return;
        }
        const auto entradas = catalogo_.listarEntradas();
        if (!entradas) {
            const QString msg = catalogo_.erro();
            catalogo_.fechar();
            emit erroBanco(geracao, msg);
            return;
        }
        if (geracao != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        emit bancoAberto(geracao, caminho, *entradas);

        QStringList nomes;
        nomes.reserve(entradas->size());
        for (const EntradaCatalogo& e : *entradas) {
            nomes.append(e.nome);
        }
        if (nomes.isEmpty()) {
            emit contagensConcluidas(geracao);
            return;
        }
        QMetaObject::invokeMethod(
            this, [this, geracao, nomes] { contarProximo(geracao, nomes, 0); },
            Qt::QueuedConnection);
    }

    void WorkerBanco::fecharBanco(quint64 geracao) {
        if (geracao != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        catalogo_.fechar();
    }

    void WorkerBanco::contarProximo(quint64 geracao, const QStringList& nomes, int indice) {
        if (geracao != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        if (indice >= nomes.size()) {
            emit contagensConcluidas(geracao);
            return;
        }
        const QString& tabela = nomes.at(indice);
        const ResultadoContagem res = catalogo_.contarTabela(tabela);
        if (geracao != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        emit contagemAtualizada(geracao, tabela, res.ok, res.linhas, res.erro);
        if (indice + 1 >= nomes.size()) {
            emit contagensConcluidas(geracao);
            return;
        }
        QMetaObject::invokeMethod(
            this, [this, geracao, nomes, proximo = indice + 1] {
                contarProximo(geracao, nomes, proximo);
            },
            Qt::QueuedConnection);
    }

    void WorkerBanco::carregarPagina(quint64 geracaoBanco, quint64 geracaoPagina,
                                     const ConsultaPagina& consulta) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire) ||
            geracaoPagina != geracaoPagina_->load(std::memory_order_acquire)) {
            return;
        }
        const auto pagina = catalogo_.paginaTabela(consulta);
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire) ||
            geracaoPagina != geracaoPagina_->load(std::memory_order_acquire)) {
            return;
        }
        if (!pagina) {
            emit erroPagina(geracaoBanco, geracaoPagina, consulta.tabela, catalogo_.erro());
            return;
        }
        emit paginaCarregada(geracaoBanco, geracaoPagina, *pagina);
    }

    void WorkerBanco::carregarEsquema(quint64 geracaoBanco, quint64 geracaoEsquema,
                                      const QString& tabela) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        const auto cols = catalogo_.esquemaTabela(tabela);
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        if (!cols) {
            emit erroEsquema(geracaoBanco, geracaoEsquema, tabela, catalogo_.erro());
            return;
        }
        emit esquemaCarregado(geracaoBanco, geracaoEsquema, tabela, *cols);
    }

    void WorkerBanco::executarSql(quint64 geracaoBanco, quint64 geracaoSql, const QString& sql,
                                  int limite) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        QElapsedTimer cronometro;
        cronometro.start();
        const auto res = catalogo_.executarSqlSomenteLeitura(sql, limite);
        const qint64 ms = cronometro.elapsed();
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        if (!res) {
            emit erroSql(geracaoBanco, geracaoSql, catalogo_.erro());
            return;
        }
        emit sqlExecutado(geracaoBanco, geracaoSql, *res, ms);
    }

    ControladorBanco::ControladorBanco(QObject* pai) : QObject(pai) {
        registrarTiposMeta();
        worker_ = new WorkerBanco(&geracaoBanco_, &geracaoPagina_);
        worker_->moveToThread(&thread_);
        connect(&thread_, &QThread::finished, worker_, &WorkerBanco::encerrar,
                Qt::DirectConnection);
        connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);

        connect(worker_, &WorkerBanco::bancoAberto, this,
                [this](quint64 gen, const QString& caminho, const QList<EntradaCatalogo>& entradas) {
                    if (gen == geracaoBanco_.load(std::memory_order_acquire)) {
                        emit bancoAberto(caminho, entradas);
                    }
                });
        connect(worker_, &WorkerBanco::erroBanco, this,
                [this](quint64 gen, const QString& msg) {
                    if (gen == geracaoBanco_.load(std::memory_order_acquire)) {
                        emit erroBanco(msg);
                    }
                });
        connect(worker_, &WorkerBanco::contagemAtualizada, this,
                [this](quint64 gen, const QString& tabela, bool ok, qint64 linhas,
                       const QString& erro) {
                    if (gen == geracaoBanco_.load(std::memory_order_acquire)) {
                        emit contagemAtualizada(tabela, ok, linhas, erro);
                    }
                });
        connect(worker_, &WorkerBanco::contagensConcluidas, this, [this](quint64 gen) {
            if (gen == geracaoBanco_.load(std::memory_order_acquire)) {
                emit contagensConcluidas();
            }
        });
        connect(worker_, &WorkerBanco::paginaCarregada, this,
                [this](quint64 genBanco, quint64 genPag, const PaginaDados& pagina) {
                    if (genBanco == geracaoBanco_.load(std::memory_order_acquire) &&
                        genPag == geracaoPagina_.load(std::memory_order_acquire)) {
                        emit paginaCarregada(pagina);
                    }
                });
        connect(worker_, &WorkerBanco::erroPagina, this,
                [this](quint64 genBanco, quint64 genPag, const QString& tabela,
                       const QString& msg) {
                    if (genBanco == geracaoBanco_.load(std::memory_order_acquire) &&
                        genPag == geracaoPagina_.load(std::memory_order_acquire)) {
                        emit erroPagina(tabela, msg);
                    }
                });
        connect(worker_, &WorkerBanco::esquemaCarregado, this,
                [this](quint64 genBanco, quint64 genEsq, const QString& tabela,
                       const QList<ColunaEsquema>& cols) {
                    if (genBanco == geracaoBanco_.load(std::memory_order_acquire) &&
                        genEsq == geracaoEsquema_.load(std::memory_order_acquire)) {
                        emit esquemaCarregado(tabela, cols);
                    }
                });
        connect(worker_, &WorkerBanco::erroEsquema, this,
                [this](quint64 genBanco, quint64 genEsq, const QString& tabela,
                       const QString& msg) {
                    if (genBanco == geracaoBanco_.load(std::memory_order_acquire) &&
                        genEsq == geracaoEsquema_.load(std::memory_order_acquire)) {
                        emit erroEsquema(tabela, msg);
                    }
                });
        connect(worker_, &WorkerBanco::sqlExecutado, this,
                [this](quint64 genBanco, quint64 genSql, const PaginaDados& pagina, qint64 ms) {
                    if (genBanco == geracaoBanco_.load(std::memory_order_acquire) &&
                        genSql == geracaoSql_.load(std::memory_order_acquire)) {
                        emit sqlExecutado(pagina, ms);
                    }
                });
        connect(worker_, &WorkerBanco::erroSql, this,
                [this](quint64 genBanco, quint64 genSql, const QString& msg) {
                    if (genBanco == geracaoBanco_.load(std::memory_order_acquire) &&
                        genSql == geracaoSql_.load(std::memory_order_acquire)) {
                        emit erroSql(msg);
                    }
                });

        thread_.setObjectName(QStringLiteral("mdb2sql-worker"));
        thread_.start();
    }

    ControladorBanco::~ControladorBanco() {
        // Cancel any in-flight generation first so queued slots exit immediately,
        // then quit and wait so WorkerBanco::~WorkerBanco() runs on the worker thread.
        geracaoBanco_.fetch_add(1, std::memory_order_acq_rel);
        geracaoPagina_.fetch_add(1, std::memory_order_acq_rel);
        thread_.quit();
        thread_.wait();
    }

    quint64 ControladorBanco::abrirBanco(const QString& caminho) {
        const quint64 gen = geracaoBanco_.fetch_add(1, std::memory_order_acq_rel) + 1;
        geracaoPagina_.fetch_add(1, std::memory_order_acq_rel);
        geracaoEsquema_.fetch_add(1, std::memory_order_acq_rel);
        geracaoSql_.fetch_add(1, std::memory_order_acq_rel);
        QMetaObject::invokeMethod(
            worker_, [w = worker_, gen, caminho] { w->abrirBanco(gen, caminho); },
            Qt::QueuedConnection);
        return gen;
    }

    void ControladorBanco::fecharBanco() {
        const quint64 gen = geracaoBanco_.fetch_add(1, std::memory_order_acq_rel) + 1;
        geracaoPagina_.fetch_add(1, std::memory_order_acq_rel);
        QMetaObject::invokeMethod(
            worker_, [w = worker_, gen] { w->fecharBanco(gen); }, Qt::QueuedConnection);
    }

    quint64 ControladorBanco::carregarPagina(const ConsultaPagina& consulta) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        const quint64 genPag = geracaoPagina_.fetch_add(1, std::memory_order_acq_rel) + 1;
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, genPag, consulta] {
                w->carregarPagina(genBanco, genPag, consulta);
            },
            Qt::QueuedConnection);
        return genPag;
    }

    quint64 ControladorBanco::carregarEsquema(const QString& tabela) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        const quint64 genEsq = geracaoEsquema_.fetch_add(1, std::memory_order_acq_rel) + 1;
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, genEsq, tabela] {
                w->carregarEsquema(genBanco, genEsq, tabela);
            },
            Qt::QueuedConnection);
        return genEsq;
    }

    quint64 ControladorBanco::executarSql(const QString& sql, int limite) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        const quint64 genSql = geracaoSql_.fetch_add(1, std::memory_order_acq_rel) + 1;
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, genSql, sql, limite] {
                w->executarSql(genBanco, genSql, sql, limite);
            },
            Qt::QueuedConnection);
        return genSql;
    }

    quint64 ControladorBanco::geracaoBancoAtual() const {
        return geracaoBanco_.load(std::memory_order_acquire);
    }

    QThread* ControladorBanco::threadWorker() const {
        return const_cast<QThread*>(&thread_);
    }

} // namespace mdb2sql
