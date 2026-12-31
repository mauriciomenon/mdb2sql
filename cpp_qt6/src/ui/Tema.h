// Shared mdb2sql theme tokens and Fusion proxy style aligned with Python/Go/Rust/Zig.
#pragma once

#include "dominio/Idioma.h"

#include <QAbstractItemModel>
#include <QApplication>
#include <QColor>
#include <QComboBox>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHeaderView>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QProxyStyle>
#include <QString>
#include <QStyleFactory>
#include <QStyleHints>
#include <QStyleOption>
#include <QStyleOptionViewItem>
#include <QTableView>
#include <QTreeView>

#include <algorithm>

namespace mdb2sql::tema {

    enum class Modo {
        Sistema,
        Claro,
        Escuro
    };

    // Named spacing and sizing tokens matching Python/Go/Rust/Zig (1280x800 frame = 1264x761).
    inline constexpr int larguraJanelaPadrao = 1264;
    inline constexpr int alturaJanelaPadrao = 761;
    inline constexpr int margemLateral = 16;
    inline constexpr int espacoGrupo = 8;
    inline constexpr int espacoCurto = 6;
    inline constexpr int espacoMinimo = 4;
    inline constexpr int espacoBarraFluxoH = 12;
    inline constexpr int espacoBarraFluxoV = 6;
    inline constexpr int alturaControle = 29;
    inline constexpr int alturaBarraMenu = 30;
    inline constexpr int paddingMenuBarItemX = 6;
    inline constexpr int espacoMenuBar = 0;
    inline constexpr int tamanhoBotaoLogStatus = 22;
    inline constexpr int larguraBotaoLogStatus = 30;
    inline constexpr int espacoStatus = 12;
    inline constexpr int paddingStatusEsq = 6;
    inline constexpr int paddingStatusDir = 10;
    inline constexpr int paddingStatusY = 3;
    inline constexpr int tamanhoIconeSobre = 72;
    inline constexpr int espacoLinhaSobre = 5;
    inline constexpr int alturaBuscaDados = 27;
    inline constexpr int respiroBotaoX = 16;
    inline constexpr int margemCaixa = 20;
    inline constexpr int espacoTextoBotoes = 14;
    inline constexpr int larguraTextoCaixa = 538;
    inline constexpr int larguraCaixaSaida = 580;
    inline constexpr auto fonteSetas = "Segoe UI Symbol"; // 10x11 px arrows; Segoe UI draws 6 px
    inline constexpr int larguraMinBuscaDados = 160;
    inline constexpr int larguraMinSeletorLinhas = 128;
    inline constexpr int alturaEditorSql = 100;
    inline constexpr int larguraBotaoPagina = 34;
    inline constexpr int alturaBotaoPagina = 24;
    inline constexpr int alturaCabecalhoGrade = 28;
    inline constexpr int alturaLinhaGrade = 27;
    inline constexpr int larguraMaxColuna = 1200;
    inline constexpr int paddingCelulaGradeX = 2; // the style adds 3: the text is 5 px from the line, as the titles
    inline constexpr int paddingCelulaSchemaX = 8;
    inline constexpr int paddingItemArvoreX = 8;
    inline constexpr int larguraPainelTabelas = 262;
    inline constexpr int porcentoMaxPainelTabelas = 35;
    inline constexpr int porcentoMaxArrastePainel = 50;
    inline constexpr int respiroNomeTabela = 16;
    inline constexpr int larguraMinPainelTabelas = 160;
    inline constexpr int larguraPainelDados = 960;
    inline constexpr int alturaConteudoPrincipal = 580;
    inline constexpr int alturaPainelLog = 123;
    inline constexpr int alturaMinCaixaTermos = 80;
    inline constexpr int alturaMinGradeTermos = 80;
    inline constexpr int alturaDivisorTermos = 1; // the style sheet adds 4 px above and below, to drag it
    inline constexpr int respiroTopoTermos = 14;  // from the line under the tabs to the first row
    inline constexpr int larguraListaTermos = 219; // 220 with the line
    inline constexpr int larguraGradeTermos = 900;
    inline constexpr int ladoBotaoAjuda = 19;
    inline constexpr int larguraMinContagemTermos = 160;
    inline constexpr int larguraMinPreferencias = 340;
    inline constexpr int larguraMinPreferenciasGerais = 460;
    inline constexpr int alturaOpcao = 19; // a line of the boxes; 6 px between them
    inline constexpr int larguraTextoAjuda = 640;
    inline constexpr int larguraMinListaTermos = 120;
    inline constexpr int larguraMinGradeTermos = 160;
    inline constexpr int larguraColunaMarca = 32;
    inline constexpr int ladoCheckPx = 13;
    inline constexpr qreal raioOpcao = 3.5; // the dot of a chosen option
    inline constexpr int alturaFaixaEtapa = 24;
    inline constexpr int maxFaixasEtapaVisiveis = 2;
    inline constexpr int tamanhoBotaoRemoverEtapa = 16;
    inline constexpr int margemInternaFaixaX = 8;
    inline constexpr int alturaBarraAndamento = 6;
    inline constexpr int larguraBarraEspera = 120;

