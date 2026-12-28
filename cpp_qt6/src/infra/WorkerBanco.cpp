#include "infra/WorkerBanco.h"

#include "infra/CatalogoDuckDb.h"
#include "infra/CatalogoSqlite.h"
#include "infra/ClausulasSql.h"
#include "infra/ConversorAccess.h"
#include "infra/Exportador.h"

#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>

#include <chrono>

namespace mdb2sql {

    namespace {

        using ParAbaPagina = QPair<QString, mdb2sql::PaginaDados>;
        using ListaAbasPaginas = QList<ParAbaPagina>;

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
                qRegisterMetaType<ParAbaPagina>("QPair<QString,mdb2sql::PaginaDados>");
                qRegisterMetaType<ListaAbasPaginas>("QList<QPair<QString,mdb2sql::PaginaDados>>");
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

        std::unique_ptr<IMotorBanco> criarMotorParaArquivo(const QString& caminho) {
            if (detectarFormatoArquivoBanco(caminho) == FormatoArquivoBanco::DuckDb) {
                return std::make_unique<CatalogoDuckDb>();
            }
            return std::make_unique<CatalogoSqlite>();
        }

    } // namespace

    WorkerBanco::WorkerBanco(const std::atomic<quint64>* geracaoBanco,
                             const std::atomic<quint64>* geracaoPagina,
                             const std::atomic<quint64>* geracaoEsquema,
                             const std::atomic<quint64>* geracaoSql,
                             const std::atomic<quint64>* geracaoTermos)
        : geracaoBanco_(geracaoBanco),
          geracaoPagina_(geracaoPagina),
          geracaoEsquema_(geracaoEsquema),
          geracaoSql_(geracaoSql),
          geracaoTermos_(geracaoTermos) {}

    bool WorkerBanco::destinoConflitaComOrigem(const QString& destino) const {
        if (motor_ && mesmoCaminho(motor_->caminho(), destino)) {
            return true;
        }
        return !caminhoOriginal_.isEmpty() && mesmoCaminho(caminhoOriginal_, destino);
    }

    WorkerBanco::~WorkerBanco() {
        encerrar();
    }

    void WorkerBanco::interromperPesquisaTermos() {
        if (pesquisandoTermos_.load(std::memory_order_acquire)) {
            interromperMotor();
        }
    }

    void WorkerBanco::falharAbertura(quint64 geracao, const QString& mensagem) {
        emit erroBanco(geracao, mensagem);
        // The previous file stays open: its counts were tied to the generation that just ended.
        if (motor_) {
            iniciarContagens(geracao);
        }
    }

    void WorkerBanco::retomarBancoAnterior(quint64 geracao) {
        if (motor_ && geracao == geracaoBanco_->load(std::memory_order_acquire)) {
            iniciarContagens(geracao);
        }
    }

    void WorkerBanco::iniciarContagens(quint64 geracao) {
        QStringList nomes;
        if (const auto entradas = motor_->listarEntradas()) {
            for (const EntradaCatalogo& e : *entradas) {
                nomes.append(e.nome);
            }
        }
        QMetaObject::invokeMethod(
            this, [this, geracao, nomes] { contarProximo(geracao, nomes, 0); },
            Qt::QueuedConnection);
    }

    void WorkerBanco::interromperMotor() {
        QMutexLocker lock(&mutexMotor_);
        if (motor_) {
            motor_->interromper();
        }
    }

    void WorkerBanco::encerrar() {
        std::unique_ptr<IMotorBanco> anterior;
        {
            QMutexLocker lock(&mutexMotor_);
            anterior = std::move(motor_);
        }
        if (anterior) {
            anterior->fechar();
        }
        caminhoOriginal_.clear();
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
        QString descricaoMotor;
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
                converterAccessComFallback(caminho, novoTemp, {}, cancelCheck, progCb);
            if (conv.cancelado) {
                QFile::remove(novoTemp);
                return;
            }
            if (!conv.ok) {
                QFile::remove(novoTemp);
                falharAbertura(geracao, conv.erro);
                return;
            }
            caminhoEfetivo = novoTemp;
            descricaoMotor = conv.backendUsado;
        }

