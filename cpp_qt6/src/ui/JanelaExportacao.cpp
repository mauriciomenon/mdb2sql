// Save and export of the main window: the dialogs, the questions and what the status bar says.
#include "dominio/Idioma.h"
#include "ui/JanelaPrincipal.h"

#include "dominio/Formatacao.h"
#include "infra/Exportador.h"
#include "ui/Caixas.h"
#include "ui/PainelLog.h"
#include "ui/PainelPesquisaAvancada.h"

#include <QAction>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>

#include <algorithm>
#include <utility>

namespace mdb2sql {

    namespace {


        QString normalizarDestinoPorFiltro(QString destino, const QString& filtro,
                                           const QString& extPadrao = {}) {
            if (destino.isEmpty()) {
                return destino;
            }
            QString extAlvo;
            if (filtro.startsWith(QLatin1StringView("Excel"), Qt::CaseInsensitive)) {
                extAlvo = QStringLiteral("xlsx");
            } else if (filtro.startsWith(QLatin1StringView("DuckDB"), Qt::CaseInsensitive)) {
                extAlvo = QStringLiteral("duckdb");
            } else if (filtro.startsWith(QLatin1StringView("SQLite"), Qt::CaseInsensitive)) {
                extAlvo = QStringLiteral("sqlite");
            } else if (filtro.startsWith(QLatin1StringView("CSV"), Qt::CaseInsensitive)) {
                extAlvo = QStringLiteral("csv");
            }
            if (extAlvo.isEmpty()) {
                if (!extPadrao.isEmpty() && QFileInfo(destino).suffix().isEmpty()) {
                    return destino + QLatin1Char('.') + extPadrao;
                }
                return destino;
            }
            const QString extAtual = QFileInfo(destino).suffix().toLower();
            const bool ehSqliteValido =
                (extAlvo == QLatin1StringView("sqlite") &&
                 (extAtual == QLatin1StringView("sqlite") || extAtual == QLatin1StringView("db")));
            const bool ehDuckValido =
                (extAlvo == QLatin1StringView("duckdb") &&
                 (extAtual == QLatin1StringView("duckdb") || extAtual == QLatin1StringView("ddb")));
            if (extAtual == extAlvo || ehSqliteValido || ehDuckValido) {
                return destino;
            }
            if (extAtual.isEmpty()) {
                return destino + QLatin1Char('.') + extAlvo;
            }
            static const QStringList kSufixosExport = {
                QStringLiteral("csv"),    QStringLiteral("xlsx"),   QStringLiteral("duckdb"),
                QStringLiteral("ddb"),    QStringLiteral("sqlite"), QStringLiteral("db"),
            };
            if (kSufixosExport.contains(extAtual)) {
                destino.chop(extAtual.size());
                return destino + extAlvo;
            }
            return destino + QLatin1Char('.') + extAlvo;
        }

        QString confirmarDestinoNormalizado(QWidget* pai, const QString& escolhido,
                                            const QString& filtro,
                                            const QString& extPadrao = {}) {
            if (escolhido.isEmpty()) {
                return {};
            }
            const QString final = normalizarDestinoPorFiltro(escolhido, filtro, extPadrao);
            if (!mesmoCaminho(escolhido, final) && QFileInfo::exists(final)) {
                const QString texto = t("save.replace")
                                          .arg(QFileInfo(final).fileName());
                if (perguntar(pai, {.titulo = t("save.replace_title"),
                                    .texto = texto,
                                    .botoes = {t("button.yes"), t("button.no")},
                                    .padrao = 1,
                                    .escape = 1}) != 0) {
                    return {};
                }
            }
            return final;
        }

        QString rotuloFormatoDestino(const QString& destino) {
            const QFileInfo info(destino);
            if (info.isDir()) {
                return t("export.csv_folder");
            }
            const QString ext = info.suffix().toLower();
            if (ext == QLatin1StringView("xlsx")) {
                return QStringLiteral("XLSX");
            }
            if (ext == QLatin1StringView("duckdb") || ext == QLatin1StringView("ddb")) {
                return QStringLiteral("DuckDB");
            }
            if (ext == QLatin1StringView("sqlite") || ext == QLatin1StringView("sqlite3") ||
                ext == QLatin1StringView("db") || ext == QLatin1StringView("s3db")) {
                return QStringLiteral("SQLite");
            }
            return QStringLiteral("CSV");
        }

