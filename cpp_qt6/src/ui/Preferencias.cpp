#include "ui/Preferencias.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>
#include <array>
#include <memory>
#include <utility>

namespace mdb2sql {

    namespace {

        constexpr std::array<std::pair<tema::Modo, const char*>, 3> kModos = {
            {{tema::Modo::Sistema, "system"}, {tema::Modo::Claro, "light"}, {tema::Modo::Escuro, "dark"}}};
        constexpr auto kTabelaAtual = "table";
        constexpr auto kTodas = "all";
        constexpr auto kContem = "contains";
        constexpr auto kExato = "whole";

        std::unique_ptr<QSettings> configuracoes() {
            const QString arquivo = qEnvironmentVariable("MDB2SQL_SETTINGS");
            if (!arquivo.isEmpty()) {
                return std::make_unique<QSettings>(arquivo, QSettings::IniFormat);
            }
            return std::make_unique<QSettings>(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("mdb2sql"),
                                               QStringLiteral("cpp-qt6"));
        }

        QString escopo(bool soTabelaAtual) {
            return QLatin1StringView(soTabelaAtual ? kTabelaAtual : kTodas);
        }

    } // namespace

    PreferenciasGerais lerPreferencias() {
        const auto guardadas = configuracoes();
        PreferenciasGerais p;
        const QString nomeModo = guardadas->value("theme").toString();
        for (const auto& [modo, nome] : kModos) {
            if (nomeModo == QLatin1StringView(nome)) {
                p.modo = modo;
            }
        }
        p.lingua = linguaDoCodigo(guardadas->value("language").toString());
        p.soTabelaAtual = guardadas->value("search_scope").toString() == QLatin1StringView(kTabelaAtual);
        const int linhas = guardadas->value("rows", p.linhas).toInt();
        if (std::ranges::find(kOpcoesTamanhoPagina, linhas) != kOpcoesTamanhoPagina.end()) {
            p.linhas = linhas;
        }
        p.exibirNulo = guardadas->value("show_null", false).toBool();
        p.pastaPadrao = guardadas->value("default_dir").toString();
        return p;
    }

    void gravarPreferencias(const PreferenciasGerais& p) {
        const auto guardadas = configuracoes();
        for (const auto& [modo, nome] : kModos) {
            if (modo == p.modo) {
                guardadas->setValue("theme", QLatin1StringView(nome));
            }
        }
        guardadas->setValue("language", codigoDaLingua(p.lingua));
        guardadas->setValue("search_scope", escopo(p.soTabelaAtual));
        guardadas->setValue("rows", p.linhas);
        guardadas->setValue("show_null", p.exibirNulo);
        guardadas->setValue("default_dir", p.pastaPadrao);
    }

    PreferenciasPesquisa lerPreferenciasPesquisa() {
        const auto guardadas = configuracoes();
        PreferenciasPesquisa p;
        p.opcoes.contem = guardadas->value("terms_match").toString() == QLatin1StringView(kContem);
        p.opcoes.ignorarVazias = guardadas->value("terms_ignore_blank", true).toBool();
        p.opcoes.ignorarTraco = guardadas->value("terms_ignore_dash", true).toBool();
        p.soTabelaAtual = guardadas->value("terms_scope").toString() == QLatin1StringView(kTabelaAtual);
        return p;
    }

    void gravarPreferenciasPesquisa(const PreferenciasPesquisa& p) {
        const auto guardadas = configuracoes();
        guardadas->setValue("terms_match", QLatin1StringView(p.opcoes.contem ? kContem : kExato));
        guardadas->setValue("terms_ignore_blank", p.opcoes.ignorarVazias);
        guardadas->setValue("terms_ignore_dash", p.opcoes.ignorarTraco);
        guardadas->setValue("terms_scope", escopo(p.soTabelaAtual));
    }

    QString pastaDeAbrir(const PreferenciasGerais& p) {
        for (const QString& pasta : {p.pastaPadrao, QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)}) {
            if (!pasta.isEmpty() && QFileInfo(pasta).isDir()) {
                return pasta;
            }
        }
        return QDir::homePath();
    }

    QString ultimaPastaDeSalvar() {
        const QString pasta = configuracoes()->value("save_dir").toString();
        return !pasta.isEmpty() && QFileInfo(pasta).isDir() ? pasta : QString();
    }

    void guardarPastaDeSalvar(const QString& pasta) {
        configuracoes()->setValue("save_dir", pasta);
    }

} // namespace mdb2sql
