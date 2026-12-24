// Native Qt 6 theme using the Fusion style, QPalette and minimal spacing tokens.
// Decoupled from WebView / other stacks' pixel-parity hacks.
#pragma once

#include <QApplication>
#include <QColor>
#include <QGuiApplication>
#include <QPalette>
#include <QString>
#include <QStyleFactory>
#include <QStyleHints>

namespace mdb2sql::tema {

    enum class Modo {
        Sistema,
        Claro,
        Escuro
    };

    // Named spacing and sizing tokens (never loose magic numbers in widgets).
    inline constexpr int margemJanela = 12;
    inline constexpr int espacoGrupo = 8;
    inline constexpr int espacoCurto = 6;
    inline constexpr int respiroStatusX = 12;
    inline constexpr int respiroStatusY = 5;
    inline constexpr int alturaLinhaGrade = 26;
    inline constexpr int larguraMaxColuna = 420;
    inline constexpr int larguraPainelTabelas = 280;
    inline constexpr int larguraPainelDados = 840;
    inline constexpr int alturaConteudoPrincipal = 560;
    inline constexpr int alturaPainelLog = 160;
    inline constexpr int alturaCaixaTermos = 120;
    inline constexpr int alturaMinCaixaTermos = 80;
    inline constexpr int alturaInicialCaixaTermos = 150;
    inline constexpr int alturaInicialResultadoTermos = 280;
    inline constexpr int alturaInicialNaoEncontrados = 110;
    inline constexpr int larguraListaTermos = 220;
    inline constexpr int larguraGradeTermos = 620;
    inline constexpr int larguraMinListaTermos = 150;
    inline constexpr int larguraMinGradeTermos = 220;
    inline constexpr int larguraColunaMarca = 34;
    inline constexpr int alturaFaixaEtapa = 24;
    inline constexpr int maxFaixasEtapaVisiveis = 2;
    inline constexpr int tamanhoBotaoRemoverEtapa = 16;
    inline constexpr int margemInternaFaixaX = 8;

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
        QPalette p;
        if (escuro) {
            p.setColor(QPalette::Window, QColor(QStringLiteral("#1e2228")));
            p.setColor(QPalette::WindowText, QColor(QStringLiteral("#e6e9ed")));
            p.setColor(QPalette::Base, QColor(QStringLiteral("#181c21")));
            p.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#232830")));
            p.setColor(QPalette::ToolTipBase, QColor(QStringLiteral("#262c34")));
            p.setColor(QPalette::ToolTipText, QColor(QStringLiteral("#e6e9ed")));
            p.setColor(QPalette::Text, QColor(QStringLiteral("#e6e9ed")));
            p.setColor(QPalette::Button, QColor(QStringLiteral("#272d36")));
            p.setColor(QPalette::ButtonText, QColor(QStringLiteral("#e6e9ed")));
            p.setColor(QPalette::Light, QColor(QStringLiteral("#363e4a")));
            p.setColor(QPalette::Midlight, QColor(QStringLiteral("#2e3540")));
            p.setColor(QPalette::Dark, QColor(QStringLiteral("#15191e")));
            p.setColor(QPalette::Shadow, QColor(QStringLiteral("#0d1014")));
            p.setColor(QPalette::Highlight, QColor(QStringLiteral("#2f5d8f")));
            p.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#ffffff")));
            p.setColor(QPalette::PlaceholderText, QColor(QStringLiteral("#8f99a6")));
            p.setColor(QPalette::Mid, QColor(QStringLiteral("#3a424d")));
            p.setColor(QPalette::Link, QColor(QStringLiteral("#5aa0f0")));
            p.setColor(QPalette::Disabled, QPalette::Text, QColor(QStringLiteral("#6d7682")));
            p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(QStringLiteral("#6d7682")));
            return p;
        }
        p.setColor(QPalette::Window, QColor(QStringLiteral("#f5f6f8")));
        p.setColor(QPalette::WindowText, QColor(QStringLiteral("#1c2330")));
        p.setColor(QPalette::Base, QColor(QStringLiteral("#ffffff")));
        p.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#f2f4f7")));
        p.setColor(QPalette::ToolTipBase, QColor(QStringLiteral("#ffffff")));
        p.setColor(QPalette::ToolTipText, QColor(QStringLiteral("#1c2330")));
        p.setColor(QPalette::Text, QColor(QStringLiteral("#1c2330")));
        p.setColor(QPalette::Button, QColor(QStringLiteral("#ffffff")));
        p.setColor(QPalette::ButtonText, QColor(QStringLiteral("#1c2330")));
        p.setColor(QPalette::Highlight, QColor(QStringLiteral("#1a5fb4")));
        p.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#ffffff")));
        p.setColor(QPalette::PlaceholderText, QColor(QStringLiteral("#606b7b")));
        p.setColor(QPalette::Mid, QColor(QStringLiteral("#cfd5de")));
        p.setColor(QPalette::Link, QColor(QStringLiteral("#1a5fb4")));
        p.setColor(QPalette::Disabled, QPalette::Text, QColor(QStringLiteral("#959fab")));
        p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(QStringLiteral("#959fab")));
        return p;
    }

    inline bool aplicar(QApplication& app, Modo modo) {
        const bool escuro = resolverEscuro(modo);
        if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
            app.setStyle(fusion);
        }
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        if (modo == Modo::Claro) {
            QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Light);
        } else if (modo == Modo::Escuro) {
            QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark);
        }
#endif
        app.setPalette(construirPaleta(escuro));
        const QString borda = escuro ? QStringLiteral("#3a424d") : QStringLiteral("#cfd5de");
        const QString css = QStringLiteral(
                                "QStatusBar { border-top: 1px solid %1; }"
                                "QStatusBar::item { border: none; }"
                                "QHeaderView::section { padding: 4px 8px; }")
                                .arg(borda);
        app.setStyleSheet(css);
        return escuro;
    }

} // namespace mdb2sql::tema