        // The count of all columns, then the first ones, each with its value and what would be written.
        QString textoInteirosLargos(const QList<InteiroLargo>& largos) {
            constexpr qsizetype kColunasMostradas = 5;
            qint64 quantos = 0;
            QStringList linhas;
            for (const InteiroLargo& largo : largos) {
                quantos += largo.quantos;
                if (linhas.size() < kColunasMostradas) {
                    // No-break spaces: a value and its limit stay on one line.
                    linhas.append(QStringLiteral("%1.%2\n%3\u00A0\u2192\u00A0%4")
                                      .arg(largo.tabela, largo.coluna, largo.valor)
                                      .arg(limiteInt64(largo.valor)));
                }
            }
            if (const qsizetype resto = largos.size() - kColunasMostradas; resto > 0) {
                linhas.append(tq("wide.more", resto));
            }
            return tq("wide.ask", quantos) + QStringLiteral("\n\n") + linhas.join(QLatin1Char('\n'));
        }

    } // namespace

    QString JanelaPrincipal::pedirDestino(const QString& titulo, const QString& nomeSugerido,
                                          const QString& filtros, const QString& extPadrao, const QString& pasta) {
        // The save dialog starts in the folder of the open file, as in the other stacks, and never suggests that file.
        const QDir inicio(pasta.isEmpty() ? QFileInfo(caminhoAtual_).absolutePath() : pasta);
        QString sugestao = inicio.filePath(nomeSugerido);
        if (mesmoCaminho(sugestao, caminhoAtual_)) {
            const QFileInfo info(sugestao);
            sugestao = inicio.filePath(t("save.copy_name").arg(info.completeBaseName()) + QLatin1Char('.') + info.suffix());
        }
        QString filtroEscolhido;
        const QString escolhido =
            QFileDialog::getSaveFileName(this, titulo, sugestao, filtros, &filtroEscolhido);
        const QString destino = confirmarDestinoNormalizado(this, escolhido, filtroEscolhido, extPadrao);
        if (!destino.isEmpty()) {
            guardarPastaDeSalvar(QFileInfo(destino).absolutePath());
        }
        return destino;
    }

    void JanelaPrincipal::iniciarExportacao(const QString& destino, bool salvando) {
        exportacaoEmAndamento_ = true;
        exportacaoCancelada_ = false;
        destinoEmAndamento_ = QFileInfo(destino).fileName();
        salvandoBanco_ = salvando;
        atualizarAcoesExportacao();
        mensagemStatus_->setText(t(salvandoBanco_ ? "save.running" : "export.running").arg(destinoEmAndamento_));
    }

    // Save starts in the folder of the open file; Save as..., in the last one something was saved to.
    bool JanelaPrincipal::salvarBanco(bool naUltimaPasta) {
        if (caminhoAtual_.isEmpty() || trabalhando()) {
            return false;
        }
        const QString destino =
            pedirDestino(t("save.title"),
                         QFileInfo(caminhoAtual_).completeBaseName() + QStringLiteral(".sqlite"),
                         t("save.types"), {}, naUltimaPasta ? ultimaPastaDeSalvar() : QString());
        if (destino.isEmpty()) {
            return false;
        }
        iniciarExportacao(destino, true);
        controlador_.salvarCopiaSqlite(destino);
        return true;
    }