    struct CoresTema {
        const char* bg;
        const char* surface;
        const char* border;
        const char* controlBorder;
        const char* text;
        const char* muted;
        const char* accent;
        const char* accentText;
        const char* mark;
        const char* line;
        const char* list;
        const char* rowAlt;
        const char* rowHover;
        const char* off;
        const char* scroll;
        const char* buttonOff;
        const char* buttonOffText;
        const char* buttonOffBorder;
        const char* accentOff;     // the highlighted button, disabled
        const char* accentTextOff;
        const char* hint;          // fainter than muted: the hint of an empty box
        const char* waitTrack;     // the bar of a long work: the middle and its edges
        const char* waitEdge;
        const char* error;
        const char* warning;
    };

    [[nodiscard]] inline const CoresTema& cores(bool escuro) {
        static constexpr CoresTema claro{
            "#f6f7f9", "#ffffff", "#d5d9e0", "#8690a0", "#1c2330", "#5d6778",
            "#1a5fb4", "#ffffff", "#1a5fb4", "#d8dce2", "#ffffff", "#f2f4f7",
            "#e3edfb", "#9aa3ad", "#8d8d8d", "#fbfbfc", "#7e828a", "#b9bec8", "#7da3d3", "#eaf1fa", "#b4b9c1", "#efefef", "#d0d0d0",
            "#b3261e", "#8a5300",
        };
        static constexpr CoresTema dark{
            "#1b1f24", "#22272e", "#3a414b", "#677080", "#e6e9ed", "#9aa3ad",
            "#2f5d8f", "#e6e9ed", "#5aa0f0", "#2c323a", "#1b1f24", "#262b32",
            "#2c323a", "#6b7480", "#97999b", "#1f2329", "#8a8e92", "#454b56", "#26415f", "#909eb0", "#646c76", "#3b3b3b", "#5f5f5f",
            "#ff8a80", "#ffd180",
        };
        return escuro ? dark : claro;
    }

    [[nodiscard]] inline bool resolverEscuro(Modo modo) {
        if (modo == Modo::Claro) {
            return false;
        }
        if (modo == Modo::Escuro) {
            return true;
        }
        return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    }

