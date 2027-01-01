#include "infra/WorkerBanco.h"

#include "dominio/Arquivos.h"
#include "dominio/Idioma.h"
#include "infra/CatalogoDuckDb.h"
#include "infra/CatalogoSqlite.h"
#include "infra/ClausulasSql.h"
#include "infra/ConversorAccess.h"
#include "infra/Exportador.h"
#include "infra/LinhasMarcadas.h"
#include "infra/PastaTemporaria.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QScopeGuard>
#include <QTimer>

#include <chrono>
#include <limits>

namespace mdb2sql {

    namespace {

        using ParAbaPagina = QPair<QString, mdb2sql::PaginaDados>;
        using ListaAbasPaginas = QList<ParAbaPagina>;
        constexpr std::chrono::milliseconds kEntreInterrupcoes{50};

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
                             const std::atomic<quint64>* geracaoTermos,
                             const std::atomic<quint64>* geracaoBusca)
        : geracaoBanco_(geracaoBanco),
          geracaoPagina_(geracaoPagina),
          geracaoEsquema_(geracaoEsquema),
          geracaoSql_(geracaoSql),
          geracaoTermos_(geracaoTermos),
          geracaoBusca_(geracaoBusca) {}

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

    void WorkerBanco::interromperExportacao() {
        if (exportando_.load(std::memory_order_acquire)) {
            interromperMotor();
        }
    }

    bool WorkerBanco::interromperSql(quint64 geracaoSql) {
        const QMutexLocker lock(&mutexMotor_);
        const bool rodando = motor_ && motor_->interrompivel() && sqlEmExecucao_ == geracaoSql;
        if (rodando) {
            motor_->interromper();
        }
        return rodando;
    }

    bool WorkerBanco::motorInterrompivel() const {
        const QMutexLocker lock(&mutexMotor_);
        return motor_ && motor_->interrompivel();
    }

    void WorkerBanco::rodarExportacao(const std::function<void()>& trabalho) {
        exportando_.store(true, std::memory_order_release);
        trabalho();
        exportando_.store(false, std::memory_order_release);
    }

