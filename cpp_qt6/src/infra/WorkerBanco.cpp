#include "infra/WorkerBanco.h"

#include "infra/ConversorAccess.h"
#include "infra/Exportador.h"

#include <QElapsedTimer>
#include <QFile>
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
                qRegisterMetaType<mdb2sql::OpcoesTermos>("mdb2sql::OpcoesTermos");
                qRegisterMetaType<mdb2sql::EtapaPesquisaTermos>("mdb2sql::EtapaPesquisaTermos");
                qRegisterMetaType<QList<mdb2sql::EtapaPesquisaTermos>>(
                    "QList<mdb2sql::EtapaPesquisaTermos>");
                qRegisterMetaType<mdb2sql::ResultadoTabelaTermos>("mdb2sql::ResultadoTabelaTermos");
                qRegisterMetaType<mdb2sql::ResultadoPesquisaTermos>(
                    "mdb2sql::ResultadoPesquisaTermos");
                return true;
            }();
            (void)registrado;
        }

    } // namespace

    WorkerBanco::WorkerBanco(const std::atomic<quint64>* geracaoBanco,
                             const std::atomic<quint64>* geracaoPagina,
                             const std::atomic<quint64>* geracaoTermos)
        : geracaoBanco_(geracaoBanco),
          geracaoPagina_(geracaoPagina),
          geracaoTermos_(geracaoTermos) {}

    WorkerBanco::~WorkerBanco() {
        encerrar();
    }

    void WorkerBanco::encerrar() {
        catalogo_.fechar();
        removerTemporarioSeExistir();
    }

    void WorkerBanco::removerTemporarioSeExistir() {
        if (!temporarioAtivo_.isEmpty()) {
            QFile::remove(temporarioAtivo_);
            temporarioAtivo_.clear();
        }
    }

    void WorkerBanco::abrirBanco(quint64 geracao, const QString& caminho) {
        if (geracao != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }

        QString caminhoEfetivo = caminho;
        QString novoTemp;
        const bool ehAccess = ehArquivoAccess(caminho);
        if (ehAccess) {
            novoTemp = criarCaminhoTemporarioSqlite();
            const auto cancelCheck = [this, geracao] {
                return geracao != geracaoBanco_->load(std::memory_order_acquire);
            };
            const auto progCb = [this, geracao](int atual, int total, const QString& tabela) {
                emit progressoConversao(geracao, atual, total, tabela);
            };
            const ResultadoConversaoAccess conv =
                converterAccessParaSqlite(caminho, novoTemp, {}, cancelCheck, progCb);
            if (conv.cancelado) {
                QFile::remove(novoTemp);
                return;
            }
            if (!conv.ok) {
                QFile::remove(novoTemp);
                emit erroBanco(geracao, conv.erro);
                return;
            }
            caminhoEfetivo = novoTemp;
        }

        if (geracao != geracaoBanco_->load(std::memory_order_acquire)) {
            if (!novoTemp.isEmpty()) {
                QFile::remove(novoTemp);
            }
            return;
        }

        const QString tempAnterior = temporarioAtivo_;
        if (!catalogo_.abrir(caminhoEfetivo)) {
            if (!novoTemp.isEmpty()) {
                QFile::remove(novoTemp);
            }
            emit erroBanco(geracao, catalogo_.erro());
            return;
        }
        // Previous SQLite handle is now closed inside CatalogoSqlite::abrir(); safe to delete old temp.
        if (!tempAnterior.isEmpty() && tempAnterior != novoTemp) {
            QFile::remove(tempAnterior);
        }
        temporarioAtivo_ = novoTemp;

        const auto entradas = catalogo_.listarEntradas();
        if (!entradas) {
            const QString msg = catalogo_.erro();
            catalogo_.fechar();
            removerTemporarioSeExistir();
            emit erroBanco(geracao, msg);
            return;
        }
        if (geracao != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        emit origemBancoAtualizada(geracao, ehAccess, caminhoEfetivo);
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
        removerTemporarioSeExistir();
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

    void WorkerBanco::pesquisarEtapasTermos(quint64 geracaoBanco, quint64 geracaoTermos,
                                            const QList<EtapaPesquisaTermos>& etapas,
                                            const QString& tabelaRestrita) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire) ||
            geracaoTermos != geracaoTermos_->load(std::memory_order_acquire)) {
            return;
        }
        QElapsedTimer cronometro;
        cronometro.start();
        const auto cancelCheck = [this, geracaoBanco, geracaoTermos] {
            return geracaoBanco != geracaoBanco_->load(std::memory_order_acquire) ||
                   geracaoTermos != geracaoTermos_->load(std::memory_order_acquire);
        };
        const ResultadoPesquisaTermos res =
            mdb2sql::pesquisarEtapasTermos(catalogo_, etapas, tabelaRestrita, cancelCheck);
        const qint64 ms = cronometro.elapsed();
        if (res.cancelado || cancelCheck()) {
            return;
        }
        emit termosPesquisados(geracaoBanco, geracaoTermos, res, ms);
    }

    void WorkerBanco::pesquisarTermos(quint64 geracaoBanco, quint64 geracaoTermos,
                                      const QString& texto, const OpcoesTermos& opcoes,
                                      const QString& tabelaRestrita) {
        pesquisarEtapasTermos(geracaoBanco, geracaoTermos, {{texto, opcoes}}, tabelaRestrita);
    }

    void WorkerBanco::exportarTabelaCsv(quint64 geracaoBanco, const ConsultaPagina& consulta,
                                        const QString& destino) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        QString erro;
        const bool ok = exportarConsultaCsv(catalogo_, consulta, destino, QLatin1Char(','), true,
                                            &erro);
        emit exportacaoConcluida(geracaoBanco, destino, ok, erro);
    }

    void WorkerBanco::exportarSqlCsv(quint64 geracaoBanco, const QString& sql,
                                     const QString& destino) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        QString erro;
        const bool ok =
            mdb2sql::exportarSqlCsv(catalogo_, sql, destino, QLatin1Char(','), true, &erro);
        emit exportacaoConcluida(geracaoBanco, destino, ok, erro);
    }

    void WorkerBanco::exportarPaginaCsv(quint64 geracaoBanco, const PaginaDados& pagina,
                                        const QString& destino) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        QString erro;
        const bool ok =
            mdb2sql::exportarPaginaCsv(pagina, destino, QLatin1Char(','), true, &erro);
        emit exportacaoConcluida(geracaoBanco, destino, ok, erro);
    }

    void WorkerBanco::salvarCopiaSqlite(quint64 geracaoBanco, const QString& destino) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        QString erro;
        const bool ok = mdb2sql::salvarCopiaSqlite(catalogo_.caminho(), destino, &erro);
        emit copiaSqliteSalva(geracaoBanco, destino, ok, erro);
    }

    ControladorBanco::ControladorBanco(QObject* pai) : QObject(pai) {
        registrarTiposMeta();
        worker_ = new WorkerBanco(&geracaoBanco_, &geracaoPagina_, &geracaoTermos_);
        worker_->moveToThread(&thread_);
        connect(&thread_, &QThread::finished, worker_, &WorkerBanco::encerrar,
                Qt::DirectConnection);
        connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);

        connect(worker_, &WorkerBanco::progressoConversao, this,
                [this](quint64 gen, int atual, int total, const QString& tabela) {
                    if (gen == geracaoBanco_.load(std::memory_order_acquire)) {
                        emit progressoConversao(atual, total, tabela);
                    }
                });
        connect(worker_, &WorkerBanco::origemBancoAtualizada, this,
                [this](quint64 gen, bool ehConvertido, const QString& caminhoEfetivo) {
                    if (gen == geracaoBanco_.load(std::memory_order_acquire)) {
                        emit origemBancoAtualizada(ehConvertido, caminhoEfetivo);
                    }
                });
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
        connect(worker_, &WorkerBanco::termosPesquisados, this,
                [this](quint64 genBanco, quint64 genTermos,
                       const ResultadoPesquisaTermos& resultado, qint64 ms) {
                    if (genBanco == geracaoBanco_.load(std::memory_order_acquire) &&
                        genTermos == geracaoTermos_.load(std::memory_order_acquire)) {
                        emit termosPesquisados(resultado, ms);
                    }
                });
        connect(worker_, &WorkerBanco::exportacaoConcluida, this,
                [this](quint64 genBanco, const QString& destino, bool ok, const QString& erro) {
                    if (genBanco == geracaoBanco_.load(std::memory_order_acquire)) {
                        emit exportacaoConcluida(destino, ok, erro);
                    }
                });
        connect(worker_, &WorkerBanco::copiaSqliteSalva, this,
                [this](quint64 genBanco, const QString& destino, bool ok, const QString& erro) {
                    if (genBanco == geracaoBanco_.load(std::memory_order_acquire)) {
                        emit copiaSqliteSalva(destino, ok, erro);
                    }
                });

        thread_.setObjectName(QStringLiteral("mdb2sql-worker"));
        thread_.start();
    }

    ControladorBanco::~ControladorBanco() {
        geracaoBanco_.fetch_add(1, std::memory_order_acq_rel);
        geracaoPagina_.fetch_add(1, std::memory_order_acq_rel);
        geracaoTermos_.fetch_add(1, std::memory_order_acq_rel);
        thread_.quit();
        thread_.wait();
    }

    quint64 ControladorBanco::abrirBanco(const QString& caminho) {
        const quint64 gen = geracaoBanco_.fetch_add(1, std::memory_order_acq_rel) + 1;
        geracaoPagina_.fetch_add(1, std::memory_order_acq_rel);
        geracaoEsquema_.fetch_add(1, std::memory_order_acq_rel);
        geracaoSql_.fetch_add(1, std::memory_order_acq_rel);
        geracaoTermos_.fetch_add(1, std::memory_order_acq_rel);
        QMetaObject::invokeMethod(
            worker_, [w = worker_, gen, caminho] { w->abrirBanco(gen, caminho); },
            Qt::QueuedConnection);
        return gen;
    }

    void ControladorBanco::fecharBanco() {
        const quint64 gen = geracaoBanco_.fetch_add(1, std::memory_order_acq_rel) + 1;
        geracaoPagina_.fetch_add(1, std::memory_order_acq_rel);
        geracaoTermos_.fetch_add(1, std::memory_order_acq_rel);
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

    quint64 ControladorBanco::pesquisarEtapasTermos(const QList<EtapaPesquisaTermos>& etapas,
                                                    const QString& tabelaRestrita) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        const quint64 genTermos = geracaoTermos_.fetch_add(1, std::memory_order_acq_rel) + 1;
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, genTermos, etapas, tabelaRestrita] {
                w->pesquisarEtapasTermos(genBanco, genTermos, etapas, tabelaRestrita);
            },
            Qt::QueuedConnection);
        return genTermos;
    }

    quint64 ControladorBanco::pesquisarTermos(const QString& texto, const OpcoesTermos& opcoes,
                                              const QString& tabelaRestrita) {
        return pesquisarEtapasTermos({{texto, opcoes}}, tabelaRestrita);
    }

    void ControladorBanco::exportarTabelaCsv(const ConsultaPagina& consulta,
                                             const QString& destino) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, consulta, destino] {
                w->exportarTabelaCsv(genBanco, consulta, destino);
            },
            Qt::QueuedConnection);
    }

    void ControladorBanco::exportarSqlCsv(const QString& sql, const QString& destino) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, sql, destino] { w->exportarSqlCsv(genBanco, sql, destino); },
            Qt::QueuedConnection);
    }

    void ControladorBanco::exportarPaginaCsv(const PaginaDados& pagina, const QString& destino) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, pagina, destino] {
                w->exportarPaginaCsv(genBanco, pagina, destino);
            },
            Qt::QueuedConnection);
    }

    void ControladorBanco::salvarCopiaSqlite(const QString& destino) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, destino] { w->salvarCopiaSqlite(genBanco, destino); },
            Qt::QueuedConnection);
    }

    quint64 ControladorBanco::geracaoBancoAtual() const {
        return geracaoBanco_.load(std::memory_order_acquire);
    }

    QThread* ControladorBanco::threadWorker() const {
        return const_cast<QThread*>(&thread_);
    }

} // namespace mdb2sql