    [[nodiscard]] inline QPalette construirPaleta(bool escuro) {
        const CoresTema& c = cores(escuro);
        QPalette p;
        p.setColor(QPalette::Window, QColor(QLatin1StringView(c.bg)));
        p.setColor(QPalette::WindowText, QColor(QLatin1StringView(c.text)));
        p.setColor(QPalette::Base, QColor(QLatin1StringView(c.list)));
        p.setColor(QPalette::AlternateBase, QColor(QLatin1StringView(c.rowAlt)));
        p.setColor(QPalette::ToolTipBase, QColor(QLatin1StringView(c.surface)));
        p.setColor(QPalette::ToolTipText, QColor(QLatin1StringView(c.text)));
        p.setColor(QPalette::Text, QColor(QLatin1StringView(c.text)));
        p.setColor(QPalette::Button, QColor(QLatin1StringView(c.surface)));
        p.setColor(QPalette::ButtonText, QColor(QLatin1StringView(c.text)));
        p.setColor(QPalette::Highlight, QColor(QLatin1StringView(c.accent)));
        p.setColor(QPalette::HighlightedText, QColor(QLatin1StringView(c.accentText)));
        p.setColor(QPalette::PlaceholderText, QColor(QLatin1StringView(c.muted)));
        p.setColor(QPalette::Mid, QColor(QLatin1StringView(c.controlBorder)));
        p.setColor(QPalette::Midlight, QColor(QLatin1StringView(c.rowAlt)));
        p.setColor(QPalette::Light, QColor(QLatin1StringView(c.rowHover)));
        p.setColor(QPalette::Link, QColor(QLatin1StringView(c.mark)));
        p.setColor(QPalette::Disabled, QPalette::WindowText, QColor(QLatin1StringView(c.off)));
        p.setColor(QPalette::Disabled, QPalette::Text, QColor(QLatin1StringView(c.off)));
        p.setColor(QPalette::Disabled, QPalette::ButtonText,
                   QColor(QLatin1StringView(c.buttonOffText)));
        return p;
    }

    // Thin "v" (or "^") of the combos, the sort marks and the Log button.
    inline void desenharAngulo(QPainter& p, const QPointF& centro, const QColor& cor, bool paraCima = false,
                               qreal meiaLargura = 3.5) {
        const qreal meiaAltura = (paraCima ? -0.5 : 0.5) * meiaLargura;
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(cor, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF({QPointF(centro.x() - meiaLargura, centro.y() - meiaAltura),
                                  QPointF(centro.x(), centro.y() + meiaAltura),
                                  QPointF(centro.x() + meiaLargura, centro.y() - meiaAltura)}));
    }

    // One width for the buttons of the top bar, of the tabs and of the dialogs, the same as in the other versions: the
    // longest of their texts in the three languages plus 16 px on each side.
    [[nodiscard]] inline int larguraBotaoComum() {
        const QFontMetrics metrica(QApplication::font());
        int maior = 0;
        for (const QString& texto : emTodasAsLinguas("terms.copy_rows") + emTodasAsLinguas("terms.preferences")) {
            maior = std::max(maior, metrica.horizontalAdvance(texto));
        }
        return maior + 2 * respiroBotaoX;
    }

    // Proxy style over Fusion: 13x13 surface-filled checkboxes with mark-colored tick (matching
    // Python/Go/Rust/Zig) and padded sidebar tree items.
    class EstiloTema final : public QProxyStyle {
    public:
        EstiloTema(QStyle* base, bool escuro) : QProxyStyle(base), escuro_(escuro) {}

        int pixelMetric(PixelMetric metric, const QStyleOption* option = nullptr,
                        const QWidget* widget = nullptr) const override {
            if (metric == PM_IndicatorWidth || metric == PM_IndicatorHeight || metric == PM_ExclusiveIndicatorWidth ||
                metric == PM_ExclusiveIndicatorHeight) {
                return ladoCheckPx;
            }
            return QProxyStyle::pixelMetric(metric, option, widget);
        }

        // The menus work by keyboard without the underlined letters, as in the other versions.
        int styleHint(StyleHint hint, const QStyleOption* option = nullptr, const QWidget* widget = nullptr,
                      QStyleHintReturn* returnData = nullptr) const override {
            return hint == SH_UnderlineShortcut ? 0 : QProxyStyle::styleHint(hint, option, widget, returnData);
        }

        QRect subElementRect(SubElement element, const QStyleOption* option,
                             const QWidget* widget) const override {
            QRect r = QProxyStyle::subElementRect(element, option, widget);
            if (element == SE_ItemViewItemText && qobject_cast<const QTreeView*>(widget) && r.isValid() &&
                r.width() > 2 * paddingItemArvoreX) {
                r.adjust(paddingItemArvoreX, 0, -paddingItemArvoreX, 0);
            }
            return r;
        }

