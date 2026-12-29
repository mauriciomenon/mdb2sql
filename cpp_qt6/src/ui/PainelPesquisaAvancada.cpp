#include "ui/PainelPesquisaAvancada.h"

#include "dominio/Formatacao.h"
#include "ui/DicaTexto.h"
#include "ui/LayoutFluxo.h"
#include "ui/Tema.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QEvent>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequence>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QShortcut>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QTableView>
#include <QToolTip>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>

namespace mdb2sql {

    namespace {

        constexpr int kPapelNomeTabela = Qt::UserRole;

        QString nomeModo(const OpcoesTermos& opcoes) {
            return opcoes.contem ? QStringLiteral("Contém") : QStringLiteral("Exato");
        }

        QString pluralizar(qsizetype n, const QString& singular, const QString& plural) {
            return QStringLiteral("%1 %2").arg(n).arg(n == 1 ? singular : plural);
        }

        struct DecimalNormalizado {
            bool negativo = false;
            QString inteiro;
            QString fracao;
        };

        bool decomporDecimalExato(const QString& texto, DecimalNormalizado& out) {
            const QString s = texto.trimmed();
            if (s.isEmpty()) {
                return false;
            }
            qsizetype i = 0;
            bool neg = false;
            if (s.at(i) == QLatin1Char('-') || s.at(i) == QLatin1Char('+')) {
                neg = (s.at(i) == QLatin1Char('-'));
                ++i;
            }
            if (i >= s.size()) {
                return false;
            }
            QString intPart;
            QString fracPart;
            bool viuPonto = false;
            for (; i < s.size(); ++i) {
                const QChar ch = s.at(i);
                if (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) {
                    (viuPonto ? fracPart : intPart).append(ch);
                } else if (ch == QLatin1Char('.') && !viuPonto) {
                    viuPonto = true;
                } else {
                    return false;
                }
            }
            if (intPart.isEmpty() && fracPart.isEmpty()) {
                return false;
            }
            qsizetype firstNz = 0;
            while (firstNz < intPart.size() && intPart.at(firstNz) == QLatin1Char('0')) {
                ++firstNz;
            }
            intPart = intPart.mid(firstNz);
            while (!fracPart.isEmpty() && fracPart.endsWith(QLatin1Char('0'))) {
                fracPart.chop(1);
            }
            const bool zero = intPart.isEmpty() && fracPart.isEmpty();
            out.negativo = !zero && neg;
            out.inteiro = intPart.isEmpty() ? QStringLiteral("0") : intPart;
            out.fracao = fracPart;
            return true;
        }

        int compararDecimalExato(const DecimalNormalizado& a, const DecimalNormalizado& b) {
            if (a.negativo != b.negativo) {
                return a.negativo ? -1 : 1;
            }
            int mag = 0;
            if (a.inteiro.size() != b.inteiro.size()) {
                mag = (a.inteiro.size() < b.inteiro.size()) ? -1 : 1;
            } else if (a.inteiro != b.inteiro) {
                mag = (a.inteiro < b.inteiro) ? -1 : 1;
            } else if (a.fracao != b.fracao) {
                mag = (a.fracao < b.fracao) ? -1 : 1;
            }
            return a.negativo ? -mag : mag;
        }

        class ProxyOrdenacaoResultado final : public QSortFilterProxyModel {
        public:
            explicit ProxyOrdenacaoResultado(QObject* pai = nullptr) : QSortFilterProxyModel(pai) {}

            void sort(int column, Qt::SortOrder order = Qt::AscendingOrder) override {
                if (const auto* modelo = qobject_cast<const ModeloPaginaTabela*>(sourceModel());
                    modelo && modelo->colunaMarcaHabilitada() && column == 0) {
                    return;
                }
                QSortFilterProxyModel::sort(column, order);
            }

        protected:
            [[nodiscard]] bool lessThan(const QModelIndex& esq,
                                        const QModelIndex& dir) const override {
                const QVariant va = sourceModel()->data(esq, ModeloPaginaTabela::ValorBrutoRole);
                const QVariant vb = sourceModel()->data(dir, ModeloPaginaTabela::ValorBrutoRole);
                const bool aNulo = !va.isValid() || va.isNull();
                const bool bNulo = !vb.isValid() || vb.isNull();
                if (aNulo || bNulo) {
                    // Keep NULL values last in both ascending and descending sort (matches Data tab SQL).
                    return (sortOrder() == Qt::AscendingOrder) ? (!aNulo && bNulo)
                                                               : (aNulo && !bNulo);
                }
                if (const auto* modelo = qobject_cast<const ModeloPaginaTabela*>(sourceModel())) {
                    const int colDados =
                        modelo->colunaMarcaHabilitada() ? (esq.column() - 1) : esq.column();
                    const auto& nums = modelo->pagina().ehNumerica;
                    const bool colNum =
                        colDados >= 0 && colDados < static_cast<int>(nums.size()) &&
                        nums.at(colDados);
                    if (colNum) {
                        DecimalNormalizado da;
                        DecimalNormalizado db;
                        const bool aNum = decomporDecimalExato(va.toString(), da);
                        const bool bNum = decomporDecimalExato(vb.toString(), db);
                        if (aNum != bNum) {
                            return aNum; // Strict weak order: all numeric values before non-numeric text
                        }
                        if (aNum) {
                            return compararDecimalExato(da, db) < 0;
                        }
                    }
                }
                return QSortFilterProxyModel::lessThan(esq, dir);
            }
        };

    } // namespace

    // -------------------------------------------------------------------------
    // BarraEtapasTermos
    // -------------------------------------------------------------------------

    BarraEtapasTermos::BarraEtapasTermos(QWidget* pai) : QWidget(pai) {
        setObjectName(QStringLiteral("barraEtapasTermos"));
        setAccessibleName(QStringLiteral("Etapas da pesquisa"));
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
        hide();
    }

    void BarraEtapasTermos::definirEtapas(const QList<EtapaPesquisaTermos>& etapas) {
        etapas_ = etapas;
        const int maxScroll = std::max(
            0, static_cast<int>(etapas_.size()) * tema::alturaFaixaEtapa - std::max(0, height() - 1));
        rolagemY_ = std::min(rolagemY_, maxScroll);
        if (etapas_.isEmpty()) {
            linhaHover_ = -1;
            linhaFoco_ = -1;
            hoverRemover_ = false;
        } else if (linhaFoco_ >= static_cast<int>(etapas_.size())) {
            linhaFoco_ = static_cast<int>(etapas_.size()) - 1;
        }
        setAccessibleDescription(
            etapas_.isEmpty()
                ? QString()
                : QStringLiteral("%1 etapas ativas; Enter edita, Delete remove")
                      .arg(etapas_.size()));
        update();
    }

    int BarraEtapasTermos::quantidadeEtapas() const {
        return static_cast<int>(etapas_.size());
    }

    int BarraEtapasTermos::alturaDesejada() const {
        if (etapas_.isEmpty()) {
            return 0;
        }
        const int visiveis =
            std::min(static_cast<int>(etapas_.size()), tema::maxFaixasEtapaVisiveis);
        return visiveis * tema::alturaFaixaEtapa + 1;
    }

    QRect BarraEtapasTermos::retanguloRemover(int linha) const {
        const int topo = linha * tema::alturaFaixaEtapa - rolagemY_ +
                         (tema::alturaFaixaEtapa - tema::tamanhoBotaoRemoverEtapa) / 2;
        return QRect(width() - tema::margemInternaFaixaX - tema::tamanhoBotaoRemoverEtapa, topo,
                     tema::tamanhoBotaoRemoverEtapa, tema::tamanhoBotaoRemoverEtapa);
    }

    QPoint BarraEtapasTermos::pontoCorpoEtapa(int linha) const {
        const int y = linha * tema::alturaFaixaEtapa - rolagemY_ + tema::alturaFaixaEtapa / 2;
        return QPoint(tema::margemInternaFaixaX + 12, y);
    }

    QString BarraEtapasTermos::rotuloCurtoEtapa(int indice, const EtapaPesquisaTermos& etapa) {
        const ListaTermosParseada lista = parsearListaTermos(etapa.texto, etapa.opcoes);
        const QStringList cabeca = lista.termosOriginais.mid(0, 2);
        const qsizetype sobra = lista.termosOriginais.size() - cabeca.size();
        const QString sufixo =
            sobra > 0 ? QStringLiteral(" (+%1)").arg(sobra) : QString();
        return QStringLiteral("%1. %2: %3%4")
            .arg(indice + 1)
            .arg(nomeModo(etapa.opcoes), cabeca.join(QStringLiteral(", ")), sufixo);
    }