    void WorkerBanco::limparSobras() {
        if (const int quantos = limparPastasAntigas(QDir::tempPath())) {
            emit temporariosRemovidos(quantos);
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
        if (!motor_ || geracao != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        if (ultimaAbertura_.geracao + 1 == geracao) {
            anunciarAbertura(geracao); // canceled too late: the new file is already the open one
        } else {
            iniciarContagens(geracao);
        }
    }

    void WorkerBanco::anunciarAbertura(quint64 geracao) {
        emit origemBancoAtualizada(geracao, ultimaAbertura_.convertido, ultimaAbertura_.caminhoEfetivo);
        emit motorAberto(geracao, ultimaAbertura_.motor);
        emit bancoAberto(geracao, caminhoOriginal_, ultimaAbertura_.entradas);
        iniciarContagens(geracao);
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
        pastaTemporaria_.reset();
    }

    void WorkerBanco::removerTemporarioSeExistir() {
        if (!temporarioAtivo_.isEmpty()) {
            QFile::remove(temporarioAtivo_);
            temporarioAtivo_.clear();
        }
    }

    void WorkerBanco::abrirBanco(quint64 geracao, const QString& caminho, const QString& lerDe) {
        if (geracao != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }

        QString caminhoEfetivo = lerDe.isEmpty() ? caminho : lerDe;
        QString novoTemp;
        QString descricaoMotor;
        const bool ehAccess = ehArquivoAccess(caminhoEfetivo);
        if (ehAccess) {
            if (!pastaTemporaria_) {
                // Beside the file only when the temporary folder takes no files (the leftovers of that one went at the start).
                const QStringList lugares = {QDir::tempPath(), QFileInfo(caminho).absolutePath()};
                if (const int removidos = limparPastasAntigas(lugares.at(1))) {
                    emit temporariosRemovidos(removidos);
                }
                pastaTemporaria_ = std::make_unique<PastaTemporaria>(lugares);
            }
            novoTemp = pastaTemporaria_->novoArquivo();
            if (novoTemp.isEmpty()) {
                pastaTemporaria_.reset(); // tries again with the next file
                falharAbertura(geracao, t("error.no_temp"));
                return;
            }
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
            if (!lerDe.isEmpty()) {
                abrirBanco(geracao, caminho); // the saved file does not open: the Access one is converted again
                return;
            }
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

        if (geracao != geracaoBanco_->load(std::memory_order_acquire)) {
            novoMotor->fechar(); // canceled while it opened: the previous file stays open
            if (!novoTemp.isEmpty()) {
                QFile::remove(novoTemp);
            }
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

        ultimaAbertura_ = {geracao, ehAccess, caminhoEfetivo, descricaoMotor, *entradas};
        if (geracao == geracaoBanco_->load(std::memory_order_acquire)) {
            anunciarAbertura(geracao);
        }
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
                            t("status.empty"));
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
                             t("status.empty"));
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
        const auto marcar = [this](std::optional<quint64> geracao) {
            const QMutexLocker lock(&mutexMotor_);
            sqlEmExecucao_ = geracao;
        };
        marcar(geracaoSql); // before the check below: a cancel that comes after it finds the query here
        const auto fim = qScopeGuard([&marcar] { marcar({}); });
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire) ||
            geracaoSql != geracaoSql_->load(std::memory_order_acquire)) {
            return;
        }
        if (!motor_) {
            emit erroSql(geracaoBanco, geracaoSql, t("status.empty"));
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
        const ResultadoPesquisaTermos res = mdb2sql::pesquisarEtapasTermos(
            *motor_, etapas, tabelaRestrita, cancelCheck, [this, geracaoBanco, geracaoTermos](int atual, int total, const QString& tabela) {
                emit progressoTermos(geracaoBanco, geracaoTermos, atual, total, tabela);
            });
        pesquisandoTermos_.store(false, std::memory_order_release);
        const qint64 ms = cronometro.elapsed();
        if (res.cancelado || cancelCheck()) {
            return;
        }
        emit termosPesquisados(geracaoBanco, geracaoTermos, res, ms);
    }

    void WorkerBanco::lerAchadas(quint64 geracaoBanco, quint64 geracaoTermos, QList<EtapaPesquisaTermos> etapas, const QString& tabela) {
        if (!motor_) {
            return;
        }
        for (EtapaPesquisaTermos& etapa : etapas) {
            etapa.opcoes.limiteLinhasPorTabela = std::numeric_limits<int>::max();
        }
        const auto cancelCheck = [this, geracaoBanco, geracaoTermos] {
            return geracaoBanco != geracaoBanco_->load(std::memory_order_acquire) ||
                   geracaoTermos != geracaoTermos_->load(std::memory_order_acquire); // another search does not wait for this copy
        };
        const ResultadoPesquisaTermos res = mdb2sql::pesquisarEtapasTermos(*motor_, etapas, tabela, cancelCheck);
        if (!res.cancelado && !cancelCheck()) {
            emit achadasLidas(geracaoBanco, geracaoTermos, res.tabelas.isEmpty() ? PaginaDados{} : res.tabelas.constFirst().pagina,
                              res.avisos.join(QLatin1Char('\n')));
        }
    }

    namespace {

        // The rows a writer took from another cursor.
        class CursorContado final : public ICursorDados {
        public:
            explicit CursorContado(std::unique_ptr<ICursorDados> origem) : origem_(std::move(origem)) {}
            [[nodiscard]] QStringList colunas() const override { return origem_->colunas(); }
            [[nodiscard]] QList<bool> colunasNumericas() const override { return origem_->colunasNumericas(); }
            [[nodiscard]] QStringList tiposDeclarados() const override { return origem_->tiposDeclarados(); }
            [[nodiscard]] bool proximo() override {
                const bool ha = origem_->proximo();
                linhas_ += ha ? 1 : 0;
                return ha;
            }
            [[nodiscard]] QVariant valor(int coluna) const override { return origem_->valor(coluna); }
            [[nodiscard]] QString erro() const override { return origem_->erro(); }
            [[nodiscard]] qint64 linhas() const { return linhas_; }

        private:
            std::unique_ptr<ICursorDados> origem_;
            qint64 linhas_ = 0;
        };

    } // namespace

    void WorkerBanco::executarExportacaoCursor(
        quint64 geracaoBanco, const QString& nomeBase, const QString& destino,
        const TokenCancelamento& token,
        const std::function<std::unique_ptr<ICursorDados>()>& abrirCursor) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        if (token.cancelado()) {
            emit exportacaoConcluida(geracaoBanco, destino, false,
                                     t("error.export_cancelled"));
            return;
        }
        if (!motor_) {
            emit exportacaoConcluida(geracaoBanco, destino, false,
                                     t("status.empty"));
            return;
        }
        if (destinoConflitaComOrigem(destino)) {
            emit exportacaoConcluida(
                geracaoBanco, destino, false,
                t("error.save_open"));
            return;
        }
        auto aberto = abrirCursor();
        if (!aberto) {
            emit exportacaoConcluida(geracaoBanco, destino, false, motor_->erro());
            return;
        }
        CursorContado cur(std::move(aberto));
        QString erro;
        const bool ok =
            exportarCursorFormato(nomeBase, cur, destino, QLatin1Char(','), true, token, &erro);
        emit exportacaoConcluida(geracaoBanco, destino, ok, erro, cur.linhas());
    }

