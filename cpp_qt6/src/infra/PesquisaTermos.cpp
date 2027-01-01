#include "infra/PesquisaTermos.h"

#include "dominio/Idioma.h"
#include "infra/LinhasMarcadas.h"

#include <QHash>
#include <QLocale>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <utility>

namespace mdb2sql {

    namespace {

        bool tentarDouble(const QString& s, double& out) {
            bool ok = false;
            const double v = QLocale::c().toDouble(s, &ok);
            if (!ok || !std::isfinite(v)) {
                return false;
            }
            out = v;
            return true;
        }

        void adicionarUnico(QList<double>& lista, double valor) {
            if (!lista.contains(valor)) {
                lista.append(valor);
            }
        }

        bool ehGrupoMilhar(const QStringList& partes) {
            if (partes.size() < 2) {
                return false;
            }
            if (partes.first().isEmpty() || partes.first().size() > 3) {
                return false;
            }
            for (qsizetype i = 1; i < partes.size(); ++i) {
                if (partes.at(i).size() != 3) {
                    return false;
                }
            }
            return true;
        }

        QString apenasDigitos(const QString& s) {
            for (const QChar c : s) {
                if (!c.isDigit()) {
                    return {};
                }
            }
            return s;
        }

        void tentarNumeroMisto(const QString& sinal, const QString& s, qsizetype posDec,
                               QChar sepMilhar, QList<double>& leituras) {
            const QString intPart = s.left(posDec);
            const QString fracPart = s.mid(posDec + 1);
            const QStringList grupos = intPart.split(sepMilhar);
            if (!fracPart.isEmpty() && !apenasDigitos(fracPart).isEmpty() &&
                ehGrupoMilhar(grupos)) {
                double v = 0.0;
                if (tentarDouble(sinal + grupos.join(QString()) + QLatin1Char('.') + fracPart, v)) {
                    adicionarUnico(leituras, v);
                }
            }
        }

    } // namespace

    QList<double> interpretarNumero(const QString& texto) {
        QList<double> leituras;
        QString s = texto.trimmed();
        if (s.isEmpty()) {
            return leituras;
        }
        QString sinal;
        if (s.startsWith(QLatin1Char('+')) || s.startsWith(QLatin1Char('-'))) {
            sinal = s.left(1);
            s = s.mid(1).trimmed();
        }
        if (s.isEmpty()) {
            return leituras;
        }
        for (const QChar ch : s) {
            if (!ch.isDigit() && ch != QLatin1Char('.') && ch != QLatin1Char(',')) {
                return leituras;
            }
        }

        const qsizetype pontos = s.count(QLatin1Char('.'));
        const qsizetype virgulas = s.count(QLatin1Char(','));

        // Plain integer
        if (pontos == 0 && virgulas == 0) {
            double v = 0.0;
            if (tentarDouble(sinal + s, v)) {
                adicionarUnico(leituras, v);
            }
            return leituras;
        }

        // Mixed separators: last separator is decimal, the other must form 3-digit groups
        if (pontos > 0 && virgulas > 0) {
            const qsizetype posPonto = s.lastIndexOf(QLatin1Char('.'));
            const qsizetype posVirg = s.lastIndexOf(QLatin1Char(','));
            if (posVirg > posPonto && virgulas == 1) {
                // 1.234,56 -> 1234.56
                tentarNumeroMisto(sinal, s, posVirg, QLatin1Char('.'), leituras);
            } else if (posPonto > posVirg && pontos == 1) {
                // 1,234.56 -> 1234.56
                tentarNumeroMisto(sinal, s, posPonto, QLatin1Char(','), leituras);
            }
            return leituras;
        }

        // Single separator kind only
        const QChar sep = (pontos > 0) ? QLatin1Char('.') : QLatin1Char(',');
        const QStringList partes = s.split(sep);
        if (partes.size() == 2) {
            // Decimal interpretation (e.g. "42.0" or "42,5")
            if (!partes.at(0).isEmpty() && !partes.at(1).isEmpty()) {
                double v = 0.0;
                if (tentarDouble(sinal + partes.at(0) + QLatin1Char('.') + partes.at(1), v)) {
                    adicionarUnico(leituras, v);
                }
            }
            // Also thousands interpretation if exact 3-digit grouping (e.g. "1.234")
            if (ehGrupoMilhar(partes)) {
                double v = 0.0;
                if (tentarDouble(sinal + partes.join(QString()), v)) {
                    adicionarUnico(leituras, v);
                }
            }
        } else if (ehGrupoMilhar(partes)) {
            double v = 0.0;
            if (tentarDouble(sinal + partes.join(QString()), v)) {
                adicionarUnico(leituras, v);
            }
        }
        return leituras;
    }