    QString BarraEtapasTermos::dicaCompletaEtapa(int indice, const EtapaPesquisaTermos& etapa) {
        const ListaTermosParseada lista = parsearListaTermos(etapa.texto, etapa.opcoes);
        return QStringLiteral("Etapa %1 (%2): %3")
            .arg(indice + 1)
            .arg(nomeModo(etapa.opcoes), lista.termosOriginais.join(QStringLiteral(", ")));
    }

    QPair<int, bool> BarraEtapasTermos::localizarAlvo(const QPoint& pos) const {
        if (pos.x() < 0 || pos.x() >= width() || pos.y() < 0 || pos.y() >= height() - 1) {
            return {-1, false};
        }
        const int linha = (pos.y() + rolagemY_) / tema::alturaFaixaEtapa;
        if (linha < 0 || linha >= static_cast<int>(etapas_.size())) {
            return {-1, false};
        }
        return {linha, retanguloRemover(linha).contains(pos)};
    }

    void BarraEtapasTermos::paintEvent(QPaintEvent* /*evento*/) {
        if (etapas_.isEmpty()) {
            return;
        }
        const QPalette pal = palette();
        QPainter painter(this);
        painter.fillRect(rect(), pal.color(QPalette::AlternateBase));
        painter.setClipRect(0, 0, width(), std::max(0, height() - 1));

        const QFontMetrics fm = fontMetrics();
        for (int i = 0; i < static_cast<int>(etapas_.size()); ++i) {
            const int topo = i * tema::alturaFaixaEtapa - rolagemY_;
            if (topo + tema::alturaFaixaEtapa <= 0 || topo >= height() - 1) {
                continue;
            }
            const QRect faixa(0, topo, width(), tema::alturaFaixaEtapa);
            const bool destacada = (i == linhaHover_) || (hasFocus() && i == linhaFoco_);
            if (destacada) {
                QColor realce = pal.color(QPalette::Highlight);
                realce.setAlpha(hasFocus() && i == linhaFoco_ ? 56 : 38);
                painter.fillRect(faixa, realce);
            }
            const QRect rectX = retanguloRemover(i);
            const int disp = std::max(24, rectX.left() - tema::margemInternaFaixaX - 6);
            const QString rotulo =
                fm.elidedText(rotuloCurtoEtapa(i, etapas_.at(i)), Qt::ElideRight, disp);

            painter.setPen(pal.color(destacada ? QPalette::Text : QPalette::PlaceholderText));
            painter.drawText(QRect(tema::margemInternaFaixaX, topo, disp, tema::alturaFaixaEtapa),
                             Qt::AlignLeft | Qt::AlignVCenter, rotulo);

            if (i == linhaHover_ && hoverRemover_) {
                painter.save();
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                QColor fundoX = pal.color(QPalette::Mid);
                fundoX.setAlpha(140);
                painter.setBrush(fundoX);
                painter.drawRoundedRect(rectX, 3.0, 3.0);
                painter.restore();
            }
            painter.setPen(pal.color((i == linhaHover_ && hoverRemover_)
                                         ? QPalette::Text
                                         : QPalette::PlaceholderText));
            painter.drawText(rectX, Qt::AlignCenter, QStringLiteral("\u00D7"));
        }

        painter.setClipping(false);
        painter.fillRect(0, height() - 1, width(), 1, pal.color(QPalette::Mid));
    }

    void BarraEtapasTermos::mouseMoveEvent(QMouseEvent* evento) {
        const auto [linha, emRemover] = localizarAlvo(evento->pos());
        if (linha != linhaHover_ || emRemover != hoverRemover_) {
            linhaHover_ = linha;
            hoverRemover_ = emRemover;
            if (linha >= 0) {
                const QString dica = emRemover
                                         ? QStringLiteral("Remover etapa %1").arg(linha + 1)
                                         : textoDeDica(dicaCompletaEtapa(linha, etapas_.at(linha)));
                setToolTip(dica);
                QToolTip::showText(evento->globalPosition().toPoint(), dica, this);
            } else {
                setToolTip({});
                QToolTip::hideText();
            }
            update();
        }
        QWidget::mouseMoveEvent(evento);
    }

    void BarraEtapasTermos::leaveEvent(QEvent* evento) {
        if (linhaHover_ != -1 || hoverRemover_) {
            linhaHover_ = -1;
            hoverRemover_ = false;
            update();
        }
        QWidget::leaveEvent(evento);
    }

    void BarraEtapasTermos::wheelEvent(QWheelEvent* evento) {
        const int maxScroll = std::max(
            0, static_cast<int>(etapas_.size()) * tema::alturaFaixaEtapa - std::max(0, height() - 1));
        if (maxScroll <= 0) {
            evento->ignore();
            return;
        }
        const int passo = (evento->angleDelta().y() > 0 ? -1 : 1) * tema::alturaFaixaEtapa;
        rolagemY_ = std::clamp(rolagemY_ + passo, 0, maxScroll);
        update();
        evento->accept();
    }

    void BarraEtapasTermos::mousePressEvent(QMouseEvent* evento) {
        if (evento->button() == Qt::LeftButton) {
            const auto [linha, emRemover] = localizarAlvo(evento->pos());
            if (linha >= 0) {
                if (emRemover) {
                    emit removerEtapaSolicitado(linha);
                } else {
                    emit editarEtapaSolicitado(linha);
                }
                evento->accept();
                return;
            }
        }
        QWidget::mousePressEvent(evento);
    }

    void BarraEtapasTermos::garantirLinhaVisivel(int linha) {
        if (linha < 0 || linha >= static_cast<int>(etapas_.size())) {
            return;
        }
        const int topo = linha * tema::alturaFaixaEtapa;
        const int fundo = topo + tema::alturaFaixaEtapa;
        const int areaH = std::max(1, height() - 1);
        if (topo < rolagemY_) {
            rolagemY_ = topo;
        } else if (fundo > rolagemY_ + areaH) {
            rolagemY_ = fundo - areaH;
        }
    }

    void BarraEtapasTermos::keyPressEvent(QKeyEvent* evento) {
        if (etapas_.isEmpty()) {
            QWidget::keyPressEvent(evento);
            return;
        }
        const int n = static_cast<int>(etapas_.size());
        if (linhaFoco_ < 0 || linhaFoco_ >= n) {
            linhaFoco_ = 0;
        }
        switch (evento->key()) {
            case Qt::Key_Up:
                linhaFoco_ = std::max(0, linhaFoco_ - 1);
                garantirLinhaVisivel(linhaFoco_);
                setAccessibleDescription(dicaCompletaEtapa(linhaFoco_, etapas_.at(linhaFoco_)));
                update();
                evento->accept();
                return;
            case Qt::Key_Down:
                linhaFoco_ = std::min(n - 1, linhaFoco_ + 1);
                garantirLinhaVisivel(linhaFoco_);
                setAccessibleDescription(dicaCompletaEtapa(linhaFoco_, etapas_.at(linhaFoco_)));
                update();
                evento->accept();
                return;
            case Qt::Key_Return:
            case Qt::Key_Enter:
            case Qt::Key_Space:
                emit editarEtapaSolicitado(linhaFoco_);
                evento->accept();
                return;
            case Qt::Key_Delete:
            case Qt::Key_Backspace:
                emit removerEtapaSolicitado(linhaFoco_);
                evento->accept();
                return;
            default:
                QWidget::keyPressEvent(evento);
                return;
        }
    }

    void BarraEtapasTermos::focusInEvent(QFocusEvent* evento) {
        if (!etapas_.isEmpty()) {
            if (linhaFoco_ < 0 || linhaFoco_ >= static_cast<int>(etapas_.size())) {
                linhaFoco_ = 0;
            }
            setAccessibleDescription(dicaCompletaEtapa(linhaFoco_, etapas_.at(linhaFoco_)));
        }
        update();
        QWidget::focusInEvent(evento);
    }

    void BarraEtapasTermos::focusOutEvent(QFocusEvent* evento) {
        update();
        QWidget::focusOutEvent(evento);
    }

    // -------------------------------------------------------------------------
    // EditorTermosComEtapas
    // -------------------------------------------------------------------------

    EditorTermosComEtapas::EditorTermosComEtapas(QWidget* pai) : QPlainTextEdit(pai) {
        barra_ = new BarraEtapasTermos(this);
    }

    void EditorTermosComEtapas::definirEtapas(const QList<EtapaPesquisaTermos>& etapas) {
        barra_->definirEtapas(etapas);
        atualizarGeometriaBarra();
    }

    BarraEtapasTermos* EditorTermosComEtapas::barraEtapas() const {
        return barra_;
    }

    void EditorTermosComEtapas::resizeEvent(QResizeEvent* evento) {
        QPlainTextEdit::resizeEvent(evento);
        atualizarGeometriaBarra();
    }