        void drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                           const QWidget* widget) const override {
            if (element == PE_FrameFocusRect && qobject_cast<const QTreeView*>(widget)) {
                return; // the whole row is already filled
            }
            if ((element == PE_IndicatorCheckBox || element == PE_IndicatorItemViewItemCheck ||
                 element == PE_IndicatorRadioButton) &&
                option && painter) {
                const CoresTema& c = cores(escuro_);
                const bool habilitado = (option->state & State_Enabled) != 0;
                const bool marcado = (option->state & State_On) != 0;
                const QPointF centro = QRectF(option->rect).center();
                const qreal meio = static_cast<qreal>(ladoCheckPx) / 2.0;
                const QRectF caixa(centro.x() - meio + 0.5, centro.y() - meio + 0.5,
                                   ladoCheckPx - 1.0, ladoCheckPx - 1.0);

                const QColor corFundo(
                    QLatin1StringView(habilitado ? c.surface : c.buttonOff));
                const QColor corBorda(
                    QLatin1StringView(habilitado ? c.controlBorder : c.buttonOffBorder));

                painter->save();
                painter->setRenderHint(QPainter::Antialiasing, true);
                painter->setPen(QPen(corBorda, 1.0));
                painter->setBrush(corFundo);
                const QColor corTick(QLatin1StringView(habilitado ? c.mark : c.buttonOffText));
                if (element == PE_IndicatorRadioButton) {
                    painter->drawEllipse(caixa);
                    if (marcado) {
                        painter->setPen(Qt::NoPen);
                        painter->setBrush(corTick);
                        painter->drawEllipse(caixa.center(), raioOpcao, raioOpcao);
                    }
                    painter->restore();
                    return;
                }
                painter->drawRoundedRect(caixa, 2.0, 2.0);
                if (marcado) {
                    QPen caneta(corTick, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
                    painter->setPen(caneta);
                    const qreal x = caixa.left();
                    const qreal y = caixa.top();
                    const qreal w = caixa.width();
                    const qreal h = caixa.height();
                    painter->drawLine(QPointF(x + w * 0.20, y + h * 0.52),
                                      QPointF(x + w * 0.42, y + h * 0.74));
                    painter->drawLine(QPointF(x + w * 0.42, y + h * 0.74),
                                      QPointF(x + w * 0.80, y + h * 0.26));
                }
                painter->restore();
                return;
            }
            if (element == PE_IndicatorArrowDown && option && painter) {
                const CoresTema& c = cores(escuro_);
                const bool habilitado = (option->state & State_Enabled) != 0;
                painter->save();
                desenharAngulo(*painter, QRectF(option->rect).center(),
                               QColor(QLatin1StringView(habilitado ? c.text : c.buttonOffText)));
                painter->restore();
                return;
            }
            QProxyStyle::drawPrimitive(element, option, painter, widget);
        }

    private:
        bool escuro_ = false;
    };

    inline constexpr int margemAvisoVazio = 16;
    inline constexpr const char* propAvisoVazio = "avisoVazio";

    // The Data grid: with no rows it shows the sentence of propAvisoVazio in their place, as the other stacks.
    class GradeDados final : public QTableView {
    public:
        using QTableView::QTableView;

    protected:
        void paintEvent(QPaintEvent* evento) override {
            QTableView::paintEvent(evento);
            if (model()->rowCount() > 0 || model()->columnCount() == 0) {
                return;
            }
            QPainter p(viewport());
            p.setPen(QColor(QLatin1StringView(cores(palette().color(QPalette::Window).lightness() < 128).muted)));
            p.drawText(viewport()->rect().adjusted(margemAvisoVazio, margemAvisoVazio, -margemAvisoVazio, -margemAvisoVazio),
                       Qt::TextWordWrap, property(propAvisoVazio).toString());
        }
    };

    // Flat QComboBox with crisp anti-aliased chevron matching Go/Rust/Python (no 3D drop-down box).
    class ComboLimpo final : public QComboBox {
    public:
        using QComboBox::QComboBox;

    protected:
        void paintEvent(QPaintEvent* evento) override {
            QComboBox::paintEvent(evento);
            const bool escuro = palette().color(QPalette::Window).lightness() < 128;
            const CoresTema& c = cores(escuro);
            const QColor cor(QLatin1StringView(isEnabled() ? c.text : c.buttonOffText));
            QPainter p(this);
            desenharAngulo(p, QPointF(width() - 11.0, height() / 2.0), cor);
        }
    };