    namespace {

        QString chaveDedupeTermo(const QString& original, const QString& normalizado) {
            if (!normalizado.isEmpty()) {
                return normalizado;
            }
            return original.isEmpty() ? QStringLiteral("\0vazio") : original;
        }

    } // namespace

    ListaTermosParseada parsearListaTermos(const QString& texto, const OpcoesTermos& opcoes) {
        ListaTermosParseada out;
        if (texto.isEmpty()) {
            return out;
        }
        QString normalizado = texto;
        normalizado.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        normalizado.replace(QLatin1Char('\r'), QLatin1Char('\n'));

        const QStringList linhas = normalizado.split(QLatin1Char('\n'));
        QSet<QString> vistos;
        for (const QString& raw : linhas) {
            const QString limpo = raw.trimmed();
            if (limpo.isEmpty()) {
                if (opcoes.ignorarVazias) {
                    continue;
                }
            } else if (opcoes.ignorarTraco && limpo == QLatin1StringView("-")) {
                continue;
            }
            const QString chave = normalizarTexto(limpo);
            const QString dedupe = chaveDedupeTermo(limpo, chave);
            if (vistos.contains(dedupe)) {
                ++out.repetidos;
                continue;
            }
            vistos.insert(dedupe);
            out.termosOriginais.append(limpo);
            out.chavesNormalizadas.append(chave);
        }
        return out;
    }

    namespace {

        struct EtapaCompilada {
            ListaTermosParseada lista;
            OpcoesTermos opcoes;
            QHash<QString, int> indiceExato;
            QList<QPair<int, QList<double>>> termosNumericos;
            QList<bool> encontrado;
        };

        EtapaCompilada compilarEtapa(const EtapaPesquisaTermos& etapa) {
            EtapaCompilada comp;
            comp.lista = parsearListaTermos(etapa.texto, etapa.opcoes);
            comp.opcoes = etapa.opcoes;
            const int nTermos = static_cast<int>(comp.lista.termosOriginais.size());
            comp.encontrado.fill(false, nTermos);
            comp.indiceExato.reserve(nTermos);
            for (int i = 0; i < nTermos; ++i) {
                // A non-empty term that folds to "" (e.g. a lone combining accent) must not match
                // every empty cell; only an explicitly kept blank line may match empty cells.
                const QString& chave = comp.lista.chavesNormalizadas.at(i);
                if (!chave.isEmpty() || comp.lista.termosOriginais.at(i).isEmpty()) {
                    comp.indiceExato.insert(chave, i);
                }
                const QList<double> nums = interpretarNumero(comp.lista.termosOriginais.at(i));
                if (!nums.isEmpty()) {
                    comp.termosNumericos.append({i, nums});
                }
            }
            return comp;
        }

        // The cell without the spaces at its ends, only them: a line break or a tab there is part of the text, as in the
        // trim() of the other versions.
        QString semEspacosNasPontas(const QString& celula) {
            QStringView texto(celula);
            while (texto.startsWith(QLatin1Char(' '))) {
                texto = texto.sliced(1);
            }
            while (texto.endsWith(QLatin1Char(' '))) {
                texto.chop(1);
            }
            return texto.toString();
        }