    void EditorTermosComEtapas::keyPressEvent(QKeyEvent* evento) {
        if (evento->key() == Qt::Key_Return || evento->key() == Qt::Key_Enter) {
            const Qt::KeyboardModifiers mods = evento->modifiers();
            if (mods == Qt::NoModifier) {
                emit pesquisaEnterSolicitada();
                evento->accept();
                return;
            }
            if (mods == Qt::ControlModifier || mods == Qt::ShiftModifier) {
                textCursor().insertText(QStringLiteral("\n"));
                evento->accept();
                return;
            }
        }
        QPlainTextEdit::keyPressEvent(evento);
    }

    void EditorTermosComEtapas::atualizarGeometriaBarra() {
        if (atualizandoMargem_) {
            return;
        }
        atualizandoMargem_ = true;
        const int altura = barra_->alturaDesejada();
        setViewportMargins(0, altura, 0, 0);
        if (altura > 0) {
            const QRect cr = contentsRect();
            barra_->setGeometry(cr.left(), cr.top(), cr.width(), altura);
            barra_->show();
            barra_->raise();
        } else {
            barra_->hide();
        }
        atualizandoMargem_ = false;
    }

    // -------------------------------------------------------------------------
    // PainelPesquisaAvancada
    // -------------------------------------------------------------------------

    PainelPesquisaAvancada::PainelPesquisaAvancada(QWidget* pai) : QWidget(pai) {
        auto* raizExterna = new QVBoxLayout(this);
        raizExterna->setContentsMargins(0, 0, 0, 0);
        raizExterna->setSpacing(0);

        auto* areaRolagem = new QScrollArea;
        areaRolagem->setFrameShape(QFrame::NoFrame);
        areaRolagem->setWidgetResizable(true);
        areaRolagem->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* conteudo = new QWidget;
        auto* raiz = new QVBoxLayout(conteudo);
        raiz->setContentsMargins(0, tema::espacoGrupo, 0, 0);
        raiz->setSpacing(tema::espacoCurto);

        // How to compare, above the box; what to do with the terms, below it. Both wrap at narrow widths (e.g. 720 px).
        auto* controles = new LayoutFluxo(tema::espacoGrupo, tema::espacoCurto);
        auto* acoes = new LayoutFluxo(tema::espacoGrupo, tema::espacoCurto);

        quadroSegmentado_ = new QFrame;
        quadroSegmentado_->setObjectName(QStringLiteral("quadroAlvoPesquisa"));
        auto* layoutSeg = new QHBoxLayout(quadroSegmentado_);
        layoutSeg->setContentsMargins(0, 0, 0, 0);
        layoutSeg->setSpacing(0);

        botaoAlvoNova_ = new QPushButton(QStringLiteral("Nova pesquisa"));
        botaoAlvoNova_->setObjectName(QStringLiteral("botaoAlvoNovaPesquisa"));
        botaoAlvoNova_->setFixedHeight(tema::alturaControle);
        botaoAlvoNova_->setCheckable(true);
        botaoAlvoNova_->setChecked(true);

        botaoAlvoResultado_ = new QPushButton(QStringLiteral("No resultado"));
        botaoAlvoResultado_->setObjectName(QStringLiteral("botaoAlvoNoResultado"));
        botaoAlvoResultado_->setFixedHeight(tema::alturaControle);
        botaoAlvoResultado_->setCheckable(true);
        botaoAlvoResultado_->setEnabled(false);

        grupoAlvo_ = new QButtonGroup(this);
        grupoAlvo_->setExclusive(true);
        grupoAlvo_->addButton(botaoAlvoNova_, 0);
        grupoAlvo_->addButton(botaoAlvoResultado_, 1);
        layoutSeg->addWidget(botaoAlvoNova_);
        layoutSeg->addWidget(botaoAlvoResultado_);

        seletorModo_ = new tema::ComboLimpo;
        seletorModo_->setObjectName(QStringLiteral("modoPesquisaAvancada"));
        seletorModo_->setAccessibleName(QStringLiteral("Modo de pesquisa avançada"));
        seletorModo_->setFixedHeight(tema::alturaControle);
        seletorModo_->addItem(QStringLiteral("Exato"), false);
        seletorModo_->addItem(QStringLiteral("Contém"), true);

        seletorEscopo_ = new tema::ComboLimpo;
        seletorEscopo_->setObjectName(QStringLiteral("escopoPesquisaAvancada"));
        seletorEscopo_->setAccessibleName(QStringLiteral("Escopo da pesquisa avançada"));
        seletorEscopo_->setFixedHeight(tema::alturaControle);
        seletorEscopo_->addItem(QStringLiteral("Todas as tabelas"), false);
        seletorEscopo_->addItem(QStringLiteral("Tabela atual"), true);

        checkIgnorarVazias_ = new QCheckBox(QStringLiteral("Ignorar vazias"));
        checkIgnorarVazias_->setObjectName(QStringLiteral("checkIgnorarVazias"));
        checkIgnorarVazias_->setChecked(true);

        checkIgnorarTraco_ = new QCheckBox(QStringLiteral("Ignorar '-'"));
        checkIgnorarTraco_->setObjectName(QStringLiteral("checkIgnorarTraco"));
        checkIgnorarTraco_->setChecked(true);

        botaoLimpar_ = new QPushButton(QStringLiteral("Limpar"));
        botaoLimpar_->setObjectName(QStringLiteral("botaoLimparTermos"));
        botaoLimpar_->setFixedHeight(tema::alturaControle);
        botaoLimpar_->setEnabled(false);

        botaoVoltar_ = new QPushButton(QStringLiteral("Voltar"));
        botaoVoltar_->setObjectName(QStringLiteral("botaoVoltarTermos"));
        botaoVoltar_->setFixedHeight(tema::alturaControle);
        botaoVoltar_->setEnabled(false);

        botaoPesquisar_ = new QPushButton(QStringLiteral("Pesquisar"));
        botaoPesquisar_->setObjectName(QStringLiteral("botaoPesquisarTermos"));
        botaoPesquisar_->setFixedHeight(tema::alturaControle);
        botaoPesquisar_->setEnabled(false);

        for (QPushButton* botao : {botaoLimpar_, botaoVoltar_, botaoPesquisar_}) {
            botao->setMinimumWidth(tema::larguraBotaoComum());
        }
        auto* rotuloTermos = new QLabel(QStringLiteral("Termos para pesquisa"));
        rotuloTermos->setFixedHeight(tema::alturaControle);
        rotuloContagemTermos_ = new QLabel;
        rotuloContagemTermos_->setObjectName(QStringLiteral("contagemTermosAvancada"));
        rotuloContagemTermos_->setFixedHeight(tema::alturaControle);
        rotuloContagemTermos_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        controles->addWidget(rotuloTermos);
        controles->addWidget(seletorModo_);
        controles->addWidget(seletorEscopo_);
        controles->addWidget(checkIgnorarVazias_);
        controles->addWidget(checkIgnorarTraco_);
        acoes->addWidget(rotuloContagemTermos_);
        acoes->addWidget(quadroSegmentado_);
        acoes->addWidget(botaoLimpar_);
        acoes->addWidget(botaoVoltar_);
        acoes->addWidget(botaoPesquisar_);
        raiz->addLayout(controles);

        // 3 vertically stacked resizable boxes (non-collapsible, minimum height 80 px each).
        divisorVertical_ = new QSplitter(Qt::Vertical);
        divisorVertical_->setObjectName(QStringLiteral("divisorVerticalTermos"));
        divisorVertical_->setChildrenCollapsible(false);
        divisorVertical_->setHandleWidth(tema::espacoGrupo);

        // Box 1: Terms box + compact step strips inside its top frame.
        auto* blocoTermos = new QWidget;
        blocoTermos->setMinimumHeight(tema::alturaMinCaixaTermos + tema::alturaControle);
        auto* layoutTermos = new QVBoxLayout(blocoTermos);
        layoutTermos->setContentsMargins(0, 0, 0, tema::espacoCurto);
        layoutTermos->setSpacing(tema::espacoCurto);

        caixaTermos_ = new EditorTermosComEtapas;
        caixaTermos_->setObjectName(QStringLiteral("caixaTermosAvancada"));
        caixaTermos_->setAccessibleName(QStringLiteral("Termos para pesquisa"));
        caixaTermos_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
        caixaTermos_->setPlaceholderText(
            QStringLiteral("Um termo por linha; Ctrl+Enter nova linha"));
        layoutTermos->addWidget(caixaTermos_, 1);
        layoutTermos->addLayout(acoes);
        divisorVertical_->addWidget(blocoTermos);

        // Box 2: Results (summary + mark controls + Copy/Export + draggable List|Grid splitter).
        auto* blocoResultado = new QWidget;
        blocoResultado->setMinimumHeight(tema::alturaMinCaixaTermos);
        auto* layoutResultado = new QVBoxLayout(blocoResultado);
        layoutResultado->setContentsMargins(0, tema::espacoCurto, 0, tema::espacoCurto);
        layoutResultado->setSpacing(tema::espacoCurto);

        auto* barraResultado = new LayoutFluxo(tema::espacoGrupo, tema::espacoCurto);
        resumo_ = new QLabel(QStringLiteral("Nenhuma pesquisa executada."));
        resumo_->setObjectName(QStringLiteral("resumoPesquisaAvancada"));
        resumo_->setTextFormat(Qt::PlainText);
        resumo_->setMinimumWidth(0);
        resumo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

        checkSoMarcadas_ = new QCheckBox(QStringLiteral("Só as marcadas"));
        checkSoMarcadas_->setObjectName(QStringLiteral("checkSoMarcadasTermos"));
        checkSoMarcadas_->setEnabled(false);

        botaoDesmarcarTodas_ = new QPushButton(QStringLiteral("Desmarcar")); // short, as wide as its neighbors
        botaoDesmarcarTodas_->setAccessibleName(QStringLiteral("Desmarcar todas"));
        botaoDesmarcarTodas_->setToolTip(QStringLiteral("Desmarcar todas"));
        botaoDesmarcarTodas_->setObjectName(QStringLiteral("botaoDesmarcarTermos"));
        botaoDesmarcarTodas_->setFixedHeight(tema::alturaControle);
        botaoDesmarcarTodas_->setEnabled(false);

        botaoCopiarDados_ = new QPushButton(QStringLiteral("Copiar Dados"));
        botaoCopiarDados_->setObjectName(QStringLiteral("botaoCopiarTermos"));
        botaoCopiarDados_->setFixedHeight(tema::alturaControle);
        botaoCopiarDados_->setEnabled(false);

        botaoExportarCsv_ = new QPushButton(QStringLiteral("Exportar..."));
        botaoExportarCsv_->setObjectName(QStringLiteral("botaoExportarTermosCsv"));
        botaoExportarCsv_->setFixedHeight(tema::alturaControle);
        botaoExportarCsv_->setEnabled(false);

        for (QPushButton* botao : {botaoDesmarcarTodas_, botaoCopiarDados_, botaoExportarCsv_}) {
            botao->setMinimumWidth(tema::larguraBotaoComum());
        }
        barraResultado->addWidget(resumo_);
        barraResultado->addWidget(checkSoMarcadas_);
        barraResultado->addWidget(botaoDesmarcarTodas_);
        barraResultado->addWidget(botaoCopiarDados_);
        barraResultado->addWidget(botaoExportarCsv_);
        layoutResultado->addLayout(barraResultado);

        divisorResultado_ = new QSplitter(Qt::Horizontal);
        divisorResultado_->setObjectName(QStringLiteral("divisorResultadoTermos"));
        divisorResultado_->setChildrenCollapsible(false);
        divisorResultado_->setMinimumHeight(tema::alturaMinGradeTermos);

        listaTabelasHit_ = new QListWidget;
        listaTabelasHit_->setObjectName(QStringLiteral("listaTabelasTermos"));
        listaTabelasHit_->setAccessibleName(QStringLiteral("Tabelas encontradas"));
        listaTabelasHit_->setMinimumWidth(tema::larguraMinListaTermos);
        listaTabelasHit_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);

