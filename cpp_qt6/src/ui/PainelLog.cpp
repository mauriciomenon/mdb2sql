#include "ui/PainelLog.h"

#include "ui/Tema.h"

#include <QApplication>
#include <QClipboard>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTime>
#include <QVBoxLayout>

namespace mdb2sql {

    namespace {
        constexpr int maxBlocosLog = 2000;
    } // namespace

    PainelLog::PainelLog(QWidget* pai) : QWidget(pai) {
        auto* raiz = new QVBoxLayout(this);
        raiz->setContentsMargins(tema::margemLateral, tema::espacoCurto, tema::margemLateral,
                                 tema::espacoCurto);
        raiz->setSpacing(tema::espacoCurto);

        auto* cabecalho = new QHBoxLayout;
        cabecalho->setSpacing(tema::espacoGrupo);
        auto* titulo = new QLabel(QStringLiteral("Log"));
        botaoCopiar_ = new QPushButton(QStringLiteral("Copiar tudo"));
        botaoCopiar_->setObjectName(QStringLiteral("botaoCopiarLog"));
        botaoLimpar_ = new QPushButton(QStringLiteral("Limpar"));
        botaoLimpar_->setObjectName(QStringLiteral("botaoLimparLog"));
        cabecalho->addWidget(titulo);
        cabecalho->addStretch(1);
        cabecalho->addWidget(botaoCopiar_);
        cabecalho->addWidget(botaoLimpar_);

        areaTexto_ = new QPlainTextEdit;
        areaTexto_->setObjectName(QStringLiteral("textoLogSessao"));
        areaTexto_->setAccessibleName(QStringLiteral("Log da sessão"));
        areaTexto_->setReadOnly(true);
        areaTexto_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        areaTexto_->setMaximumBlockCount(maxBlocosLog);
        areaTexto_->setMaximumHeight(tema::alturaPainelLog);

        raiz->addLayout(cabecalho);
        raiz->addWidget(areaTexto_, 1);

        connect(botaoCopiar_, &QPushButton::clicked, this, &PainelLog::copiarTudo);
        connect(botaoLimpar_, &QPushButton::clicked, this, &PainelLog::limpar);
    }

    void PainelLog::registrar(const QString& nivel, const QString& mensagem) {
        const QString hora = QTime::currentTime().toString(QStringLiteral("HH:mm:ss"));
        areaTexto_->appendPlainText(QStringLiteral("[%1] %2: %3").arg(hora, nivel, mensagem));
    }

    void PainelLog::copiarTudo() const {
        QApplication::clipboard()->setText(areaTexto_->toPlainText());
    }

    void PainelLog::limpar() {
        areaTexto_->clear();
    }

} // namespace mdb2sql
