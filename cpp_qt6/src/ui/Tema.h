// Palette, fonts and spacing of the window, in one place. Values copied from
// python_pyqt6/src/ui/theme.py (same look in the 4 versions): nothing comes from the Windows colors.
#pragma once

#include <QApplication>
#include <QColor>
#include <QMap>
#include <QPalette>
#include <QString>

namespace mdb2sql::tema {

    // Fonts in pt (Python FONTS): text 14 px, tabs one size up and bold, row numbers one down.
    inline constexpr double fonteTexto = 10.5;
    inline constexpr double fonteAba = 11.25;
    inline constexpr double fontePequena = 9.75;
    inline constexpr const char* familiaFonte = "Segoe UI";

    // Spacing in px (Python TIGHT, TEXT_LINE, STATUS_EDGE, SIDE, HEADER_X, CONTROL_HEIGHT, TAB_HEIGHT).
    inline constexpr int vaoMinimo = 4;     // grid -> line below -> status box
    inline constexpr int linhaTexto = 20;   // line of 14 px text
    inline constexpr int bordaStatus = 6;   // below the status box
    inline constexpr int lado = 16;         // window side margin (top bar, tables, grid, status box)
    inline constexpr int cabecalhoX = 8;    // each side of a grid title
    inline constexpr int alturaControle = 29; // path field and every button of the top bar
    inline constexpr int alturaAba = 33;
    inline constexpr int larguraBotaoBarra = 108;
    // Items inside the status box (Python STATUS_INSIDE): left, top, right, bottom of the message label.
    inline constexpr int statusEsquerda = lado + 5;
    inline constexpr int statusTopo = vaoMinimo + 2;
    inline constexpr int statusDireita = lado + 11;
    inline constexpr int statusBaixo = bordaStatus + 3;

    // Colors by role; false = light, true = dark (Python COLORS).
    inline QMap<QString, QString> cores(bool escuro) {
        if (escuro) {
            return {{"bg", "#1b1f24"}, {"surface", "#22272e"}, {"border", "#3a414b"},
                    {"control_border", "#677080"}, {"text", "#e6e9ed"}, {"muted", "#9aa3ad"},
                    {"accent", "#2f5d8f"}, {"accent_text", "#e6e9ed"}, {"accent_off", "#26415f"},
                    {"accent_text_off", "#909eb0"}, {"mark", "#5aa0f0"}, {"line", "#2c323a"},
                    {"list", "#1b1f24"}, {"row_alt", "#262b32"}, {"row_hover", "#2c323a"},
                    {"off", "#6b7480"}, {"pressed", "#284f7a"}, {"scroll", "#97999b"}};
        }
        return {{"bg", "#f6f7f9"}, {"surface", "#ffffff"}, {"border", "#d5d9e0"},
                {"control_border", "#8690a0"}, {"text", "#1c2330"}, {"muted", "#5d6778"},
                {"accent", "#1a5fb4"}, {"accent_text", "#ffffff"}, {"accent_off", "#7da3d3"},
                {"accent_text_off", "#eaf1fa"}, {"mark", "#1a5fb4"}, {"line", "#d8dce2"},
                {"list", "#ffffff"}, {"row_alt", "#f2f4f7"}, {"row_hover", "#e3edfb"},
                {"off", "#9aa3ad"}, {"pressed", "#164f96"}, {"scroll", "#8d8d8d"}};
    }

    inline QPalette paleta(bool escuro) {
        const auto c = cores(escuro);
        QPalette p;
        const std::pair<QPalette::ColorRole, const char*> papeis[] = {
            {QPalette::Window, "bg"},          {QPalette::WindowText, "text"},
            {QPalette::Base, "list"},          {QPalette::AlternateBase, "row_alt"},
            {QPalette::Text, "text"},          {QPalette::Button, "surface"},
            {QPalette::ButtonText, "text"},    {QPalette::Highlight, "accent"},
            {QPalette::HighlightedText, "accent_text"}, {QPalette::Accent, "mark"},
            {QPalette::Link, "mark"},          {QPalette::PlaceholderText, "muted"},
            {QPalette::ToolTipBase, "surface"}, {QPalette::ToolTipText, "text"},
            {QPalette::Mid, "border"},         {QPalette::Midlight, "row_alt"},
            {QPalette::Light, "row_hover"},    {QPalette::Dark, "pressed"},
            {QPalette::Shadow, "accent_off"},  {QPalette::BrightText, "accent_text_off"}};
        for (const auto& [papel, chave] : papeis) {
            p.setColor(papel, QColor(c.value(QLatin1String(chave))));
        }
        for (const auto papel : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
            p.setColor(QPalette::Disabled, papel, QColor(c.value("off"))); // muted, same background
        }
        return p;
    }