        modeloResultado_ = new ModeloPaginaTabela(this);
        modeloResultado_->definirColunaMarcaHabilitada(true);
        proxyResultado_ = new ProxyOrdenacaoResultado(this);
        proxyResultado_->setSourceModel(modeloResultado_);
        proxyResultado_->setSortRole(ModeloPaginaTabela::ValorBrutoRole);

        gradeResultado_ = new QTableView;
        gradeResultado_->setObjectName(QStringLiteral("gradePesquisaAvancada"));
        gradeResultado_->setAccessibleName(QStringLiteral("Resultados da pesquisa avançada"));
        gradeResultado_->setMinimumWidth(tema::larguraMinGradeTermos);
        gradeResultado_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
        gradeResultado_->setModel(proxyResultado_);
        gradeResultado_->setItemDelegate(new DelegadoDicaTexto(gradeResultado_));
        gradeResultado_->setAlternatingRowColors(true);
        gradeResultado_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        gradeResultado_->setSelectionBehavior(QAbstractItemView::SelectRows);
        gradeResultado_->setSelectionMode(QAbstractItemView::SingleSelection);
        gradeResultado_->setSortingEnabled(true);
        gradeResultado_->setWordWrap(false);
        gradeResultado_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        gradeResultado_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        gradeResultado_->verticalHeader()->setDefaultSectionSize(tema::alturaLinhaGrade);
        gradeResultado_->horizontalHeader()->setFixedHeight(tema::alturaCabecalhoGrade);
        gradeResultado_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        gradeResultado_->horizontalHeader()->setHighlightSections(false);
        gradeResultado_->horizontalHeader()->setMaximumSectionSize(tema::larguraMaxColuna);
        gradeResultado_->horizontalHeader()->setStretchLastSection(false);

        divisorResultado_->addWidget(listaTabelasHit_);
        divisorResultado_->addWidget(gradeResultado_);
        divisorResultado_->setStretchFactor(0, 1);
        divisorResultado_->setStretchFactor(1, 4);
        divisorResultado_->setSizes({tema::larguraListaTermos, tema::larguraGradeTermos});
        layoutResultado->addWidget(divisorResultado_, 1);
        divisorVertical_->addWidget(blocoResultado);

        // Box 3: Not found terms across all active steps in order.
        auto* blocoNaoEncontrados = new QWidget;
        blocoNaoEncontrados->setMinimumHeight(tema::alturaMinCaixaTermos + tema::alturaControle);
        auto* layoutNaoEnc = new QVBoxLayout(blocoNaoEncontrados);
        layoutNaoEnc->setContentsMargins(0, tema::espacoCurto, 0, 0);
        layoutNaoEnc->setSpacing(tema::espacoCurto);

        rotuloTituloNaoEncontrados_ = new QLabel(QStringLiteral("Não encontrados (0)"));
        rotuloTituloNaoEncontrados_->setObjectName(QStringLiteral("tituloNaoEncontrados"));
        caixaNaoEncontrados_ = new QPlainTextEdit;
        caixaNaoEncontrados_->setObjectName(QStringLiteral("caixaNaoEncontrados"));
        caixaNaoEncontrados_->setAccessibleName(QStringLiteral("Termos não encontrados"));
        caixaNaoEncontrados_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
        caixaNaoEncontrados_->setReadOnly(true);
        botaoCopiarNaoEncontrados_ = new QPushButton(QStringLiteral("Copiar"));
        botaoCopiarNaoEncontrados_->setObjectName(QStringLiteral("botaoCopiarNaoEncontrados"));
        botaoCopiarNaoEncontrados_->setAccessibleName(QStringLiteral("Copiar os termos não encontrados"));
        botaoCopiarNaoEncontrados_->setFixedHeight(tema::alturaControle);
        botaoCopiarNaoEncontrados_->setMinimumWidth(tema::larguraBotaoComum());
        botaoCopiarNaoEncontrados_->setEnabled(false);
        connect(botaoCopiarNaoEncontrados_, &QPushButton::clicked, this,
                [this] { QApplication::clipboard()->setText(caixaNaoEncontrados_->toPlainText()); });
        connect(caixaNaoEncontrados_, &QPlainTextEdit::textChanged, this, [this] {
            botaoCopiarNaoEncontrados_->setEnabled(!caixaNaoEncontrados_->toPlainText().isEmpty());
        });
        layoutNaoEnc->addWidget(rotuloTituloNaoEncontrados_);
        layoutNaoEnc->addWidget(caixaNaoEncontrados_, 1);
        layoutNaoEnc->addWidget(botaoCopiarNaoEncontrados_, 0, Qt::AlignRight);
        divisorVertical_->addWidget(blocoNaoEncontrados);

        divisorVertical_->setStretchFactor(0, 1);
        divisorVertical_->setStretchFactor(1, 2);
        divisorVertical_->setStretchFactor(2, 1);
        divisorVertical_->setSizes({tema::alturaInicialCaixaTermos,
                                    tema::alturaInicialResultadoTermos,
                                    tema::alturaInicialNaoEncontrados});
        raiz->addWidget(divisorVertical_, 1);
        areaRolagem->setWidget(conteudo);
        raizExterna->addWidget(areaRolagem, 1);

        // Shortcuts & signal wiring.
        auto* atalhoEspaco =
            new QShortcut(QKeySequence(Qt::Key_Space), gradeResultado_, nullptr, nullptr,
                          Qt::WidgetWithChildrenShortcut);
        connect(atalhoEspaco, &QShortcut::activated, this,
                &PainelPesquisaAvancada::alternarMarcaLinhaAtual);