        if (geracao != geracaoBanco_->load(std::memory_order_acquire)) {
            if (!novoTemp.isEmpty()) {
                QFile::remove(novoTemp);
            }
            return;
        }

        std::unique_ptr<IMotorBanco> novoMotor = criarMotorParaArquivo(caminhoEfetivo);
        if (!novoMotor->abrir(caminhoEfetivo)) {
            if (!novoTemp.isEmpty()) {
                QFile::remove(novoTemp);
            }
            falharAbertura(geracao, novoMotor->erro());
            return;
        }

        const auto entradas = novoMotor->listarEntradas();
        if (!entradas) {
            const QString msg = novoMotor->erro();
            novoMotor->fechar();
            if (!novoTemp.isEmpty()) {
                QFile::remove(novoTemp);
            }
            falharAbertura(geracao, msg);
            return;
        }

        // Swap engines cleanly: close previous engine BEFORE removing its temporary file.
        std::unique_ptr<IMotorBanco> motorAnterior;
        {
            QMutexLocker lock(&mutexMotor_);
            motorAnterior = std::move(motor_);
            motor_ = std::move(novoMotor);
        }
        if (motorAnterior) {
            motorAnterior->fechar();
        }
        const QString tempAnterior = temporarioAtivo_;
        if (!tempAnterior.isEmpty() && tempAnterior != novoTemp) {
            QFile::remove(tempAnterior);
        }
        temporarioAtivo_ = novoTemp;
        caminhoOriginal_ = caminho;

        if (descricaoMotor.isEmpty()) {
            descricaoMotor = motor_->nomeMotor();
        }

        if (geracao != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        emit origemBancoAtualizada(geracao, ehAccess, caminhoEfetivo);
        emit motorAberto(geracao, descricaoMotor);
        emit bancoAberto(geracao, caminho, *entradas);

        iniciarContagens(geracao);
    }

