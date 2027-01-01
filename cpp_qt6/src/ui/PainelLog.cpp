#include "ui/PainelLog.h"

#include "dominio/Idioma.h"
#include "ui/BotaoAngulo.h"
#include "ui/Tema.h"
#include "ui/Textos.h"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTextDocument>
#include <QTime>
#include <QVBoxLayout>

#include <algorithm>

namespace mdb2sql {

    namespace {
        constexpr int maxBlocosLog = 2000;
    } // namespace

    PainelLog::PainelLog(QWidget* pai) : QWidget(pai) {
        auto* raiz = new QVBoxLayout(this);
        raiz->setContentsMargins(tema::margemLateral, tema::espacoCurto, tema::margemLateral, 0);
        raiz->setSpacing(tema::espacoMinimo);

        auto* cabecalho = new QHBoxLayout;
        cabecalho->setSpacing(tema::espacoGrupo);
        auto* seta = new BotaoAngulo("log.hide");
        seta->setObjectName(QStringLiteral("botaoRecolherLog"));
        seta->setChecked(true);
        connect(seta, &QToolButton::clicked, this, [this, seta] {
            seta->setChecked(true);
            emit recolher();
        });
        auto* titulo = comTexto(new QLabel, "log.title");
        titulo->setForegroundRole(QPalette::PlaceholderText);
        botaoCopiar_ = comTexto(new QPushButton, "log.copy_all");
        botaoCopiar_->setObjectName(QStringLiteral("botaoCopiarLog"));
        botaoLimpar_ = comTexto(new QPushButton, "terms.clear");
        botaoLimpar_->setObjectName(QStringLiteral("botaoLimparLog"));
        traduzir(this, [this] { // the two as wide as the longer one
            botaoCopiar_->ensurePolished();
            botaoLimpar_->ensurePolished();
            const int largura = std::max(botaoCopiar_->sizeHint().width(), botaoLimpar_->sizeHint().width());
            botaoCopiar_->setMinimumWidth(largura);
            botaoLimpar_->setMinimumWidth(largura);
        });
        cabecalho->addWidget(seta);
        cabecalho->addWidget(titulo);
        cabecalho->addStretch(1);
        cabecalho->addWidget(botaoCopiar_);
        cabecalho->addWidget(botaoLimpar_);

        areaTexto_ = new QPlainTextEdit;
        areaTexto_->setObjectName(QStringLiteral("textoLogSessao"));
        comNome(areaTexto_, "log.session");
        areaTexto_->setReadOnly(true);
        areaTexto_->document()->setDocumentMargin(0);
        areaTexto_->setLineWrapMode(QPlainTextEdit::NoWrap);
        areaTexto_->setMaximumBlockCount(maxBlocosLog);

        raiz->addLayout(cabecalho);
        raiz->addWidget(areaTexto_, 1);

        connect(botaoCopiar_, &QPushButton::clicked, this, &PainelLog::copiarTudo);
        connect(botaoLimpar_, &QPushButton::clicked, this, &PainelLog::limpar);
    }

    void PainelLog::registrar(NivelLog nivel, const QString& mensagem) {
        areaTexto_->appendPlainText(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")) + QStringLiteral("  ") + mensagem);
        if (nivel != NivelLog::Info && isHidden()) {
            QStringList& mensagens = naoLidos_.at(static_cast<std::size_t>(nivel));
            mensagens.append(mensagem);
            if (mensagens.size() > maxBlocosLog) { // as many as the text keeps
                mensagens.removeFirst();
            }
        }
    }

    void PainelLog::copiarTudo() {
        QApplication::clipboard()->setText(areaTexto_->toPlainText());
        emit copiado();
    }

    void PainelLog::limpar() {
        areaTexto_->clear();
    }

} // namespace mdb2sql