    bool WorkerBanco::gravarBancoPorExtensao(quint64 geracaoBanco, const QString& destino,
                                             const TokenCancelamento& token, QString* erroOut) {
        if (token.cancelado()) {
            if (erroOut) {
                *erroOut = t("error.export_cancelled");
            }
            return false;
        }
        if (!motor_) {
            if (erroOut) {
                *erroOut = t("status.empty");
            }
            return false;
        }
        if (destinoConflitaComOrigem(destino)) {
            if (erroOut) {
                *erroOut =
                    t("error.save_open");
            }
            return false;
        }
        const auto prog = [this, geracaoBanco](int atual, int total, const QString& item) {
            emit progressoExportacao(geracaoBanco, atual, total, item);
        };
        const FormatoArquivo formato = formatoDoArquivo(destino);
        const auto gravar = formato == FormatoArquivo::Excel    ? exportarBancoXlsx
                            : formato == FormatoArquivo::DuckDb ? exportarBancoDuckDb
                                                                : exportarBancoSqlite;
        return gravar(*motor_, destino, token, prog, erroOut);
    }

    void WorkerBanco::exportarTabelaCsv(quint64 geracaoBanco, const ConsultaPagina& consulta,
                                        const QString& destino, const TokenCancelamento& token) {
        executarExportacaoCursor(geracaoBanco, consulta.tabela, destino, token,
                                 [this, &consulta] { return motor_->abrirCursorConsulta(consulta); });
    }


    void WorkerBanco::exportarSqlCsv(quint64 geracaoBanco, const QString& sql,
                                     const QString& destino, const TokenCancelamento& token) {
        executarExportacaoCursor(geracaoBanco, QStringLiteral("query"), destino, token,
                                 [this, &sql] { return motor_->abrirCursorSql(sql); });
    }