    // Style sheet of the parts this window uses (subset of the Python SHEET); {key} = color or measure.
    inline QString folha(bool escuro) {
        QString css = QStringLiteral(R"(
QMenuBar, QMenu, QAbstractItemView, QHeaderView, QStatusBar { font-size: {font}pt; }
QTabBar::tab { font-size: {font_tab}pt; font-weight: 600; }
QPushButton, QToolButton { background: {surface}; color: {text}; border: 1px solid {control_border};
  border-radius: 4px; padding: 2px 10px; }
QPushButton:hover, QToolButton:hover { border-color: {mark}; }
QPushButton:pressed, QToolButton:pressed { background: {row_hover}; }
QPushButton:disabled, QToolButton:disabled { color: {off}; }
QLineEdit { background: {surface}; color: {text}; border: 1px solid {control_border};
  border-radius: 4px; padding: 3px 6px; selection-background-color: {accent}; selection-color: {accent_text}; }
QLineEdit:focus { border-color: {mark}; }
QTabWidget::pane { border: none; border-top: 1px solid {border}; position: absolute; top: -1px; }
QTabBar { background: {bg}; }
QTabBar::tab { background: transparent; color: {muted}; border: none; border-bottom: 2px solid transparent;
  padding: 5px 12px; }
QTabBar::tab:hover { color: {text}; }
QTabBar::tab:selected { color: {text}; border-bottom-color: {mark}; }
QTabBar::tab:disabled { color: {off}; }
QTreeView, QTableView, QListView { background: {list}; alternate-background-color: {row_alt};
  border: 1px solid {border}; border-radius: 4px; gridline-color: {line};
  selection-background-color: {accent}; selection-color: {accent_text}; }
QTreeView::item { padding: 4px 4px; border-bottom: 1px solid {line}; border-right: 1px solid {line}; }
QTableView::item:selected, QTreeView::item:selected { background: {accent}; color: {accent_text}; }
QHeaderView::section { background: {surface}; color: {text}; border: none; border-right: 1px solid {line};
  border-bottom: 2px solid {border}; padding: 3px {header_x}px; }
QHeaderView::section:vertical { border-bottom: 1px solid {line}; padding: 0 6px; font-size: {font_small}pt; }
QTableCornerButton::section { background: {surface}; border: none; border-right: 1px solid {line};
  border-bottom: 2px solid {border}; }
QStatusBar { background: {surface}; border: 1px solid {border}; border-radius: 4px;
  margin: {tight}px {side}px {edge}px; }
QStatusBar QLabel { color: {muted}; }
QStatusBar::item { border: none; }
QLabel[linhaBaixo="true"] { color: {text}; }
)");
        auto valores = cores(escuro);
        valores.insert("font", QString::number(fonteTexto));
        valores.insert("font_tab", QString::number(fonteAba));
        valores.insert("font_small", QString::number(fontePequena));
        valores.insert("header_x", QString::number(cabecalhoX));
        valores.insert("tight", QString::number(vaoMinimo));
        valores.insert("edge", QString::number(bordaStatus));
        valores.insert("side", QString::number(lado));
        for (auto it = valores.cbegin(); it != valores.cend(); ++it) {
            css.replace(QLatin1Char('{') + it.key() + QLatin1Char('}'), it.value());
        }
        return css;
    }

    inline void aplicar(QApplication& app, bool escuro) {
        QFont fonte(QString::fromLatin1(familiaFonte));
        fonte.setPointSizeF(fonteTexto);
        app.setFont(fonte);
        // Native style stays underneath (as Python); the palette replaces the Windows colors.
        app.setPalette(paleta(escuro));
        app.setStyleSheet(folha(escuro));
    }

} // namespace mdb2sql::tema