        connect(grupoAlvo_, &QButtonGroup::idClicked, this,
                [this](int id) { aoAlvoAlterado(id == 1); });
        connect(caixaTermos_, &QPlainTextEdit::textChanged, this, [this] {
            atualizarContagemTermos();
            atualizarEstadoBotoes();
        });
        connect(checkIgnorarVazias_, &QCheckBox::toggled, this, [this] {
            atualizarContagemTermos();
            atualizarEstadoBotoes();
        });
        connect(checkIgnorarTraco_, &QCheckBox::toggled, this, [this] {
            atualizarContagemTermos();
            atualizarEstadoBotoes();
        });
        connect(caixaTermos_->barraEtapas(), &BarraEtapasTermos::editarEtapaSolicitado, this,
                &PainelPesquisaAvancada::editarEtapa);
        connect(caixaTermos_->barraEtapas(), &BarraEtapasTermos::removerEtapaSolicitado, this,
                &PainelPesquisaAvancada::removerEtapa);
        connect(caixaTermos_, &EditorTermosComEtapas::pesquisaEnterSolicitada, this,
                &PainelPesquisaAvancada::executarPesquisa);
        connect(gradeResultado_->horizontalHeader(), &QHeaderView::sectionClicked, this,
                [this](int secao) {
                    if (secao == 0 && modeloResultado_->colunaMarcaHabilitada()) {
                        const int colOrd = proxyResultado_->sortColumn();
                        if (colOrd > 0) {
                            gradeResultado_->horizontalHeader()->setSortIndicator(
                                colOrd, proxyResultado_->sortOrder());
                        } else {
                            gradeResultado_->horizontalHeader()->setSortIndicator(
                                -1, Qt::AscendingOrder);
                        }
                    }
                });

        connect(botaoLimpar_, &QPushButton::clicked, this, [this] {
            limpar();
            caixaTermos_->clear();
        });
        connect(botaoVoltar_, &QPushButton::clicked, this, &PainelPesquisaAvancada::voltarEtapa);
        connect(botaoPesquisar_, &QPushButton::clicked, this,
                &PainelPesquisaAvancada::iniciarPesquisa);

        connect(listaTabelasHit_, &QListWidget::currentRowChanged, this,
                &PainelPesquisaAvancada::aoTabelaResultadoSelecionada);
        connect(modeloResultado_, &ModeloPaginaTabela::marcasAlteradas, this,
                &PainelPesquisaAvancada::aoMarcasModeloAlteradas);
        connect(checkSoMarcadas_, &QCheckBox::toggled, this, [this] {
            const auto* atual = tabelaResultadoAtual();
            reconstruirListaTabelas(atual ? atual->tabela : QString());
        });
        connect(botaoDesmarcarTodas_, &QPushButton::clicked, this,
                &PainelPesquisaAvancada::desmarcarTodas);
        connect(botaoCopiarDados_, &QPushButton::clicked, this,
                &PainelPesquisaAvancada::copiarDadosResultado);
        connect(botaoExportarCsv_, &QPushButton::clicked, this,
                &PainelPesquisaAvancada::solicitarExportacaoCsv);