    // Measures exact column widths from header + loaded cells (matching Python/Go/Rust/Zig)
    // instead of QTableView::resizeColumnsToContents(), which over-pads by ~20 px per column.
    inline void ajustarColunaPorTexto(QTableView* grade, int coluna, int paddingLado = paddingCelulaGradeX) {
        const QAbstractItemModel* modelo = grade->model();
        grade->ensurePolished();
        const QFontMetrics fmDados = grade->fontMetrics();
        const int inset =
            grade->style()->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, grade) + 1 +
            paddingLado;
        const int margemCelula = 2 * inset + 2;
        const int margemCab = inset + 16;
        const QString titulo = modelo->headerData(coluna, Qt::Horizontal, Qt::DisplayRole).toString();
        int maior = grade->horizontalHeader()->fontMetrics().horizontalAdvance(titulo) + margemCab;
        for (int r = 0; r < modelo->rowCount(); ++r) {
            const QString txt = modelo->data(modelo->index(r, coluna), Qt::DisplayRole).toString();
            if (!txt.isEmpty()) {
                maior = std::max(maior, fmDados.horizontalAdvance(txt) + margemCelula);
            }
        }
        grade->setColumnWidth(coluna, std::min(maior, larguraMaxColuna));
    }

    inline void ajustarColunasPorTexto(QTableView* grade, int colunaInicial = 0,
                                       int paddingLado = paddingCelulaGradeX) {
        for (int c = colunaInicial; c < grade->model()->columnCount(); ++c) {
            ajustarColunaPorTexto(grade, c, paddingLado);
        }
    }

    inline bool aplicar(QApplication& app, Modo modo) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        QGuiApplication::styleHints()->setColorScheme(modo == Modo::Claro    ? Qt::ColorScheme::Light
                                                      : modo == Modo::Escuro ? Qt::ColorScheme::Dark
                                                                             : Qt::ColorScheme::Unknown); // the system's
