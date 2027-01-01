// Save and export of the main window: the dialogs, the questions and what the status bar says.
#include "dominio/Arquivos.h"
#include "dominio/Idioma.h"
#include "ui/JanelaPrincipal.h"

#include "dominio/Formatacao.h"
#include "ui/CaixaAndamento.h"
#include "ui/Caixas.h"
#include "ui/PainelLog.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QRegularExpression>

#include <utility>

namespace mdb2sql {

    namespace {

        QString normalizarDestinoPorFiltro(QString destino, const QString& filtro,
                                           const QString& extPadrao = {}) {
            if (destino.isEmpty()) {
                return destino;
            }
            // The first extension of the chosen type, "Excel (*.xlsx)": the same in every language; none in "All files (*)".
            static const QRegularExpression primeira(QStringLiteral("\\*\\.(\\w+)"));
            const QString extAlvo = primeira.match(filtro).captured(1).toLower();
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
            const QString ext = QFileInfo(destino).suffix().toLower();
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
            return QStringLiteral("SQLite"); // what Save writes with another extension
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

    void JanelaPrincipal::iniciarExportacao(const QString& destino, Gravacao gravacao) {
        exportacaoEmAndamento_ = true;
        exportacaoCancelada_ = false;
        recusouInteiros_ = false;
        destinoEmAndamento_ = QFileInfo(destino).fileName();
        gravacao_ = gravacao;
        atualizarAcoesExportacao();
        const bool salvando = gravacao == Gravacao::Banco;
        const QString texto = t(salvando ? "save.running" : "export.running").arg(destinoEmAndamento_);
        mostrarMensagem(texto, NivelLog::Info);
        andamento_ = new CaixaAndamento(this, t(salvando ? "button.save" : "export.title"), texto, [this] { cancelarTrabalho(); });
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
        iniciarExportacao(destino, Gravacao::Banco);
        controlador_.salvarCopiaSqlite(destino);
        return true;
    }

    void JanelaPrincipal::aoProgressoExportacao(int atual, int total, const QString& item) {
        const QString texto = t(gravacao_ == Gravacao::Banco ? "save.running_item" : "export.running_item").arg(destinoEmAndamento_, item);
        mostrarMensagem(texto, NivelLog::Info);
        if (andamento_) {
            andamento_->avancar(atual, total, texto);
        }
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
            recusouInteiros_ = true;
            return false;
        }
        iniciarExportacao(destino, gravacao_);
        controlador_.repetirExportacao(resposta == 0 ? EscolhaInteiro::MaiorValor
                                                     : EscolhaInteiro::Texto);
        return true;
    }

    void JanelaPrincipal::aoExportacaoConcluida(const QString& destino, bool ok,
                                                const QString& erro, qint64 quantos) {
        encerrarAndamento(andamento_); // before the question about the integers
        if (!ok && regravarComEscolha(destino)) {
            return;
        }
        concluirExportacao(destino, ok, erro, quantos);
    }

    void JanelaPrincipal::aoCopiaSqliteSalva(const QString& destino, bool ok,
                                             const QString& erro) {
        encerrarAndamento(andamento_);
        if (!ok && regravarComEscolha(destino)) {
            return;
        }
        conversaoNaoSalva_ = conversaoNaoSalva_ && !ok; // saved in any of the formats
        if (ok && ehArquivoAccess(caminhoAtual_) && QFileInfo(destino).suffix().compare(QStringLiteral("xlsx"), Qt::CaseInsensitive) != 0) {
            lembrarConversao(caminhoAtual_, versaoAtual_, destino); // the next time it opens without converting
        }
        concluirExportacao(destino, ok, erro, 0);
        if (std::exchange(fecharAposSalvar_, false) && ok) {
            close();
        }
    }

    void JanelaPrincipal::concluirExportacao(const QString& destino, bool ok, const QString& erro, qint64 quantos) {
        exportacaoEmAndamento_ = false;
        atualizarAcoesExportacao();
        const QString onde = QDir::toNativeSeparators(destino);
        QString texto = gravacao_ == Gravacao::Banco ? t("save.done").arg(rotuloFormatoDestino(destino), onde)
                                                     : tn(gravacao_ == Gravacao::Linhas ? "export.done_rows" : "export.done_tables", quantos)
                                                           .arg(formatarNumeroMilhar(quantos), onde);
        NivelLog nivel = NivelLog::Info;
        if (!ok && std::exchange(exportacaoCancelada_, false)) {
            texto = t("export.cancelled").arg(destinoEmAndamento_);
            // Canceled in the question about the integers: an error, not the wish of the user (owner, 28/12).
            nivel = recusouInteiros_ ? NivelLog::Erro : NivelLog::Aviso;
        } else if (!ok) {
            texto = t("export.failed").arg(erro);
            nivel = NivelLog::Erro;
        } else if (!erro.isEmpty()) {
            texto += QStringLiteral(" (%1)").arg(erro); // a notice, such as cells cut at Excel's limit
            nivel = NivelLog::Aviso;
        }
        avisar(texto, nivel);
        if (std::exchange(fecharAposCancelar_, false)) {
            close();
        }
    }

} // namespace mdb2sql