        atualizarEstiloSegmentado();
        atualizarContagemTermos();
        atualizarEstadoBotoes();
    }

    bool PainelPesquisaAvancada::event(QEvent* evento) {
        if (evento->type() == QEvent::PaletteChange ||
            evento->type() == QEvent::ApplicationPaletteChange) {
            atualizarEstiloSegmentado();
        }
        return QWidget::event(evento);
    }

    void PainelPesquisaAvancada::atualizarEstiloSegmentado() {
        const QPalette pal = palette();
        const QString borda = pal.color(QPalette::Mid).name();
        const QString fundo = pal.color(QPalette::Button).name();
        const QString texto = pal.color(QPalette::ButtonText).name();
        const QString ativo = pal.color(QPalette::Highlight).name();
        const QString textoAtivo = pal.color(QPalette::HighlightedText).name();
        const QString desab = pal.color(QPalette::Disabled, QPalette::ButtonText).name();
        quadroSegmentado_->setStyleSheet(
            QStringLiteral("QPushButton {"
                           "  border: 1px solid %1; border-radius: 0; background: %2; color: %3; padding: 4px 10px;"
                           "}"
                           "QPushButton#botaoAlvoNovaPesquisa {"
                           "  border-top-left-radius: 4px; border-bottom-left-radius: 4px;"
                           "}"
                           "QPushButton#botaoAlvoNoResultado {"
                           "  border-left: none; border-top-right-radius: 4px;"
                           "  border-bottom-right-radius: 4px;"
                           "}"
                           "QPushButton:checked { background: %4; color: %5; }"
                           "QPushButton:disabled { color: %6; }")
                .arg(borda, fundo, texto, ativo, textoAtivo, desab));
    }

    OpcoesTermos PainelPesquisaAvancada::lerOpcoesAtuais() const {
        OpcoesTermos op;
        op.contem = seletorModo_->currentData().toBool();
        op.ignorarVazias = checkIgnorarVazias_->isChecked();
        op.ignorarTraco = checkIgnorarTraco_->isChecked();
        return op;
    }

    void PainelPesquisaAvancada::aplicarOpcoesNosControles(const OpcoesTermos& op) {
        seletorModo_->setCurrentIndex(op.contem ? 1 : 0);
        checkIgnorarVazias_->setChecked(op.ignorarVazias);
        checkIgnorarTraco_->setChecked(op.ignorarTraco);
    }

    void PainelPesquisaAvancada::definirAlvoNoResultado(bool noResultado) {
        if (noResultado) {
            botaoAlvoResultado_->setChecked(true);
        } else {
            botaoAlvoNova_->setChecked(true);
        }
    }

    void PainelPesquisaAvancada::aoAlvoAlterado(bool noResultado) {
        if (noResultado) {
            if (etapasAtivas_.isEmpty()) {
                definirAlvoNoResultado(false);
                return;
            }
            if (etapasAtivas_.size() == 1 &&
                caixaTermos_->toPlainText() == textoSincronizadoEtapa1_) {
                caixaTermos_->clear();
            }
        } else if (etapasAtivas_.size() == 1 && caixaTermos_->toPlainText().isEmpty()) {
            caixaTermos_->setPlainText(textoSincronizadoEtapa1_);
        }
        sincronizarBarraEtapas();
        caixaTermos_->setFocus();
    }

    void PainelPesquisaAvancada::sincronizarBarraEtapas() {
        const bool noResultado = botaoAlvoResultado_->isChecked();
        const QList<EtapaPesquisaTermos> visiveis =
            (noResultado || etapasAtivas_.size() > 1) ? etapasAtivas_ : QList<EtapaPesquisaTermos>{};
        caixaTermos_->definirEtapas(visiveis);
        atualizarContagemTermos();
        atualizarEstadoBotoes();
    }

    void PainelPesquisaAvancada::atualizarContagemTermos() {
        const ListaTermosParseada lista =
            parsearListaTermos(caixaTermos_->toPlainText(), lerOpcoesAtuais());
        const QString rotuloTermos =
            pluralizar(lista.termosOriginais.size(), QStringLiteral("termo"),
                       QStringLiteral("termos"));
        if (lista.repetidos > 0) {
            const QString rotuloRep =
                pluralizar(lista.repetidos, QStringLiteral("repetido"),
                           QStringLiteral("repetidos"));
            rotuloContagemTermos_->setText(
                QStringLiteral("%1 (%2)").arg(rotuloTermos, rotuloRep));
        } else {
            rotuloContagemTermos_->setText(rotuloTermos);
        }
    }

    void PainelPesquisaAvancada::atualizarEstadoBotoes() {
        const ListaTermosParseada lista =
            parsearListaTermos(caixaTermos_->toPlainText(), lerOpcoesAtuais());
        const bool temEtapas = !etapasAtivas_.isEmpty();
        const bool temMarcas = temLinhasMarcadas();

        botaoAlvoResultado_->setEnabled(bancoAberto_ && temEtapas);
        if (!temEtapas && botaoAlvoResultado_->isChecked()) {
            definirAlvoNoResultado(false);
        }
        const bool podePesquisar = bancoAberto_ && !lista.termosOriginais.isEmpty();
        botaoPesquisar_->setEnabled(podePesquisar);
        emit disponibilidadePesquisaAlterada(podePesquisar);
        botaoVoltar_->setEnabled(bancoAberto_ && temEtapas);
        botaoLimpar_->setEnabled(!caixaTermos_->toPlainText().isEmpty() || temEtapas || temMarcas);

        checkSoMarcadas_->setEnabled(temMarcas || checkSoMarcadas_->isChecked());
        if (!temMarcas && checkSoMarcadas_->isChecked()) {
            checkSoMarcadas_->setChecked(false);
        }
        botaoDesmarcarTodas_->setEnabled(temMarcas);

        const bool temPaginaVisivel = !modeloResultado_->pagina().colunas.isEmpty() &&
                                      !modeloResultado_->pagina().linhas.isEmpty();
        botaoCopiarDados_->setEnabled(temPaginaVisivel);
        botaoExportarCsv_->setEnabled(temPaginaVisivel || temMarcas);
    }

    void PainelPesquisaAvancada::definirBancoAberto(bool aberto) {
        bancoAberto_ = aberto;
        if (!aberto) {
            limpar();
        }
        atualizarEstadoBotoes();
    }

    void PainelPesquisaAvancada::definirTabelaAtual(const QString& tabela) {
        tabelaAtual_ = tabela;
    }

    bool PainelPesquisaAvancada::podeExecutarPesquisa() const {
        return botaoPesquisar_ && botaoPesquisar_->isEnabled();
    }

    void PainelPesquisaAvancada::executarPesquisa() {
        if (podeExecutarPesquisa()) {
            iniciarPesquisa();
        }
    }

    bool PainelPesquisaAvancada::obterSelecaoResultado(const ModeloPaginaTabela** modelo,
                                                       QModelIndex* indiceFonte) const {
        if (!gradeResultado_ || !modeloResultado_) {
            return false;
        }
        QModelIndex idx = gradeResultado_->currentIndex();
        if (!idx.isValid()) {
            return false;
        }
        if (proxyResultado_) {
            idx = proxyResultado_->mapToSource(idx);
        }
        if (!idx.isValid()) {
            return false;
        }
        if (modelo) {
            *modelo = modeloResultado_;
        }
        if (indiceFonte) {
            *indiceFonte = idx;
        }
        return true;
    }

    void PainelPesquisaAvancada::limpar() {
        emit pesquisaCancelada();
        if (caixaTermos_->toPlainText().isEmpty() && !etapasAtivas_.isEmpty()) {
            // F5 or another file: the pasted list became a step and would be lost with it.
            caixaTermos_->setPlainText(etapasAtivas_.first().texto);
        }
        etapasAtivas_.clear();
        historico_.clear();
        textoSincronizadoEtapa1_.clear();
        tabelaRestritaAtiva_.clear();
        ultimoResultado_ = ResultadoPesquisaTermos{};
        ultimaDuracaoMs_ = 0;
        marcasPorTabela_.clear();
        if (checkSoMarcadas_->isChecked()) {
            checkSoMarcadas_->blockSignals(true);
            checkSoMarcadas_->setChecked(false);
            checkSoMarcadas_->blockSignals(false);
        }
        definirAlvoNoResultado(false);
        caixaTermos_->definirEtapas({});
        listaTabelasHit_->clear();
        modeloResultado_->definirMarcas({});
        modeloResultado_->limpar();
        resumo_->setText(QStringLiteral("Nenhuma pesquisa executada."));
        rotuloTituloNaoEncontrados_->setText(QStringLiteral("Não encontrados (0)"));
        caixaNaoEncontrados_->clear();
        atualizarEstadoBotoes();
    }

    void PainelPesquisaAvancada::dispararEtapas(const QList<EtapaPesquisaTermos>& etapas,
                                                const QString& restrita) {
        resumo_->setText(QStringLiteral("Pesquisando..."));
        emit etapasPesquisaSolicitada(etapas, restrita);
    }

    void PainelPesquisaAvancada::iniciarPesquisa() {
        const OpcoesTermos op = lerOpcoesAtuais();
        const QString texto = caixaTermos_->toPlainText();
        const ListaTermosParseada lista = parsearListaTermos(texto, op);
        if (lista.termosOriginais.isEmpty()) {
            return;
        }

        const bool noResultado = botaoAlvoResultado_->isChecked() && !etapasAtivas_.isEmpty();
        QString restrita = tabelaRestritaAtiva_;
        if (!noResultado) {
            const bool apenasAtual = seletorEscopo_->currentData().toBool();
            if (apenasAtual && tabelaAtual_.isEmpty()) {
                resumo_->setText(
                    QStringLiteral("Selecione uma tabela antes de pesquisar na tabela atual."));
                return;
            }
            restrita = apenasAtual ? tabelaAtual_ : QString();
            historico_.clear();
            marcasPorTabela_.clear();
            if (checkSoMarcadas_->isChecked()) {
                checkSoMarcadas_->blockSignals(true);
                checkSoMarcadas_->setChecked(false);
                checkSoMarcadas_->blockSignals(false);
            }
        } else {
            historico_.append({etapasAtivas_, tabelaRestritaAtiva_, ultimoResultado_,
                               ultimaDuracaoMs_});
        }

        QList<EtapaPesquisaTermos> novasEtapas = noResultado ? etapasAtivas_ : QList<EtapaPesquisaTermos>{};
        novasEtapas.append({texto, op});
        etapasAtivas_ = novasEtapas;
        tabelaRestritaAtiva_ = restrita;
        if (etapasAtivas_.size() == 1) {
            textoSincronizadoEtapa1_ = texto;
        }
        if (noResultado) {
            caixaTermos_->clear();
        }
        sincronizarBarraEtapas();
        dispararEtapas(etapasAtivas_, tabelaRestritaAtiva_);
    }

    void PainelPesquisaAvancada::voltarEtapa() {
        if (etapasAtivas_.isEmpty()) {
            return;
        }
        const EtapaPesquisaTermos removida = etapasAtivas_.takeLast();
        aplicarOpcoesNosControles(removida.opcoes);
        caixaTermos_->setPlainText(removida.texto);

        if (etapasAtivas_.isEmpty()) {
            historico_.clear();
            limpar();
            caixaTermos_->setPlainText(removida.texto);
            aplicarOpcoesNosControles(removida.opcoes);
            atualizarEstadoBotoes();
            return;
        }

        definirAlvoNoResultado(true);
        if (!historico_.isEmpty()) {
            emit pesquisaCancelada();
            const SnapshotEtapa anterior = historico_.takeLast();
            etapasAtivas_ = anterior.etapas;
            tabelaRestritaAtiva_ = anterior.tabelaRestrita;
            sincronizarBarraEtapas();
            aplicarResultado(anterior.resultado, anterior.duracaoMs);
            return;
        }
        sincronizarBarraEtapas();
        dispararEtapas(etapasAtivas_, tabelaRestritaAtiva_);
    }

    void PainelPesquisaAvancada::editarEtapa(int indice) {
        if (indice < 0 || indice >= static_cast<int>(etapasAtivas_.size())) {
            return;
        }
        const EtapaPesquisaTermos alvo = etapasAtivas_.at(indice);
        etapasAtivas_.removeAt(indice); // the steps after it stay: their pasted lists live only here
        historico_.clear();

        aplicarOpcoesNosControles(alvo.opcoes);
        caixaTermos_->setPlainText(alvo.texto);

        if (etapasAtivas_.isEmpty()) {
            emit pesquisaCancelada();
            definirAlvoNoResultado(false);
            textoSincronizadoEtapa1_.clear();
            ultimoResultado_ = ResultadoPesquisaTermos{};
            listaTabelasHit_->clear();
            modeloResultado_->limpar();
            resumo_->setText(QStringLiteral("Edite os termos da etapa 1 e clique em Pesquisar."));
            rotuloTituloNaoEncontrados_->setText(QStringLiteral("Não encontrados (0)"));
            caixaNaoEncontrados_->clear();
            sincronizarBarraEtapas();
            caixaTermos_->setFocus();
            return;
        }

        definirAlvoNoResultado(true);
        sincronizarBarraEtapas();
        dispararEtapas(etapasAtivas_, tabelaRestritaAtiva_);
        caixaTermos_->setFocus();
    }

    void PainelPesquisaAvancada::removerEtapa(int indice) {
        if (indice < 0 || indice >= static_cast<int>(etapasAtivas_.size())) {
            return;
        }
        etapasAtivas_.removeAt(indice);
        historico_.clear();
        if (etapasAtivas_.isEmpty()) {
            limpar();
            return;
        }
        if (etapasAtivas_.size() == 1) {
            textoSincronizadoEtapa1_ = etapasAtivas_.first().texto;
            if (!botaoAlvoResultado_->isChecked() && caixaTermos_->toPlainText().isEmpty()) {
                caixaTermos_->setPlainText(textoSincronizadoEtapa1_);
            }
        }
        sincronizarBarraEtapas();
        dispararEtapas(etapasAtivas_, tabelaRestritaAtiva_);
    }

    void PainelPesquisaAvancada::aplicarResultado(const ResultadoPesquisaTermos& resultado,
                                                  qint64 duracaoMs) {
        const auto* antes = tabelaResultadoAtual();
        const QString tabelaAnterior = antes ? antes->tabela : QString();

        ultimoResultado_ = resultado;
        ultimaDuracaoMs_ = duracaoMs;
        if (!resultado.etapas.isEmpty()) {
            etapasAtivas_ = resultado.etapas;
            if (etapasAtivas_.size() == 1 && textoSincronizadoEtapa1_.isEmpty()) {
                textoSincronizadoEtapa1_ = etapasAtivas_.first().texto;
            }
        }

        // Prune marks to rows that still survive in the active search result.
        QHash<QString, QSet<qint64>> sobreviventes;
        for (const ResultadoTabelaTermos& hit : resultado.tabelas) {
            const auto it = marcasPorTabela_.constFind(hit.tabela);
            if (it != marcasPorTabela_.cend()) {
                QSet<qint64> intersecao = it.value();
                intersecao.intersect(hit.chavesEncontradas);
                if (!intersecao.isEmpty()) {
                    sobreviventes.insert(hit.tabela, std::move(intersecao));
                }
            }
        }
        marcasPorTabela_ = std::move(sobreviventes);
        if (marcasPorTabela_.isEmpty() && checkSoMarcadas_->isChecked()) {
            checkSoMarcadas_->blockSignals(true);
            checkSoMarcadas_->setChecked(false);
            checkSoMarcadas_->blockSignals(false);
        }

        const qsizetype buscados = resultado.termosBuscados.size();
        const qsizetype achados = buscados - resultado.naoEncontrados.size();
        const QString sufixoEtapas =
            etapasAtivas_.size() > 1
                ? QStringLiteral(" [%1 etapas]").arg(etapasAtivas_.size())
                : QString();
        const QString rotuloTabelas =
            pluralizar(resultado.tabelas.size(), QStringLiteral("tabela"),
                       QStringLiteral("tabelas"));
        const bool cortado =
            std::any_of(resultado.tabelas.cbegin(), resultado.tabelas.cend(),
                        [](const ResultadoTabelaTermos& hit) { return hit.truncado; });
        const QString aviso =
            cortado ? QStringLiteral(" - na tela e no Copiar, até %1 linhas por tabela; Exportar grava "
                                     "todas")
                          .arg(formatarNumeroMilhar(kLimiteLinhasTermosPadrao))
                    : QString();
        resumo_->setText(
            QStringLiteral("Encontrados (%1 de %2) em %3%4 (%5 ms)")
                .arg(achados)
                .arg(pluralizar(buscados, QStringLiteral("termo"), QStringLiteral("termos")),
                     rotuloTabelas, sufixoEtapas, formatarNumeroMilhar(duracaoMs)) +
            aviso);

        if (!resultado.naoEncontrados.isEmpty()) {
            rotuloTituloNaoEncontrados_->setText(
                QStringLiteral("Não encontrados (%1)").arg(resultado.naoEncontrados.size()));
            caixaNaoEncontrados_->setPlainText(
                resultado.naoEncontrados.join(QChar(0x0A)));
        } else {
            rotuloTituloNaoEncontrados_->setText(QStringLiteral("Não encontrados (0)"));
            caixaNaoEncontrados_->clear();
        }

        sincronizarBarraEtapas();
        reconstruirListaTabelas(tabelaAnterior);
        atualizarEstadoBotoes();
    }

    void PainelPesquisaAvancada::reconstruirListaTabelas(const QString& preservarTabela) {
        listaTabelasHit_->blockSignals(true);
        listaTabelasHit_->clear();

        const bool soMarcadas = checkSoMarcadas_->isChecked();
        int indiceSelecionar = -1;
        for (const ResultadoTabelaTermos& hit : ultimoResultado_.tabelas) {
            const QSet<qint64> marcasTab = marcasPorTabela_.value(hit.tabela);
            if (soMarcadas && marcasTab.isEmpty()) {
                continue;
            }
            const qint64 qtd = soMarcadas ? marcasTab.size() : hit.linhasEncontradas;
            auto* item = new QListWidgetItem(
                QStringLiteral("%1 (%2)").arg(hit.tabela, formatarNumeroMilhar(qtd)));
            item->setData(kPapelNomeTabela, hit.tabela);
            listaTabelasHit_->addItem(item);
            if (hit.tabela == preservarTabela) {
                indiceSelecionar = listaTabelasHit_->count() - 1;
            }
        }
        if (indiceSelecionar < 0 && listaTabelasHit_->count() > 0) {
            indiceSelecionar = 0;
        }
        listaTabelasHit_->setCurrentRow(indiceSelecionar);
        listaTabelasHit_->blockSignals(false);
        aoTabelaResultadoSelecionada(indiceSelecionar);
    }

    const ResultadoTabelaTermos* PainelPesquisaAvancada::tabelaResultadoAtual() const {
        const QListWidgetItem* item = listaTabelasHit_->currentItem();
        if (!item) {
            return nullptr;
        }
        const QString nome = item->data(kPapelNomeTabela).toString();
        for (const ResultadoTabelaTermos& hit : ultimoResultado_.tabelas) {
            if (hit.tabela == nome) {
                return &hit;
            }
        }
        return nullptr;
    }

    void PainelPesquisaAvancada::aoTabelaResultadoSelecionada(int linha) {
        if (linha < 0) {
            modeloResultado_->definirMarcas({});
            modeloResultado_->limpar();
            atualizarEstadoBotoes();
            return;
        }
        const ResultadoTabelaTermos* hit = tabelaResultadoAtual();
        if (!hit) {
            modeloResultado_->definirMarcas({});
            modeloResultado_->limpar();
            atualizarEstadoBotoes();
            return;
        }
        const QSet<qint64> marcasTab = marcasPorTabela_.value(hit->tabela);
        const PaginaDados pagExibida =
            checkSoMarcadas_->isChecked() ? filtrarPaginaMarcada(hit->pagina, marcasTab)
                                          : hit->pagina;
        proxyResultado_->sort(-1);
        gradeResultado_->horizontalHeader()->setSortIndicatorShown(false);
        modeloResultado_->definirMarcas(marcasTab);
        modeloResultado_->definirPagina(pagExibida);

        if (modeloResultado_->columnCount() > 0) {
            gradeResultado_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
            gradeResultado_->setColumnWidth(0, tema::larguraColunaMarca);
            for (int c = 1; c < modeloResultado_->columnCount(); ++c) {
                gradeResultado_->horizontalHeader()->setSectionResizeMode(
                    c, QHeaderView::Interactive);
            }
            tema::ajustarColunasPorTexto(gradeResultado_, 1);
        }
        atualizarEstadoBotoes();
    }

    void PainelPesquisaAvancada::aoMarcasModeloAlteradas() {
        const ResultadoTabelaTermos* hit = tabelaResultadoAtual();
        if (!hit) {
            return;
        }
        const QSet<qint64> novas = modeloResultado_->marcas();
        if (novas.isEmpty()) {
            marcasPorTabela_.remove(hit->tabela);
        } else {
            marcasPorTabela_.insert(hit->tabela, novas);
        }
        if (checkSoMarcadas_->isChecked()) {
            reconstruirListaTabelas(hit->tabela);
        }
        atualizarEstadoBotoes();
    }

    void PainelPesquisaAvancada::alternarMarcaLinhaAtual() {
        if (proxyResultado_->rowCount() == 0) {
            return;
        }
        QModelIndex idxProxy = gradeResultado_->currentIndex();
        const QModelIndexList sel = gradeResultado_->selectionModel()->selectedIndexes();
        if (!sel.isEmpty() && !sel.contains(idxProxy)) {
            idxProxy = sel.first();
        }
        if (!idxProxy.isValid()) {
            return;
        }
        const QModelIndex idxFonte = proxyResultado_->mapToSource(idxProxy);
        if (idxFonte.isValid()) {
            modeloResultado_->alternarMarcaLinha(idxFonte.row());
        }
    }

    void PainelPesquisaAvancada::desmarcarTodas() {
        marcasPorTabela_.clear();
        modeloResultado_->definirMarcas({});
        if (checkSoMarcadas_->isChecked()) {
            checkSoMarcadas_->setChecked(false);
        } else {
            atualizarEstadoBotoes();
        }
    }

    bool PainelPesquisaAvancada::temLinhasMarcadas() const {
        return totalLinhasMarcadas() > 0;
    }

    int PainelPesquisaAvancada::totalLinhasMarcadas() const {
        int total = 0;
        for (auto it = marcasPorTabela_.cbegin(); it != marcasPorTabela_.cend(); ++it) {
            total += static_cast<int>(it.value().size());
        }
        return total;
    }

    QSet<qint64> PainelPesquisaAvancada::marcasDaTabela(const QString& tabela) const {
        return marcasPorTabela_.value(tabela);
    }

    PaginaDados PainelPesquisaAvancada::paginaMarcadasPreferencial() const {
        if (const ResultadoTabelaTermos* atual = tabelaResultadoAtual()) {
            const QSet<qint64> m = marcasPorTabela_.value(atual->tabela);
            if (!m.isEmpty()) {
                return filtrarPaginaMarcada(atual->pagina, m);
            }
        }
        for (const ResultadoTabelaTermos& hit : ultimoResultado_.tabelas) {
            const QSet<qint64> m = marcasPorTabela_.value(hit.tabela);
            if (!m.isEmpty()) {
                return filtrarPaginaMarcada(hit.pagina, m);
            }
        }
        return {};
    }

    QList<QPair<QString, PaginaDados>> PainelPesquisaAvancada::paginasMarcadasTodas() const {
        QList<QPair<QString, PaginaDados>> abas;
        for (const ResultadoTabelaTermos& hit : ultimoResultado_.tabelas) {
            const QSet<qint64> m = marcasPorTabela_.value(hit.tabela);
            if (!m.isEmpty()) {
                PaginaDados filtrada = filtrarPaginaMarcada(hit.pagina, m);
                if (!filtrada.linhas.isEmpty()) {
                    abas.append({hit.tabela, std::move(filtrada)});
                }
            }
        }
        return abas;
    }

    PainelPesquisaAvancada::EscolhaMarcadas
    PainelPesquisaAvancada::perguntarEscopoMarcadas(const QString& titulo,
                                                    const QString& textoMarcadas,
                                                    const QString& textoCompleto,
                                                    int qtdMarcadasExibida) {
        ++contadorPerguntasMarcadas_;
        if (escolhaMarcadasTeste_.has_value()) {
            return *escolhaMarcadasTeste_;
        }
        const int totalMarc =
            qtdMarcadasExibida >= 0 ? qtdMarcadasExibida : totalLinhasMarcadas();
        QMessageBox caixa(this);
        caixa.setIcon(QMessageBox::Question);
        caixa.setWindowTitle(titulo);
        caixa.setText(totalMarc == 1
                          ? QStringLiteral("Incluir todas as linhas ou só a 1 marcada?")
                          : QStringLiteral("Incluir todas as linhas ou só as %1 marcadas?")
                                .arg(totalMarc));
        QPushButton* btnMarcadas = caixa.addButton(textoMarcadas, QMessageBox::AcceptRole);
        QPushButton* btnCompleto = caixa.addButton(textoCompleto, QMessageBox::ActionRole);
        QPushButton* btnCancelar =
            caixa.addButton(QStringLiteral("Cancelar"), QMessageBox::RejectRole);
        caixa.setDefaultButton(btnCompleto); // Enter never leaves rows out
        caixa.setEscapeButton(btnCancelar);
        caixa.exec();

        if (caixa.clickedButton() == btnMarcadas) {
            return EscolhaMarcadas::SomenteMarcadas;
        }
        if (caixa.clickedButton() == btnCompleto) {
            return EscolhaMarcadas::ResultadoCompleto;
        }
        return EscolhaMarcadas::Cancelar;
    }

    void PainelPesquisaAvancada::definirEscolhaMarcadasParaTeste(
        std::optional<EscolhaMarcadas> escolha) {
        escolhaMarcadasTeste_ = escolha;
    }

    int PainelPesquisaAvancada::perguntasMarcadasExibidas() const {
        return contadorPerguntasMarcadas_;
    }

    void PainelPesquisaAvancada::copiarDadosResultado() {
        const ResultadoTabelaTermos* hit = tabelaResultadoAtual();
        if (!hit || hit->pagina.colunas.isEmpty()) {
            return;
        }
        PaginaDados alvo = hit->pagina;
        if (temLinhasMarcadas()) {
            const QSet<qint64> marcasTab = marcasPorTabela_.value(hit->tabela);
            if (!marcasTab.isEmpty()) {
                if (checkSoMarcadas_->isChecked()) {
                    alvo = filtrarPaginaMarcada(hit->pagina, marcasTab);
                } else {
                    const int qtdTab = static_cast<int>(marcasTab.size());
                    const EscolhaMarcadas esc = perguntarEscopoMarcadas(
                        QStringLiteral("Copiar Dados"),
                        qtdTab == 1 ? QStringLiteral("Só a 1 marcada")
                                    : QStringLiteral("Só as %1 marcadas").arg(qtdTab),
                        QStringLiteral("Todas da tabela (%1)").arg(hit->pagina.linhas.size()),
                        qtdTab);
                    if (esc == EscolhaMarcadas::Cancelar) {
                        return;
                    }
                    if (esc == EscolhaMarcadas::SomenteMarcadas) {
                        alvo = filtrarPaginaMarcada(hit->pagina, marcasTab);
                    }
                }
            } else {
                const PaginaDados pref = paginaMarcadasPreferencial();
                const int qtdPref = static_cast<int>(pref.linhas.size());
                const EscolhaMarcadas esc = perguntarEscopoMarcadas(
                    QStringLiteral("Copiar Dados"),
                    QStringLiteral("Só as %1 marcadas de %2").arg(qtdPref).arg(pref.tabela),
                    QStringLiteral("Todas da tabela atual (%1)").arg(hit->pagina.linhas.size()),
                    qtdPref);
                if (esc == EscolhaMarcadas::Cancelar) {
                    return;
                }
                if (esc == EscolhaMarcadas::SomenteMarcadas) {
                    alvo = pref;
                }
            }
        }
        ModeloPaginaTabela temp;
        temp.definirPagina(std::move(alvo));
        QApplication::clipboard()->setText(temp.paginaComoTsv(true));
    }

    void PainelPesquisaAvancada::solicitarExportacaoCsv() {
        const ResultadoTabelaTermos* hit = tabelaResultadoAtual();
        if (!hit && !temLinhasMarcadas()) {
            return;
        }
        if (temLinhasMarcadas()) {
            const QList<QPair<QString, PaginaDados>> todasMarcadas = paginasMarcadasTodas();
            const int totalMarc = totalLinhasMarcadas();
            const auto emitirMarcadas = [&]() {
                if (todasMarcadas.size() == 1) {
                    emit exportacaoCsvSolicitada(todasMarcadas.first().second);
                } else if (todasMarcadas.size() > 1) {
                    emit exportacaoMultiplasPaginasSolicitada(todasMarcadas);
                }
            };
            if (checkSoMarcadas_->isChecked() && !todasMarcadas.isEmpty()) {
                emitirMarcadas();
                return;
            }
            const QString rotuloCompleto =
                hit ? QStringLiteral("Todas as encontradas (%1)")
                          .arg(formatarNumeroMilhar(hit->linhasEncontradas))
                    : QStringLiteral("Resultado completo");
            const QString rotuloMarcadas =
                todasMarcadas.size() > 1
                    ? QStringLiteral("Só as %1 marcadas (%2 tabelas)")
                          .arg(totalMarc)
                          .arg(todasMarcadas.size())
                    : (totalMarc == 1 ? QStringLiteral("Só a 1 marcada")
                                      : QStringLiteral("Só as %1 marcadas").arg(totalMarc));
            const EscolhaMarcadas esc = perguntarEscopoMarcadas(
                QStringLiteral("Exportar Pesquisa Avançada"), rotuloMarcadas, rotuloCompleto,
                totalMarc);
            if (esc == EscolhaMarcadas::Cancelar) {
                return;
            }
            if (esc == EscolhaMarcadas::SomenteMarcadas) {
                emitirMarcadas();
                return;
            }
        }
        if (hit && !hit->pagina.colunas.isEmpty()) {
            if (hit->truncado) {
                emit exportacaoTabelaSolicitada(hit->tabela); // the grid holds only the first rows
            } else {
                emit exportacaoCsvSolicitada(hit->pagina);
            }
        }
    }

    EditorTermosComEtapas* PainelPesquisaAvancada::editorTermos() const {
        return caixaTermos_;
    }

    QPlainTextEdit* PainelPesquisaAvancada::caixaNaoEncontrados() const {
        return caixaNaoEncontrados_;
    }

    QSplitter* PainelPesquisaAvancada::divisorVertical() const {
        return divisorVertical_;
    }

    QSplitter* PainelPesquisaAvancada::divisorResultado() const {
        return divisorResultado_;
    }

    QTableView* PainelPesquisaAvancada::gradeResultado() const {
        return gradeResultado_;
    }

    ModeloPaginaTabela* PainelPesquisaAvancada::modeloResultado() const {
        return modeloResultado_;
    }

    const QList<EtapaPesquisaTermos>& PainelPesquisaAvancada::etapasAtivas() const {
        return etapasAtivas_;
    }

} // namespace mdb2sql