    void JanelaPrincipal::exportarTabelaAtualCsv() {
        if (tabelaAtual_.isEmpty() || trabalhando()) {
            return;
        }
        ConsultaPagina consulta = montarConsultaAtual();
        if (!consulta.busca.trimmed().isEmpty() || !consulta.filtros.isEmpty()) {
            const int resposta = perguntar(
                this, {.titulo = t("export.title"),
                       .texto = tq("export.ask", totalFiltradoAtual_),
                       .botoes = {t("export.whole_table"), tq("export.found_rows", totalFiltradoAtual_), t("button.cancel")},
                       .escape = 2});
            if (resposta == 2) {
                return;
            }
            if (resposta == 0) {
                consulta.busca.clear();
                consulta.filtros.clear();
            }
        }
        const QString destino = pedirDestino(t("export.table"), nomesArquivosCsv({tabelaAtual_}).constFirst(), t("export.types"));
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino);
        controlador_.exportarTabelaCsv(consulta, destino);
    }

    void JanelaPrincipal::exportarSqlAtualCsv() {
        const QString sql = ultimaSqlExecutada_.trimmed();
        if (caminhoAtual_.isEmpty() || sql.isEmpty() || trabalhando()) {
            return;
        }
        const QString destino = pedirDestino(t("export.sql"), QStringLiteral("query.csv"), t("export.types"));
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino);
        controlador_.exportarSqlCsv(sql, destino);
    }

    void JanelaPrincipal::exportarBanco(const QString& formato, const QString& extensao) {
        if (caminhoAtual_.isEmpty() || trabalhando()) {
            return;
        }
        const QString destino = pedirDestino(
            t("export.db_to").arg(formato),
            QFileInfo(caminhoAtual_).completeBaseName() + QLatin1Char('.') + extensao,
            t("export.one_type").arg(formato, extensao), extensao);
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino);
        controlador_.exportarBancoArquivo(destino);
    }

    void JanelaPrincipal::exportarBancoPastaCsvMenu() {
        if (caminhoAtual_.isEmpty() || trabalhando()) {
            return;
        }
        const QString pasta = QFileDialog::getExistingDirectory(
            this, t("export.choose_folder"),
            QFileInfo(caminhoAtual_).absolutePath());
        if (pasta.isEmpty()) {
            return;
        }
        QStringList tabelas;
        for (const EntradaCatalogo& entrada : modeloTabelas_->entradas()) {
            tabelas.append(entrada.nome);
        }
        const QStringList arquivos = nomesArquivosCsv(tabelas);
        const auto existentes =
            std::count_if(arquivos.cbegin(), arquivos.cend(), [&pasta](const QString& nome) {
                return QFileInfo::exists(QDir(pasta).filePath(nome));
            });
        if (existentes > 0 &&
            perguntar(this, {.titulo = t("export.title"),
                             .texto = tq("export.overwrite_many", existentes),
                             .botoes = {t("button.yes"), t("button.no")},
                             .padrao = 1,
                             .escape = 1}) != 0) {
            return;
        }
        guardarPastaDeSalvar(pasta);
        iniciarExportacao(pasta);
        controlador_.exportarBancoPastaCsv(pasta);
    }

    void JanelaPrincipal::exportarTermosTabela(const QString& tabela) {
        const QString destino = pedirDestinoTermos(tabela);
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino);
        controlador_.exportarTermosTabela(painelTermos_->etapasAtivas(), tabela, destino);
    }

    void JanelaPrincipal::exportarTermosCsv(const PaginaDados& pagina) {
        const QString destino =
            pagina.colunas.isEmpty() ? QString() : pedirDestinoTermos(pagina.tabela);
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino);
        controlador_.exportarPaginaCsv(pagina, destino);
    }

    QString JanelaPrincipal::pedirDestinoTermos(const QString& tabela) {
        if (trabalhando()) {
            return {};
        }
        const QString base = tabela.isEmpty() ? QStringLiteral("pesquisa") : tabela;
        return pedirDestino(t("export.terms"), nomesArquivosCsv({base + QStringLiteral("_termos")}).constFirst(),
                            t("export.types"));
    }

    void JanelaPrincipal::exportarTermosMultiplasPaginas(
        const QList<QPair<QString, PaginaDados>>& abas) {
        if (abas.isEmpty() || trabalhando()) {
            return;
        }
        const QString destino =
            pedirDestino(t("export.marked_tables").arg(abas.size()),
                         QFileInfo(caminhoAtual_).completeBaseName() +
                             QStringLiteral("_marcadas.xlsx"),
                         t("export.sheet_types"));
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino);
        controlador_.exportarPaginasXlsx(abas, destino);
    }

    void JanelaPrincipal::aoProgressoExportacao(int /*atual*/, int /*total*/, const QString& item) {
        mensagemStatus_->setText(t(salvandoBanco_ ? "save.running_item" : "export.running_item").arg(destinoEmAndamento_, item));
    }

    bool JanelaPrincipal::regravarComEscolha(const QString& destino) {
        const QList<InteiroLargo> largos = controlador_.inteirosSemEscolha();
        if (largos.isEmpty() || exportacaoCancelada_) {
            return false;
        }
        const int resposta = perguntar(
            this, {.titulo = t("wide.title"),
                   .texto = textoInteirosLargos(largos),
                   .botoes = {t("wide.limit"), t("wide.text"),
                              t("button.cancel")},
                   .escape = 2});
        if (resposta == 2) {
            exportacaoCancelada_ = true;
            return false;
        }
        iniciarExportacao(destino, salvandoBanco_);
        controlador_.repetirExportacao(resposta == 0 ? EscolhaInteiro::MaiorValor
                                                     : EscolhaInteiro::Texto);
        return true;
    }

    void JanelaPrincipal::aoExportacaoConcluida(const QString& destino, bool ok,
                                                const QString& erro) {
        if (!ok && regravarComEscolha(destino)) {
            return;
        }
        concluirExportacao(destino, ok, erro);
    }

    void JanelaPrincipal::aoCopiaSqliteSalva(const QString& destino, bool ok,
                                             const QString& erro) {
        if (!ok && regravarComEscolha(destino)) {
            return;
        }
        conversaoNaoSalva_ = conversaoNaoSalva_ && !ok; // saved in any of the formats
        concluirExportacao(destino, ok, erro);
        if (std::exchange(fecharAposSalvar_, false) && ok) {
            close();
        }
    }

    void JanelaPrincipal::concluirExportacao(const QString& destino, bool ok, const QString& erro) {
        exportacaoEmAndamento_ = false;
        atualizarAcoesExportacao();
        QString texto = t(salvandoBanco_ ? "save.done" : "export.done").arg(rotuloFormatoDestino(destino), destino);
        QString nivel = QStringLiteral("INFO");
        if (!ok && std::exchange(exportacaoCancelada_, false)) {
            texto = t("export.cancelled").arg(destinoEmAndamento_);
            // Canceled in the question about the integers: an error, not the wish of the user (owner, 28/12).
            nivel = controlador_.inteirosSemEscolha().isEmpty() ? QStringLiteral("AVISO")
                                                                : QStringLiteral("ERRO");
        } else if (!ok) {
            texto = t("export.failed").arg(erro);
            nivel = QStringLiteral("ERRO");
        } else if (!erro.isEmpty()) {
            texto += QStringLiteral(" (%1)").arg(erro); // a notice, such as cells cut at Excel's limit
            nivel = QStringLiteral("AVISO");
        }
        mensagemStatus_->setText(texto);
        painelLog_->registrar(nivel, texto);
        if (std::exchange(fecharAposCancelar_, false)) {
            close();
        }
    }

    void JanelaPrincipal::atualizarAcoesExportacao() {
        const bool aberto = !caminhoAtual_.isEmpty();
        const bool livre = !trabalhando();
        const bool pode = aberto && livre;
        acaoAbrir_->setEnabled(livre);
        acaoAbrirDigitado_->setEnabled(livre);
        acaoSalvar_->setEnabled(pode);
        botaoAbrir_->setEnabled(livre);
        caminho_->setEnabled(livre);
        botaoCancelar_->setVisible(!livre);
        acaoReabrir_->setEnabled(pode);
        acaoFechar_->setEnabled(pode);
        botaoExportar_->setEnabled(pode);
        acaoSalvarSqlite_->setEnabled(pode);
        acaoExportarTabelaCsv_->setEnabled(pode && !tabelaAtual_.isEmpty());
        acaoFavoritar_->setEnabled(!tabelaAtual_.isEmpty());
        acaoColunas_->setEnabled(!tabelaAtual_.isEmpty());
        botaoColunas_->setEnabled(!tabelaAtual_.isEmpty());
        acaoExportarSqlCsv_->setEnabled(pode && !ultimaSqlExecutada_.isEmpty());
        acaoExportarBancoXlsx_->setEnabled(pode);
        acaoExportarBancoDuckDb_->setEnabled(pode);
        acaoExportarPastaCsv_->setEnabled(pode);
    }

} // namespace mdb2sql