        // The first term of the step, in the pasted order, that finds the row; -1: none.
        int primeiroTermoNaLinha(const QVariantList& valores, const QList<bool>& colNumerica,
                                 EtapaCompilada& etapa) {
            int primeiro = -1;
            const auto achou = [&etapa, &primeiro](int termo) {
                etapa.encontrado[termo] = true;
                primeiro = primeiro < 0 ? termo : std::min(primeiro, termo);
            };
            const int nCols = static_cast<int>(valores.size());
            const int nTermos = static_cast<int>(etapa.lista.termosOriginais.size());
            for (int c = 0; c < nCols; ++c) {
                const QVariant& v = valores.at(c);
                if (!v.isValid() || v.isNull() || v.typeId() == QMetaType::QByteArray) {
                    continue;
                }
                const QString textoCelula = v.toString();
                if (!etapa.opcoes.contem) {
                    const QString normTrim = normalizarTexto(semEspacosNasPontas(textoCelula));
                    const auto it = etapa.indiceExato.constFind(normTrim);
                    if (it != etapa.indiceExato.cend()) {
                        achou(it.value());
                    }
                    if (colNumerica.at(c) && !etapa.termosNumericos.isEmpty()) {
                        bool okNum = false;
                        const double valNum = v.toDouble(&okNum);
                        if (okNum && std::isfinite(valNum)) {
                            for (const auto& par : etapa.termosNumericos) {
                                if (par.second.contains(valNum)) {
                                    achou(par.first);
                                }
                            }
                        }
                    }
                } else {
                    const QString normFull = normalizarTexto(textoCelula);
                    for (int t = 0; t < nTermos; ++t) {
                        const QString& chave = etapa.lista.chavesNormalizadas.at(t);
                        if (chave.isEmpty()) {
                            if (etapa.lista.termosOriginais.at(t).isEmpty() &&
                                semEspacosNasPontas(normFull).isEmpty()) {
                                achou(t);
                            }
                            continue;
                        }
                        if (normFull.contains(chave)) {
                            achou(t);
                        }
                    }
                }
            }
            return primeiro;
        }

        // The first term of the last step that finds a row all the steps find; -1: one of them does not.
        int termoDaLinha(const QVariantList& valores, const QList<bool>& colNumerica,
                         QList<EtapaCompilada>& etapas) {
            int termo = -1;
            for (EtapaCompilada& etapa : etapas) {
                termo = primeiroTermoNaLinha(valores, colNumerica, etapa);
                if (termo < 0) {
                    break;
                }
            }
            return termo;
        }

        // The first rows of the result, in the order of the other versions: by the first term that finds the row, then as in
        // the table. A row of an earlier term takes the place of the last one, so the limit never hides it.
        class PrimeirasLinhas {
        public:
            explicit PrimeirasLinhas(int limite) : limite_(limite) {}

            void guardar(int termo, qint64 chave, QVariantList&& valores) {
                if (quantas_ == limite_) {
                    const auto ultimo = std::prev(porTermo_.end());
                    if (ultimo->first <= termo) {
                        return;
                    }
                    ultimo->second.removeLast();
                    if (ultimo->second.isEmpty()) {
                        porTermo_.erase(ultimo);
                    }
                    --quantas_;
                }
                porTermo_[termo].append({chave, std::move(valores)});
                ++quantas_;
            }

            void passarPara(ResultadoTabelaTermos& achada) {
                for (auto& [termo, linhas] : porTermo_) {
                    for (auto& [chave, valores] : linhas) {
                        achada.chavesEncontradas.insert(chave);
                        achada.pagina.chavesLinhas.append(chave);
                        achada.pagina.linhas.append(std::move(valores));
                    }
                }
            }

        private:
            std::map<int, QList<QPair<qint64, QVariantList>>> porTermo_;
            int limite_;
            int quantas_ = 0;
        };

        QVariantList lerLinha(const ICursorDados& cursor, int nCols) {
            QVariantList valores;
            valores.reserve(nCols);
            for (int c = 0; c < nCols; ++c) {
                valores.append(cursor.valor(c));
            }
            return valores;
        }

        class CursorTermos final : public ICursorDados {
        public:
            CursorTermos(std::unique_ptr<ICursorDados> origem, QList<EtapaCompilada> etapas, TokenCancelamento token)
                : origem_(std::move(origem)),
                  etapas_(std::move(etapas)),
                  token_(std::move(token)),
                  numericas_(origem_->colunasNumericas()) {}

            QStringList colunas() const override { return origem_->colunas(); }
            QList<bool> colunasNumericas() const override { return numericas_; }
            QStringList tiposDeclarados() const override { return origem_->tiposDeclarados(); }
            QString erro() const override { return cancelado_ ? t("error.export_cancelled") : origem_->erro(); }
            QVariant valor(int indiceColuna) const override { return linha_.value(indiceColuna); }