#endif
        const bool escuro = resolverEscuro(modo);
        QFont fonteApp = app.font();
        fonteApp.setPointSizeF(10.5);
        app.setFont(fonteApp);
        if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
            app.setStyle(new EstiloTema(fusion, escuro));
        }

        app.setPalette(construirPaleta(escuro));
        const CoresTema& c = cores(escuro);
        const QString bg = QString::fromLatin1(c.bg);
        const QString surface = QString::fromLatin1(c.surface);
        const QString border = QString::fromLatin1(c.border);
        const QString ctrlBorder = QString::fromLatin1(c.controlBorder);
        const QString text = QString::fromLatin1(c.text);
        const QString muted = QString::fromLatin1(c.muted);
        const QString accent = QString::fromLatin1(c.accent);
        const QString accentText = QString::fromLatin1(c.accentText);
        const QString mark = QString::fromLatin1(c.mark);
        const QString line = QString::fromLatin1(c.line);
        const QString list = QString::fromLatin1(c.list);
        const QString rowAlt = QString::fromLatin1(c.rowAlt);
        const QString rowHover = QString::fromLatin1(c.rowHover);
        const QString scroll = QString::fromLatin1(c.scroll);
        const QString btnOff = QString::fromLatin1(c.buttonOff);
        const QString btnOffText = QString::fromLatin1(c.buttonOffText);
        const QString btnOffBorder = QString::fromLatin1(c.buttonOffBorder);

        QString css;
        css += QStringLiteral(
                   "QWidget { font-size: 10.5pt; }"
                   "QMenuBar { background: %1; border-bottom: 1px solid %2; padding: 0 8px; spacing: %6px; }"
                   "QMenuBar::item { background: transparent; padding: 4px %7px; border-radius: 4px; }"
                   "QMenuBar::item:selected, QMenuBar::item:pressed { background: %3; }"
                   "QMenu { background: %1; color: %4; border: 1px solid %2; padding: 4px; border-radius: 4px; }"
                   "QMenu::item { padding: 4px 12px; border-radius: 4px; }"
                   "QMenu::item:selected { background: %3; }"
                   "QMenu::item:disabled { color: %8; }"
                   "QMenu::separator { height: 1px; background: %2; margin: 4px 0; }"
                   "QFrame#barraTopo { background: %5; border-bottom: 1px solid %2; }")
                   .arg(surface, border, rowHover, text, bg)
                   .arg(espacoMenuBar)
                   .arg(paddingMenuBarItemX)
                   .arg(QString::fromLatin1(c.off));

        css += QStringLiteral(
                   "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 4px; padding: 2px 10px; }"
                   "QPushButton::menu-indicator { image: none; width: 0px; }"
                   "QPushButton:hover { border-color: %4; }"
                   "QDialog QPushButton:focus { border-color: %11; }"
                   "QPushButton:pressed { background: %5; }"
                   "QPushButton:disabled { background: %6; color: %7; border-color: %8; }"
                   "QToolButton[angulo] { background: transparent; color: %11; border: none; border-radius: 4px; padding: 0; }"
                   "QToolButton[angulo]:hover, QToolButton#botaoCancelarTrabalho:hover { background: %5; }"
                   "QToolButton[filtro] { background: %1; color: %2; border: 1px solid %3; border-radius: 4px; padding: 3px 8px; }"
                   "QToolButton[filtro]:hover { border-color: %4; }"
                   "QToolButton#botaoCancelarTrabalho { background: transparent; color: %4; border: none; border-radius: 4px; padding: 0 6px; }"
                   "QCheckBox:disabled { color: %7; }"
                   "QComboBox { background: %1; color: %2; border: 1px solid %3; border-radius: 4px; padding: 2px 22px 2px 8px; }"
                   "QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: top right; width: 20px; border: none; background: transparent; }"
                   "QComboBox::down-arrow { image: none; }"
                   "QComboBox:disabled { background: %6; color: %7; border-color: %8; }"
                   "QLineEdit, QPlainTextEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 4px; padding: 3px 10px; selection-background-color: %9; selection-color: %10; }"
                   "QLineEdit#buscaDados { padding: 3px 6px; }"
                   "QPlainTextEdit { padding: 4px 12px; }" // the boxes have no document margin
                   "QLineEdit:focus, QPlainTextEdit:focus { border-color: %4; }")
                   .arg(surface, text, ctrlBorder, mark, rowHover, btnOff, btnOffText, btnOffBorder, accent)
                   .arg(accentText, muted);

        css += QStringLiteral(
                   "QTabWidget::pane { border: none; border-top: 1px solid %1; }"
                   "QTabBar { background: transparent; }"
                   "QTabBar::tab { font-size: 11.25pt; background: transparent; color: %2; border: none; border-bottom: 2px solid transparent; padding: 4px 12px 6px; margin-right: 4px; }"
                   "QTabBar::tab:selected { border-bottom-color: %3; }")
                   .arg(border, text, mark);

        css += QStringLiteral(
                   "QTreeView, QTableView, QListWidget { background: %1; alternate-background-color: %2; border: 1px solid %3; border-radius: 4px; gridline-color: %4; selection-background-color: %5; selection-color: %6; }"
                   "QTreeView::item { padding: 4px 5px 3px; border-bottom: 1px solid %4; border-right: 1px solid %4; }"
                   "QListWidget::item { padding: 4px 7px; }"
                   "QTreeView::item:selected, QTableView::item:selected, QListWidget::item:selected { background: %5; color: %6; }"
                   "QTableView::item { padding: 0 %9px; }"
                   "QHeaderView { background: %1; border: none; }" // nothing after the last column (owner rule)
                   "QAbstractScrollArea::corner { background: transparent; border: none; }"
                   "QHeaderView::section { background: %7; color: %8; border: none; border-right: 1px solid %4; border-bottom: 2px solid %3; padding: 3px 5px; font-weight: normal; }"
                   "QTreeView QHeaderView::section { padding: 3px 8px; }"
                   "QHeaderView::section:vertical { border-bottom: 1px solid %4; padding: 0 6px; font-size: 9.75pt; }"
                   "QTableCornerButton::section { background: %7; border: none; border-right: 1px solid %4; border-bottom: 2px solid %3; }")
                   .arg(list, rowAlt, border, line, accent, accentText, surface, text)
                   .arg(paddingCelulaGradeX);

        css += QStringLiteral(
                   "QFrame#barraStatus { background: %1; border: 1px solid %2; border-radius: 4px; }"
                   "QFrame#barraStatus QLabel { color: %3; }"
                   "QScrollBar:horizontal { height: 5px; background: transparent; }"
                   "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }"
                   "QScrollBar::handle:horizontal { background: %4; min-width: 24px; margin: 2px 0 1px 0; }"
                   "QScrollBar::handle:horizontal:disabled { background: transparent; }"
                   "QScrollBar:vertical { width: 12px; background: transparent; }"
                   "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
                   "QScrollBar::handle:vertical { background: %4; min-height: 24px; margin: 0 1px 0 9px; }")
                   .arg(surface, border, muted, scroll);

        css += QStringLiteral(
                   "QPushButton[segmento] { border-radius: 0; padding: 4px 10px; }"
                   "QPushButton[segmento=\"esquerdo\"] { border-top-left-radius: 4px; border-bottom-left-radius: 4px; }"
                   "QPushButton[segmento=\"direito\"] { border-left: none; border-top-right-radius: 4px; border-bottom-right-radius: 4px; }"
                   "QPushButton[segmento]:checked, QPushButton[destaque=\"true\"] { background: %1; color: %2; }"
                   "QPushButton[destaque=\"true\"] { border-color: %1; }"
                   "QPushButton[destaque=\"true\"]:hover { border-color: %2; }"
                   "QPushButton[destaque=\"true\"]:disabled { background: %3; color: %4; border-color: %3; }"
                   "QLabel[dica=\"true\"] { color: %5; }"
                   "QToolButton#botaoAjudaTermos { color: %5; border: 1px solid %5; border-radius: 9px; background: transparent; padding: 0; }"
                   "QToolButton#botaoAjudaTermos:hover, QToolButton#botaoAjudaTermos:focus { color: %6; border-color: %6; }")
                   .arg(accent, accentText, QString::fromLatin1(c.accentOff), QString::fromLatin1(c.accentTextOff),
                        QString::fromLatin1(c.hint), mark);

        css += QStringLiteral(
                   "QSplitter::handle { background: transparent; }"
                   "QSplitter#divisorVerticalTermos::handle { background: %1; margin: 4px 0; }"
                   "QSplitter#divisorVerticalTermos::handle:hover { background: %2; }"
                   "QSplitter#divisorResultadoTermos { background: %3; border: 1px solid %4; border-radius: 4px; }"
                   "QSplitter#divisorResultadoTermos::handle { background: %1; }"
                   "QSplitter#divisorResultadoTermos > QListWidget, QSplitter#divisorResultadoTermos > QTableView { border: none; border-radius: 0; }"
                   "QFrame#linhaTenue { background: %1; border: none; }"
                   "QFrame#tabelaAjuda { background: %3; border: 1px solid %6; border-radius: 4px; }"
                   "QFrame#tabelaAjuda QLabel { qproperty-indent: 0; border-bottom: 1px solid %1; padding: 3px 10px; }"
                   "QFrame#tabelaAjuda QLabel[faixa=\"true\"] { background: %5; }")
                   .arg(line, mark, list, ctrlBorder, rowAlt, border);

        css += QStringLiteral("QProgressBar { background: %1; border: 1px solid %2; border-radius: 3px; }"
                              "QProgressBar::chunk { background: %3; border-radius: 2px; }"
                              "QFrame#barraStatus QLabel[alerta=\"erro\"] { color: %4; }"
                              "QFrame#barraStatus QLabel[alerta=\"aviso\"] { color: %5; }")
                   .arg(QString::fromLatin1(c.waitTrack), QString::fromLatin1(c.waitEdge), mark, QString::fromLatin1(c.error),
                        QString::fromLatin1(c.warning));

        app.setStyleSheet(css);
        return escuro;
    }

} // namespace mdb2sql::tema