    bool WorkerBanco::prepararDestinoExportacao(quint64 geracaoBanco, const QString& destino,
                                                const TokenCancelamento& token) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire)) {
            return false;
        }
        if (token.cancelado()) {
            emit exportacaoConcluida(geracaoBanco, destino, false,
                                     t("error.export_cancelled"));
            return false;
        }
        if (destinoConflitaComOrigem(destino)) {
            emit exportacaoConcluida(
                geracaoBanco, destino, false,
                t("error.save_open"));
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
        emit exportacaoConcluida(geracaoBanco, destino, ok, erro, pagina.linhas.size());
    }

    void WorkerBanco::exportarPaginasXlsx(quint64 geracaoBanco,
                                          const QList<QPair<QString, PaginaDados>>& abas,
                                          const QString& destino, const TokenCancelamento& token) {
        if (QFileInfo(destino).isDir()) { // one CSV per table: all of them or none
            QStringList tabelas;
            QHash<QString, PaginaDados> paginas;
            for (const auto& [tabela, pagina] : abas) {
                tabelas.append(tabela);
                paginas.insert(tabela, pagina);
            }
            exportarConjunto(
                geracaoBanco, tabelas, [&paginas](IMotorBanco&, const QString& tabela) { return cursorDaPagina(paginas.value(tabela)); },
                destino, token);
            return;
        }
        if (!prepararDestinoExportacao(geracaoBanco, destino, token)) {
            return;
        }
        QString erro;
        const bool ok = mdb2sql::exportarPaginasFormato(abas, destino, token, &erro);
        emit exportacaoConcluida(geracaoBanco, destino, ok, erro, abas.size());
    }

    void WorkerBanco::procurarProxima(quint64 geracaoBanco, quint64 geracaoBusca, const QString& busca,
                                      const QStringList& tabelas, int indice, const QList<EntradaCatalogo>& achadas) {
        const auto velha = [this, geracaoBanco, geracaoBusca] {
            return geracaoBanco != geracaoBanco_->load(std::memory_order_acquire) ||
                   geracaoBusca != geracaoBusca_->load(std::memory_order_acquire) || !motor_;
        };
        if (velha()) {
            return;
        }
        if (indice >= tabelas.size()) {
            emit tabelasAchadas(geracaoBanco, geracaoBusca, achadas);
            return;
        }
        ConsultaPagina consulta;
        consulta.tabela = tabelas.at(indice);
        consulta.busca = busca;
        const ResultadoContagem res = motor_->contarEncontradas(consulta);
        if (velha()) {
            return;
        }
        if (!res.ok) {
            emit tabelaNaoLida(geracaoBanco, geracaoBusca, consulta.tabela, res.erro);
        }
        QList<EntradaCatalogo> novas = achadas;
        if (res.ok && res.linhas > 0) {
            EntradaCatalogo achada;
            achada.nome = consulta.tabela;
            achada.linhas = res.linhas;
            novas.append(achada);
        }
        QMetaObject::invokeMethod(
            this, [=, this] { procurarProxima(geracaoBanco, geracaoBusca, busca, tabelas, indice + 1, novas); },
            Qt::QueuedConnection);
    }

    void WorkerBanco::exportarConjunto(
        quint64 geracaoBanco, const QStringList& tabelas,
        const std::function<std::unique_ptr<ICursorDados>(IMotorBanco&, const QString&)>& abrir, const QString& destino,
        const TokenCancelamento& token) {
        if (!motor_) {
            emit exportacaoConcluida(geracaoBanco, destino, false, t("status.empty"));
            return;
        }
        if (!prepararDestinoExportacao(geracaoBanco, destino, token)) {
            return;
        }
        QString erro;
        const bool ok = mdb2sql::exportarConjunto(
            *motor_, tabelas, abrir, destino, token,
            [this, geracaoBanco](int atual, int total, const QString& item) {
                emit progressoExportacao(geracaoBanco, atual, total, item);
            },
            &erro);
        emit exportacaoConcluida(geracaoBanco, destino, ok, erro, tabelas.size());
    }

    void WorkerBanco::exportarEsquemaDoBanco(quint64 geracaoBanco, const QStringList& tabelas, const QString& nome,
                                             const QString& destino, const TokenCancelamento& token) {
        if (!motor_ || !prepararDestinoExportacao(geracaoBanco, destino, token)) {
            return;
        }
        PaginaDados pagina;
        pagina.tabela = nome;
        pagina.colunas = {t("tables.column_table"), t("schema.column"), t("schema.type"), t("schema.nullable")};
        pagina.ehNumerica = {false, false, false, false};
        for (const QString& tabela : tabelas) {
            const auto esquema = motor_->esquemaTabela(tabela);
            if (!esquema) { // a view over a table that is gone: the other ones are written
                emit tabelaNaoLida(geracaoBanco, geracaoBusca_->load(std::memory_order_acquire), tabela, motor_->erro());
                continue;
            }
            for (const ColunaEsquema& c : *esquema) {
                pagina.linhas.append({tabela, c.nome, c.tipo, t(c.naoNulo ? "schema.no" : "schema.yes")});
            }
        }
        exportarPaginaCsv(geracaoBanco, pagina, destino, token);
    }

    void WorkerBanco::exportarBancoArquivo(quint64 geracaoBanco, const QString& destino,
                                           const TokenCancelamento& token) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        QString erro;
        const bool ok = gravarBancoPorExtensao(geracaoBanco, destino, token, &erro);
        emit exportacaoConcluida(geracaoBanco, destino, ok, erro, ultimaAbertura_.entradas.size());
    }

    void WorkerBanco::exportarBancoPastaCsv(quint64 geracaoBanco, const QString& pastaDestino,
                                            const TokenCancelamento& token) {
        if (geracaoBanco != geracaoBanco_->load(std::memory_order_acquire)) {
            return;
        }
        if (token.cancelado()) {
            emit exportacaoConcluida(geracaoBanco, pastaDestino, false,
                                     t("error.export_cancelled"));
            return;
        }
        if (!motor_) {
            emit exportacaoConcluida(geracaoBanco, pastaDestino, false,
                                     t("status.empty"));
            return;
        }
        const auto prog = [this, geracaoBanco](int atual, int total, const QString& item) {
            emit progressoExportacao(geracaoBanco, atual, total, item);
        };
        QString erro;
        const bool ok = mdb2sql::exportarBancoPastaCsv(*motor_, pastaDestino, QLatin1Char(','),
                                                       true, token, prog, &erro);
        emit exportacaoConcluida(geracaoBanco, pastaDestino, ok, erro, ultimaAbertura_.entradas.size());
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
                                  &geracaoTermos_, &geracaoBusca_);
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
        connect(worker_, &WorkerBanco::progressoTermos, this,
                [this](quint64 genBanco, quint64 genTermos, int atual, int total, const QString& tabela) {
                    if (genBanco == geracaoBanco_.load(std::memory_order_acquire) &&
                        genTermos == geracaoTermos_.load(std::memory_order_acquire)) {
                        emit progressoTermos(atual, total, tabela);
                    }
                });
        connect(worker_, &WorkerBanco::temporariosRemovidos, this, &ControladorBanco::temporariosRemovidos);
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
        connect(worker_, &WorkerBanco::achadasLidas, this,
                [this](quint64 genBanco, quint64 genTermos, const PaginaDados& pagina, const QString& erro) {
                    if (genBanco == geracaoBanco_.load(std::memory_order_acquire) &&
                        genTermos == geracaoTermos_.load(std::memory_order_acquire)) {
                        emit achadasLidas(pagina, erro);
                    }
                });
        connect(worker_, &WorkerBanco::tabelasAchadas, this,
                [this](quint64 genBanco, quint64 genBusca, const QList<EntradaCatalogo>& tabelas) {
                    if (genBanco == geracaoBanco_.load(std::memory_order_acquire) &&
                        genBusca == geracaoBusca_.load(std::memory_order_acquire)) {
                        emit tabelasAchadas(tabelas);
                    }
                });
        connect(worker_, &WorkerBanco::tabelaNaoLida, this,
                [this](quint64 genBanco, quint64 genBusca, const QString& tabela, const QString& erro) {
                    if (genBanco == geracaoBanco_.load(std::memory_order_acquire) &&
                        genBusca == geracaoBusca_.load(std::memory_order_acquire)) {
                        emit tabelaNaoLida(tabela, erro);
                    }
                });
        connect(worker_, &WorkerBanco::exportacaoConcluida, this,
                [this](quint64 genBanco, const QString& destino, bool ok, const QString& erro, qint64 quantos) {
                    if (genBanco == geracaoBanco_.load(std::memory_order_acquire)) {
                        emit exportacaoConcluida(destino, ok, erro, quantos);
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
        QMetaObject::invokeMethod(worker_, &WorkerBanco::limparSobras, Qt::QueuedConnection);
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
        while (!thread_.wait(QDeadlineTimer(kEntreInterrupcoes))) {
            if (prazo.hasExpired()) {
                return false;
            }
            worker_->interromperMotor();
        }
        return true;
    }

    quint64 ControladorBanco::abrirBanco(const QString& caminho, const QString& lerDe) {
        cancelarExportacao();
        worker_->interromperMotor(); // whatever is running is of the file that goes away
        const quint64 gen = geracaoBanco_.fetch_add(1, std::memory_order_acq_rel) + 1;
        geracaoPagina_.fetch_add(1, std::memory_order_acq_rel);
        geracaoEsquema_.fetch_add(1, std::memory_order_acq_rel);
        cancelarSql();
        geracaoTermos_.fetch_add(1, std::memory_order_acq_rel);
        QMetaObject::invokeMethod(
            worker_, [w = worker_, gen, caminho, lerDe] { w->abrirBanco(gen, caminho, lerDe); },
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
        worker_->interromperMotor();
        const quint64 gen = geracaoBanco_.fetch_add(1, std::memory_order_acq_rel) + 1;
        geracaoPagina_.fetch_add(1, std::memory_order_acq_rel);
        cancelarSql();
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
        cancelarSql(); // one at a time
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        const quint64 genSql = geracaoSql_.load(std::memory_order_acquire);
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, genSql, sql, limite] {
                w->executarSql(genBanco, genSql, sql, limite);
            },
            Qt::QueuedConnection);
        return genSql;
    }

    void ControladorBanco::procurarEmTodas(const QString& busca, const QStringList& tabelas) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        const quint64 genBusca = geracaoBusca_.fetch_add(1, std::memory_order_acq_rel) + 1;
        QMetaObject::invokeMethod(
            worker_, [w = worker_, genBanco, genBusca, busca, tabelas] { w->procurarProxima(genBanco, genBusca, busca, tabelas, 0, {}); },
            Qt::QueuedConnection);
    }

    void ControladorBanco::cancelarBusca() {
        geracaoBusca_.fetch_add(1, std::memory_order_acq_rel);
    }

    void ControladorBanco::exportarAchadas(const QString& busca, const QStringList& tabelas, const QString& destino) {
        iniciarExportacao([=](WorkerBanco& w, quint64 geracao, const TokenCancelamento& token) {
            const auto abrir = [&busca](IMotorBanco& motor, const QString& tabela) {
                ConsultaPagina consulta;
                consulta.tabela = tabela;
                consulta.busca = busca;
                return motor.abrirCursorConsulta(consulta);
            };
            w.exportarConjunto(geracao, tabelas, abrir, destino, token);
        });
    }

    void ControladorBanco::lerAchadas(const QList<EtapaPesquisaTermos>& etapas, const QString& tabela) {
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco = geracaoBanco_.load(std::memory_order_acquire),
             genTermos = geracaoTermos_.load(std::memory_order_acquire), etapas, tabela] {
                w->lerAchadas(genBanco, genTermos, etapas, tabela);
            },
            Qt::QueuedConnection);
    }

    void ControladorBanco::exportarRelatorioTermos(const QList<EtapaPesquisaTermos>& etapas, const QStringList& tabelas,
                                                   const QHash<QString, PaginaDados>& lidas, const QString& destino) {
        iniciarExportacao([=](WorkerBanco& w, quint64 geracao, const TokenCancelamento& token) {
            const auto abrir = [&etapas, &lidas, &token](IMotorBanco& motor, const QString& tabela) {
                return lidas.contains(tabela) ? cursorDaPagina(lidas.value(tabela)) : abrirCursorTermos(motor, etapas, tabela, token);
            };
            w.exportarConjunto(geracao, tabelas, abrir, destino, token);
        });
    }

    void ControladorBanco::exportarEsquemaDoBanco(const QStringList& tabelas, const QString& nome, const QString& destino) {
        iniciarExportacao([=](WorkerBanco& w, quint64 geracao, const TokenCancelamento& token) {
            w.exportarEsquemaDoBanco(geracao, tabelas, nome, destino, token);
        });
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

    void ControladorBanco::iniciarExportacao(TrabalhoExportacao trabalho, EscolhaInteiro escolha) {
        const quint64 genBanco = geracaoBanco_.load(std::memory_order_acquire);
        tokensExportacao_.removeIf(
            [](const TokenCancelamento& tok) { return tok.cancelado(); });
        const TokenCancelamento token = TokenCancelamento::criar(escolha);
        tokensExportacao_.append(token);
        ultimaExportacao_ = trabalho;
        ultimoToken_ = token;
        QMetaObject::invokeMethod(
            worker_,
            [w = worker_, genBanco, token, trabalho = std::move(trabalho)] {
                w->rodarExportacao([&] { trabalho(*w, genBanco, token); });
            },
            Qt::QueuedConnection);
    }

    QList<InteiroLargo> ControladorBanco::inteirosSemEscolha() const {
        const InteirosLargos* largos = ultimoToken_.inteirosLargos();
        return largos ? largos->colunas : QList<InteiroLargo>{};
    }

    void ControladorBanco::repetirExportacao(EscolhaInteiro escolha) {
        iniciarExportacao(ultimaExportacao_, escolha);
    }

    void ControladorBanco::cancelarPesquisaTermos() {
        geracaoTermos_.fetch_add(1, std::memory_order_acq_rel);
        worker_->interromperPesquisaTermos(); // never the export or the page that may be running
    }


    void ControladorBanco::exportarTabelaCsv(const ConsultaPagina& consulta,
                                             const QString& destino) {
        iniciarExportacao([consulta, destino](WorkerBanco& w, quint64 geracao, const TokenCancelamento& token) {
            w.exportarTabelaCsv(geracao, consulta, destino, token);
        });
    }

    void ControladorBanco::exportarSqlCsv(const QString& sql, const QString& destino) {
        iniciarExportacao([sql, destino](WorkerBanco& w, quint64 geracao, const TokenCancelamento& token) {
            w.exportarSqlCsv(geracao, sql, destino, token);
        });
    }

    void ControladorBanco::exportarPaginaCsv(const PaginaDados& pagina, const QString& destino) {
        iniciarExportacao([pagina, destino](WorkerBanco& w, quint64 geracao, const TokenCancelamento& token) {
            w.exportarPaginaCsv(geracao, pagina, destino, token);
        });
    }

    void ControladorBanco::exportarPaginasXlsx(const QList<QPair<QString, PaginaDados>>& abas,
                                               const QString& destino) {
        iniciarExportacao([abas, destino](WorkerBanco& w, quint64 geracao, const TokenCancelamento& token) {
            w.exportarPaginasXlsx(geracao, abas, destino, token);
        });
    }

    void ControladorBanco::exportarBancoArquivo(const QString& destino) {
        iniciarExportacao([destino](WorkerBanco& w, quint64 geracao, const TokenCancelamento& token) {
            w.exportarBancoArquivo(geracao, destino, token);
        });
    }

    void ControladorBanco::exportarBancoPastaCsv(const QString& pastaDestino) {
        iniciarExportacao([pastaDestino](WorkerBanco& w, quint64 geracao, const TokenCancelamento& token) {
            w.exportarBancoPastaCsv(geracao, pastaDestino, token);
        });
    }

    void ControladorBanco::salvarCopiaSqlite(const QString& destino) {
        iniciarExportacao([destino](WorkerBanco& w, quint64 geracao, const TokenCancelamento& token) {
            w.salvarCopiaSqlite(geracao, destino, token);
        });
    }

    void ControladorBanco::cancelarExportacao() {
        for (TokenCancelamento& tok : tokensExportacao_) {
            tok.cancelar();
        }
        tokensExportacao_.clear();
        worker_->interromperExportacao();
    }

    void ControladorBanco::cancelarSql() {
        pararSql(geracaoSql_.fetch_add(1, std::memory_order_acq_rel));
    }

    bool ControladorBanco::cancelarSqlSeParar() {
        const bool para = worker_->motorInterrompivel();
        if (para) {
            cancelarSql();
        }
        return para;
    }

    void ControladorBanco::pararSql(quint64 geracaoSql) {
        if (worker_->interromperSql(geracaoSql)) { // one that lands between two commands of the engine is lost: again until it ends
            QTimer::singleShot(kEntreInterrupcoes, this, [this, geracaoSql] { pararSql(geracaoSql); });
        }
    }

    quint64 ControladorBanco::geracaoBancoAtual() const {
        return geracaoBanco_.load(std::memory_order_acquire);
    }

    QThread* ControladorBanco::threadWorker() const {
        return const_cast<QThread*>(&thread_);
    }

} // namespace mdb2sql