            bool proximo() override {
                while (origem_->proximo()) {
                    // The writer only sees the rows found: between two of them the cancel is checked here.
                    if ((lidas_++ & 0xFF) == 0 && token_.cancelado()) {
                        cancelado_ = true;
                        return false;
                    }
                    linha_ = lerLinha(*origem_, static_cast<int>(numericas_.size()));
                    if (termoDaLinha(linha_, numericas_, etapas_) >= 0) {
                        return true;
                    }
                }
                return false;
            }

        private:
            std::unique_ptr<ICursorDados> origem_;
            QList<EtapaCompilada> etapas_;
            TokenCancelamento token_;
            QList<bool> numericas_;
            QVariantList linha_;
            qint64 lidas_ = 0;
            bool cancelado_ = false;
        };

    } // namespace

    std::unique_ptr<ICursorDados> abrirCursorTermos(IMotorBanco& motor,
                                                    const QList<EtapaPesquisaTermos>& etapas,
                                                    const QString& tabela, const TokenCancelamento& token) {
        QList<EtapaCompilada> compiladas;
        for (const EtapaPesquisaTermos& etapa : etapas) {
            EtapaCompilada comp = compilarEtapa(etapa);
            if (!comp.lista.termosOriginais.isEmpty()) { // the same steps the search itself runs
                compiladas.append(std::move(comp));
            }
        }
        auto origem = motor.abrirCursorVarredura(tabela, nullptr);
        if (!origem) {
            return nullptr;
        }
        return std::make_unique<CursorTermos>(std::move(origem), std::move(compiladas), token);
    }