    void WorkerBanco::fecharBanco(quint64 geracao) {
        if (geracao != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        std::unique_ptr<IMotorBanco> anterior;
        {
            QMutexLocker lock(&mutexMotor_);
            anterior = std::move(motor_);
        }
        if (anterior) {
            anterior->fechar();
        }
        caminhoOriginal_.clear();
        removerTemporarioSeExistir();
    }

    void WorkerBanco::contarProximo(quint64 geracao, const QStringList& nomes, int indice) {
        if (geracao != geracaoBanco_->load(std::memory_order_acquire) || !motor_) {
            return;
        }
        if (indice >= nomes.size()) {
            emit contagensConcluidas(geracao);
            return;
        }
        const QString& tabela = nomes.at(indice);
        const ResultadoContagem res = motor_->contarTabela(tabela);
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
        if (!motor_) {
            emit erroPagina(geracaoBanco, geracaoPagina, consulta.tabela,
                            QStringLiteral("Nenhum banco aberto"));
            return;
        }
        const auto pagina = motor_->paginaTabela(consulta);
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire) ||
            geracaoPagina != geracaoPagina_->load(std::memory_order_acquire)) {
            return;
        }
        if (!pagina) {
            emit erroPagina(geracaoBanco, geracaoPagina, consulta.tabela, motor_->erro());
            return;
        }
        emit paginaCarregada(geracaoBanco, geracaoPagina, *pagina);
    }

    void WorkerBanco::carregarEsquema(quint64 geracaoBanco, quint64 geracaoEsquema,
                                      const QString& tabela) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire) ||
            geracaoEsquema != geracaoEsquema_->load(std::memory_order_acquire)) {
            return;
        }
        if (!motor_) {
            emit erroEsquema(geracaoBanco, geracaoEsquema, tabela,
                             QStringLiteral("Nenhum banco aberto"));
            return;
        }
        const auto cols = motor_->esquemaTabela(tabela);
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire) ||
            geracaoEsquema != geracaoEsquema_->load(std::memory_order_acquire)) {
            return;
        }
        if (!cols) {
            emit erroEsquema(geracaoBanco, geracaoEsquema, tabela, motor_->erro());
            return;
        }
        emit esquemaCarregado(geracaoBanco, geracaoEsquema, tabela, *cols);
    }

    void WorkerBanco::executarSql(quint64 geracaoBanco, quint64 geracaoSql, const QString& sql,
                                  int limite) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire) ||
            geracaoSql != geracaoSql_->load(std::memory_order_acquire)) {
            return;
        }
        if (!motor_) {
            emit erroSql(geracaoBanco, geracaoSql, QStringLiteral("Nenhum banco aberto"));
            return;
        }
        QElapsedTimer cronometro;
        cronometro.start();
        const auto res = motor_->executarSqlSomenteLeitura(sql, limite);
        const qint64 ms = cronometro.elapsed();
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire) ||
            geracaoSql != geracaoSql_->load(std::memory_order_acquire)) {
            return;
        }
        if (!res) {
            emit erroSql(geracaoBanco, geracaoSql, motor_->erro());
            return;
        }
        emit sqlExecutado(geracaoBanco, geracaoSql, *res, ms);
    }

    void WorkerBanco::pesquisarEtapasTermos(quint64 geracaoBanco, quint64 geracaoTermos,
                                            const QList<EtapaPesquisaTermos>& etapas,
                                            const QString& tabelaRestrita) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire) ||
            geracaoTermos != geracaoTermos_->load(std::memory_order_acquire) || !motor_) {
            return;
        }
        QElapsedTimer cronometro;
        cronometro.start();
        const auto cancelCheck = [this, geracaoBanco, geracaoTermos] {
            return geracaoBanco != geracaoBanco_->load(std::memory_order_acquire) ||
                   geracaoTermos != geracaoTermos_->load(std::memory_order_acquire);
        };
        pesquisandoTermos_.store(true, std::memory_order_release);
        const ResultadoPesquisaTermos res =
            mdb2sql::pesquisarEtapasTermos(*motor_, etapas, tabelaRestrita, cancelCheck);
        pesquisandoTermos_.store(false, std::memory_order_release);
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

    void WorkerBanco::executarExportacaoCursor(
        quint64 geracaoBanco, const QString& nomeBase, const QString& destino,
        const TokenCancelamento& token,
        const std::function<std::unique_ptr<ICursorDados>()>& abrirCursor) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        if (token.cancelado()) {
            emit exportacaoConcluida(geracaoBanco, destino, false,
                                     QStringLiteral("Exportação cancelada."));
            return;
        }
        if (!motor_) {
            emit exportacaoConcluida(geracaoBanco, destino, false,
                                     QStringLiteral("Nenhum banco aberto"));
            return;
        }
        if (destinoConflitaComOrigem(destino)) {
            emit exportacaoConcluida(
                geracaoBanco, destino, false,
                QStringLiteral("Não e possível sobrescrever o arquivo atualmente aberto."));
            return;
        }
        auto cur = abrirCursor();
        if (!cur) {
            emit exportacaoConcluida(geracaoBanco, destino, false, motor_->erro());
            return;
        }
        QString erro;
        const bool ok =
            exportarCursorFormato(nomeBase, *cur, destino, QLatin1Char(','), true, token, &erro);
        emit exportacaoConcluida(geracaoBanco, destino, ok, erro);
    }

    bool WorkerBanco::gravarBancoPorExtensao(quint64 geracaoBanco, const QString& destino,
                                             const TokenCancelamento& token, QString* erroOut) {
        if (token.cancelado()) {
            if (erroOut) {
                *erroOut = QStringLiteral("Exportação cancelada.");
            }
            return false;
        }
        if (!motor_) {
            if (erroOut) {
                *erroOut = QStringLiteral("Nenhum banco aberto");
            }
            return false;
        }
        if (destinoConflitaComOrigem(destino)) {
            if (erroOut) {
                *erroOut =
                    QStringLiteral("Não e possível sobrescrever o arquivo atualmente aberto.");
            }
            return false;
        }
        const auto prog = [this, geracaoBanco](int atual, int total, const QString& item) {
            emit progressoExportacao(geracaoBanco, atual, total, item);
        };
        const QString ext = QFileInfo(destino).suffix().toLower();
        if (ext == QLatin1StringView("xlsx")) {
            return exportarBancoXlsx(*motor_, destino, token, prog, erroOut);
        }
        if (ext == QLatin1StringView("duckdb") || ext == QLatin1StringView("ddb")) {
            return exportarBancoDuckDb(*motor_, destino, token, prog, erroOut);
        }
        return exportarBancoSqlite(*motor_, destino, token, prog, erroOut);
    }

    void WorkerBanco::exportarTabelaCsv(quint64 geracaoBanco, const ConsultaPagina& consulta,
                                        const QString& destino, const TokenCancelamento& token) {
        executarExportacaoCursor(geracaoBanco, consulta.tabela, destino, token,
                                 [this, &consulta] { return motor_->abrirCursorConsulta(consulta); });
    }

    void WorkerBanco::exportarTermosTabela(quint64 geracaoBanco,
                                           const QList<EtapaPesquisaTermos>& etapas,
                                           const QString& tabela, const QString& destino,
                                           const TokenCancelamento& token) {
        executarExportacaoCursor(geracaoBanco, tabela, destino, token, [this, &etapas, &tabela] {
            return abrirCursorTermos(*motor_, etapas, tabela);
        });
    }

    void WorkerBanco::exportarSqlCsv(quint64 geracaoBanco, const QString& sql,
                                     const QString& destino, const TokenCancelamento& token) {
        executarExportacaoCursor(geracaoBanco, QStringLiteral("consulta_sql"), destino, token,
                                 [this, &sql] { return motor_->abrirCursorSql(sql); });
    }

    bool WorkerBanco::prepararDestinoExportacao(quint64 geracaoBanco, const QString& destino,
                                                const TokenCancelamento& token) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire)) {
            return false;
        }
        if (token.cancelado()) {
            emit exportacaoConcluida(geracaoBanco, destino, false,
                                     QStringLiteral("Exportação cancelada."));
            return false;
        }
        if (destinoConflitaComOrigem(destino)) {
            emit exportacaoConcluida(
                geracaoBanco, destino, false,
                QStringLiteral("Não e possível sobrescrever o arquivo atualmente aberto."));
            return false;
        }
        return true;
    }

    void WorkerBanco::exportarPaginaCsv(quint64 geracaoBanco, const PaginaDados& pagina,
                                        const QString& destino, const TokenCancelamento& token) {
        if (!prepararDestinoExportacao(geracaoBanco, destino, token)) {
            return;
        }
        QString erro;
        const QString base =
            pagina.tabela.isEmpty() ? QStringLiteral("pesquisa_termos") : pagina.tabela;
        const bool ok =
            exportarPaginaFormato(base, pagina, destino, QLatin1Char(','), true, token, &erro);
        emit exportacaoConcluida(geracaoBanco, destino, ok, erro);
    }

    void WorkerBanco::exportarPaginasXlsx(quint64 geracaoBanco,
                                          const QList<QPair<QString, PaginaDados>>& abas,
                                          const QString& destino, const TokenCancelamento& token) {
        if (!prepararDestinoExportacao(geracaoBanco, destino, token)) {
            return;
        }
        QString erro;
        const bool ok = mdb2sql::exportarPaginasFormato(abas, destino, token, &erro);
        emit exportacaoConcluida(geracaoBanco, destino, ok, erro);
    }

    void WorkerBanco::exportarBancoArquivo(quint64 geracaoBanco, const QString& destino,
                                           const TokenCancelamento& token) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        QString erro;
        const bool ok = gravarBancoPorExtensao(geracaoBanco, destino, token, &erro);
        emit exportacaoConcluida(geracaoBanco, destino, ok, erro);
    }

    void WorkerBanco::exportarBancoPastaCsv(quint64 geracaoBanco, const QString& pastaDestino,
                                            const TokenCancelamento& token) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        if (token.cancelado()) {
            emit exportacaoConcluida(geracaoBanco, pastaDestino, false,
                                     QStringLiteral("Exportação cancelada."));
            return;
        }
        if (!motor_) {
            emit exportacaoConcluida(geracaoBanco, pastaDestino, false,
                                     QStringLiteral("Nenhum banco aberto"));
            return;
        }
        const auto prog = [this, geracaoBanco](int atual, int total, const QString& item) {
            emit progressoExportacao(geracaoBanco, atual, total, item);
        };
        QString erro;
        const bool ok = mdb2sql::exportarBancoPastaCsv(*motor_, pastaDestino, QLatin1Char(','),
                                                       true, token, prog, &erro);
        emit exportacaoConcluida(geracaoBanco, pastaDestino, ok, erro);
    }

    void WorkerBanco::salvarCopiaSqlite(quint64 geracaoBanco, const QString& destino,
                                        const TokenCancelamento& token) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        QString erro;
        const bool ok = gravarBancoPorExtensao(geracaoBanco, destino, token, &erro);
        emit copiaSqliteSalva(geracaoBanco, destino, ok, erro);
    }

    ControladorBanco::ControladorBanco(QObject* pai) : QObject(pai) {
        registrarTiposMeta();
        worker_ = new WorkerBanco(&geracaoBanco_, &geracaoPagina_, &geracaoEsquema_, &geracaoSql_,
                                  &geracaoTermos_);
        worker_->moveToThread(&thread_);
        connect(&thread_, &QThread::finished, worker_, &WorkerBanco::encerrar,
                Qt::DirectConnection);

        connect(worker_, &WorkerBanco::progressoConversao, this,
                [this](quint64 gen, int atual, int total, const QString& tabela) {
                    if (gen == geracaoBanco_.load(std::memory_order_acquire)) {
                        emit progressoConversao(atual, total, tabela);
                    }
                });
        connect(worker_, &WorkerBanco::progressoExportacao, this,
                [this](quint64 gen, int atual, int total, const QString& item) {
                    if (gen == geracaoBanco_.load(std::memory_order_acquire)) {
                        emit progressoExportacao(atual, total, item);
                    }
                });
        connect(worker_, &WorkerBanco::origemBancoAtualizada, this,
                [this](quint64 gen, bool ehConvertido, const QString& caminhoEfetivo) {
                    if (gen == geracaoBanco_.load(std::memory_order_acquire)) {
                        emit origemBancoAtualizada(ehConvertido, caminhoEfetivo);
                    }
                });
        connect(worker_, &WorkerBanco::motorAberto, this,
                [this](quint64 gen, const QString& desc) {
                    if (gen == geracaoBanco_.load(std::memory_order_acquire)) {
                        emit motorAberto(desc);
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
        (void)encerrar(QDeadlineTimer(QDeadlineTimer::Forever));
        delete worker_;
    }

    bool ControladorBanco::encerrar(QDeadlineTimer prazo) {
        cancelarExportacao();
        geracaoBanco_.fetch_add(1, std::memory_order_acq_rel);
        geracaoPagina_.fetch_add(1, std::memory_order_acq_rel);
        geracaoTermos_.fetch_add(1, std::memory_order_acq_rel);
        thread_.quit();
        // An interrupt that lands between two queries is lost: repeat it until the thread ends.
        while (!thread_.wait(QDeadlineTimer(std::chrono::milliseconds(50)))) {
            if (prazo.hasExpired()) {
                return false;
            }
            worker_->interromperMotor();
        }
        return true;
    }

    quint64 ControladorBanco::abrirBanco(const QString& caminho) {
        cancelarExportacao();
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

    void ControladorBanco::cancelarAbertura() {
        const quint64 gen = geracaoBanco_.fetch_add(1, std::memory_order_acq_rel) + 1;
        QMetaObject::invokeMethod(
            worker_, [w = worker_, gen] { w->retomarBancoAnterior(gen); }, Qt::QueuedConnection);
    }

    void ControladorBanco::fecharBanco() {
        cancelarExportacao();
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

    TokenCancelamento ControladorBanco::criarTokenExportacao() {
        tokensExportacao_.removeIf(
            [](const TokenCancelamento& tok) { return tok.cancelado(); });
        TokenCancelamento novo = TokenCancelamento::criar();
        tokensExportacao_.append(novo);
        return novo;
    }

    void ControladorBanco::cancelarPesquisaTermos() {
        geracaoTermos_.fetch_add(1, std::memory_order_acq_rel);
        worker_->interromperPesquisaTermos(); // never the export or the page that may be running
    }

    void ControladorBanco::exportarTermosTabela(const QList<EtapaPesquisaTermos>& etapas,
                                                const QString& tabela, const QString& destino) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        const TokenCancelamento token = criarTokenExportacao();
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, etapas, tabela, destino, token] {
                w->exportarTermosTabela(genBanco, etapas, tabela, destino, token);
            },
            Qt::QueuedConnection);
    }

    void ControladorBanco::exportarTabelaCsv(const ConsultaPagina& consulta,
                                             const QString& destino) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        const TokenCancelamento token = criarTokenExportacao();
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, consulta, destino, token] {
                w->exportarTabelaCsv(genBanco, consulta, destino, token);
            },
            Qt::QueuedConnection);
    }

    void ControladorBanco::exportarSqlCsv(const QString& sql, const QString& destino) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        const TokenCancelamento token = criarTokenExportacao();
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, sql, destino, token] {
                w->exportarSqlCsv(genBanco, sql, destino, token);
            },
            Qt::QueuedConnection);
    }

    void ControladorBanco::exportarPaginaCsv(const PaginaDados& pagina, const QString& destino) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        const TokenCancelamento token = criarTokenExportacao();
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, pagina, destino, token] {
                w->exportarPaginaCsv(genBanco, pagina, destino, token);
            },
            Qt::QueuedConnection);
    }

    void ControladorBanco::exportarPaginasXlsx(const QList<QPair<QString, PaginaDados>>& abas,
                                               const QString& destino) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        const TokenCancelamento token = criarTokenExportacao();
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, abas, destino, token] {
                w->exportarPaginasXlsx(genBanco, abas, destino, token);
            },
            Qt::QueuedConnection);
    }

    void ControladorBanco::exportarBancoArquivo(const QString& destino) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        const TokenCancelamento token = criarTokenExportacao();
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, destino, token] {
                w->exportarBancoArquivo(genBanco, destino, token);
            },
            Qt::QueuedConnection);
    }

    void ControladorBanco::exportarBancoPastaCsv(const QString& pastaDestino) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        const TokenCancelamento token = criarTokenExportacao();
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, pastaDestino, token] {
                w->exportarBancoPastaCsv(genBanco, pastaDestino, token);
            },
            Qt::QueuedConnection);
    }

    void ControladorBanco::salvarCopiaSqlite(const QString& destino) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        const TokenCancelamento token = criarTokenExportacao();
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, destino, token] {
                w->salvarCopiaSqlite(genBanco, destino, token);
            },
            Qt::QueuedConnection);
    }

    void ControladorBanco::cancelarExportacao() {
        for (TokenCancelamento& tok : tokensExportacao_) {
            tok.cancelar();
        }
        tokensExportacao_.clear();
        if (worker_) {
            worker_->interromperMotor();
        }
    }

    quint64 ControladorBanco::geracaoBancoAtual() const {
        return geracaoBanco_.load(std::memory_order_acquire);
    }

    QThread* ControladorBanco::threadWorker() const {
        return const_cast<QThread*>(&thread_);
    }

} // namespace mdb2sql