    ResultadoPesquisaTermos pesquisarEtapasTermos(IMotorBanco& catalogo,
                                                  const QList<EtapaPesquisaTermos>& etapas,
                                                  const QString& tabelaRestrita,
                                                  const std::function<bool()>& cancelado,
                                                  const std::function<void(int, int, const QString&)>& progresso) {
        ResultadoPesquisaTermos res;
        QList<EtapaCompilada> compiladas;
        compiladas.reserve(etapas.size());

        QSet<QString> vistosAtivos;
        int limitePorTabela = kLimiteLinhasTermosPadrao;
        bool limiteDefinido = false;
        for (const EtapaPesquisaTermos& etapa : etapas) {
            EtapaCompilada comp = compilarEtapa(etapa);
            res.repetidos += comp.lista.repetidos;
            if (comp.lista.termosOriginais.isEmpty()) {
                continue;
            }
            const int limEtapa = std::max(1, etapa.opcoes.limiteLinhasPorTabela);
            limitePorTabela = limiteDefinido ? std::min(limitePorTabela, limEtapa) : limEtapa;
            limiteDefinido = true;
            res.etapas.append(etapa);
            for (qsizetype i = 0; i < comp.lista.termosOriginais.size(); ++i) {
                const QString& orig = comp.lista.termosOriginais.at(i);
                const QString chave = chaveDedupeTermo(orig, comp.lista.chavesNormalizadas.at(i));
                if (!vistosAtivos.contains(chave)) {
                    vistosAtivos.insert(chave);
                    res.termosBuscados.append(orig);
                }
            }
            compiladas.append(std::move(comp));
        }
        if (compiladas.isEmpty()) {
            return res;
        }

        const auto entradas = catalogo.listarEntradas();
        if (!entradas) {
            res.avisos.append(catalogo.erro());
            res.tabelasDosAvisos.append(QString());
            res.naoEncontrados = res.termosBuscados;
            return res;
        }
        QStringList tabelasAlvo;
        QSet<QString> visoes;
        for (const EntradaCatalogo& e : *entradas) {
            tabelasAlvo.append(e.nome);
            if (e.visao) {
                visoes.insert(e.nome);
            }
        }
        if (!tabelaRestrita.isEmpty()) {
            tabelasAlvo = {tabelaRestrita};
        }

        const auto avisar = [&res](const QString& tabela, const QString& erro) {
            res.avisos.append(QStringLiteral("%1: %2").arg(tabela, erro));
            res.tabelasDosAvisos.append(tabela);
        };
        int numero = 0;
        for (const QString& nomeTabela : tabelasAlvo) {
            if (cancelado && cancelado()) {
                res.cancelado = true;
                break;
            }
            if (progresso) {
                progresso(++numero, static_cast<int>(tabelasAlvo.size()), nomeTabela);
            }
            QList<ColunaEsquema> esquema;
            auto cursor = catalogo.abrirCursorVarredura(nomeTabela, &esquema);
            if (!cursor) {
                avisar(nomeTabela, catalogo.erro());
                continue;
            }

            const QStringList nomesCol = cursor->colunas();
            const QList<bool> colNumerica = cursor->colunasNumericas();
            const int nCols = nomesCol.size();

            ResultadoTabelaTermos hitTabela;
            hitTabela.tabela = nomeTabela;
            hitTabela.pagina.tabela = nomeTabela;
            hitTabela.pagina.colunas = nomesCol;
            hitTabela.pagina.ehNumerica = colNumerica;
            hitTabela.pagina.tipos = cursor->tiposDeclarados();

            qint64 lidas = 0;
            PrimeirasLinhas primeiras(limitePorTabela);
            while (cursor->proximo()) {
                if ((lidas & 0xFF) == 0 && cancelado && cancelado()) {
                    res.cancelado = true;
                    break;
                }
                ++lidas;

                QVariantList valores = lerLinha(*cursor, nCols);
                if (const int termo = termoDaLinha(valores, colNumerica, compiladas); termo >= 0) {
                    ++hitTabela.linhasEncontradas;
                    // A view may come in another order the next time: there the mark follows the content, as in the Data tab.
                    const qint64 chave = visoes.contains(nomeTabela) ? chavePorConteudo(valores) : lidas;
                    primeiras.guardar(termo, chave, std::move(valores));
                }
            }
            hitTabela.truncado = hitTabela.linhasEncontradas > limitePorTabela;
            if (!cursor->erro().isEmpty()) {
                avisar(nomeTabela, cursor->erro());
                hitTabela.truncado = true; // the copy and the export read it again, and say what is wrong
            }
            if (res.cancelado) {
                break;
            }
            if (hitTabela.linhasEncontradas > 0) {
                primeiras.passarPara(hitTabela);
                hitTabela.pagina.totalFiltrado = hitTabela.linhasEncontradas;
                hitTabela.pagina.truncado = hitTabela.truncado;
                res.tabelas.append(std::move(hitTabela));
            }
        }

        QSet<QString> vistosFaltantes;
        for (const EtapaCompilada& etapa : compiladas) {
            for (qsizetype i = 0; i < etapa.lista.termosOriginais.size(); ++i) {
                if (!etapa.encontrado.at(i)) {
                    const QString& orig = etapa.lista.termosOriginais.at(i);
                    const QString chave =
                        chaveDedupeTermo(orig, etapa.lista.chavesNormalizadas.at(i));
                    if (!vistosFaltantes.contains(chave)) {
                        vistosFaltantes.insert(chave);
                        res.naoEncontrados.append(orig);
                    }
                }
            }
        }
        return res;
    }

    ResultadoPesquisaTermos pesquisarTermos(IMotorBanco& catalogo, const QString& textoTermos,
                                            const OpcoesTermos& opcoes,
                                            const QString& tabelaRestrita,
                                            const std::function<bool()>& cancelado) {
        return pesquisarEtapasTermos(catalogo, {{textoTermos, opcoes}}, tabelaRestrita, cancelado);
    }

    PaginaDados filtrarPaginaMarcada(const PaginaDados& pagina, const QSet<qint64>& marcas) {
        PaginaDados out;
        out.tabela = pagina.tabela;
        out.colunas = pagina.colunas;
        out.ehNumerica = pagina.ehNumerica;
        out.tipos = pagina.tipos;
        for (qsizetype r = 0; r < pagina.linhas.size(); ++r) {
            const qint64 chave = (r < pagina.chavesLinhas.size())
                                     ? pagina.chavesLinhas.at(r)
                                     : (pagina.deslocamento + r + 1);
            if (marcas.contains(chave)) {
                out.linhas.append(pagina.linhas.at(r));
                out.chavesLinhas.append(chave);
            }
        }
        out.totalFiltrado = out.linhas.size();
        out.truncado = false;
        return out;
    }

} // namespace mdb2sql
