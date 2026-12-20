#include "infra/PesquisaTermos.h"

#include <QHash>
#include <QLocale>
#include <QSet>
#include <QSqlQuery>
#include <QSqlRecord>

#include <algorithm>
#include <cmath>

namespace mdb2sql {

    namespace {

        constexpr double toleranciaNum = 1e-9;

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
            for (const double existente : lista) {
                if (std::abs(existente - valor) <= toleranciaNum) {
                    return;
                }
            }
            lista.append(valor);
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

    QString normalizarTexto(const QString& texto) {
        const QString decomp = texto.normalized(QString::NormalizationForm_D);
        QString out;
        out.reserve(decomp.size());
        for (const QChar ch : decomp) {
            if (ch.category() != QChar::Mark_NonSpacing &&
                ch.category() != QChar::Mark_SpacingCombining) {
                out.append(ch.toLower());
            }
        }
        return out;
    }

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

    ListaTermosParseada parsearListaTermos(const QString& texto, const OpcoesTermos& opcoes) {
        ListaTermosParseada out;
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
            if (vistos.contains(chave)) {
                ++out.repetidos;
                continue;
            }
            vistos.insert(chave);
            out.termosOriginais.append(limpo);
            out.chavesNormalizadas.append(chave);
        }
        return out;
    }

    ResultadoPesquisaTermos pesquisarTermos(CatalogoSqlite& catalogo, const QString& textoTermos,
                                            const OpcoesTermos& opcoes,
                                            const QString& tabelaRestrita,
                                            const std::function<bool()>& cancelado) {
        ResultadoPesquisaTermos res;
        const ListaTermosParseada lista = parsearListaTermos(textoTermos, opcoes);
        res.termosBuscados = lista.termosOriginais;
        res.repetidos = lista.repetidos;
        if (lista.termosOriginais.isEmpty()) {
            return res;
        }

        const qsizetype nTermos = lista.termosOriginais.size();
        QList<bool> encontrado(nTermos, false);

        // Precompute O(1) lookup structures for Exact mode and numeric terms.
        QHash<QString, int> indiceExato;
        QList<QPair<int, QList<double>>> termosNumericos;
        indiceExato.reserve(nTermos);
        for (int i = 0; i < static_cast<int>(nTermos); ++i) {
            // A non-empty term that folds to "" (e.g. a lone combining accent) must not match
            // every empty cell; only an explicitly kept blank line may match empty cells.
            const QString& chave = lista.chavesNormalizadas.at(i);
            if (!chave.isEmpty() || lista.termosOriginais.at(i).isEmpty()) {
                indiceExato.insert(chave, i);
            }
            const QList<double> nums = interpretarNumero(lista.termosOriginais.at(i));
            if (!nums.isEmpty()) {
                termosNumericos.append({i, nums});
            }
        }

        QStringList tabelasAlvo;
        if (!tabelaRestrita.isEmpty()) {
            tabelasAlvo.append(tabelaRestrita);
        } else {
            const auto entradas = catalogo.listarEntradas();
            if (!entradas) {
                res.avisos.append(catalogo.erro());
                res.naoEncontrados = lista.termosOriginais;
                return res;
            }
            for (const EntradaCatalogo& e : *entradas) {
                tabelasAlvo.append(e.nome);
            }
        }

        const int limitePorTabela = std::max(1, opcoes.limiteLinhasPorTabela);

        for (const QString& nomeTabela : tabelasAlvo) {
            if (cancelado && cancelado()) {
                res.cancelado = true;
                break;
            }
            QSqlQuery query;
            QList<ColunaEsquema> esquema;
            if (!catalogo.abrirVarreduraTabela(nomeTabela, query, &esquema)) {
                res.avisos.append(QStringLiteral("%1: %2").arg(nomeTabela, catalogo.erro()));
                continue;
            }

            const QSqlRecord rec = query.record();
            const int nCols = rec.count();
            QList<bool> colNumerica(nCols, false);
            QStringList nomesCol;
            nomesCol.reserve(nCols);
            for (int c = 0; c < nCols; ++c) {
                const QString nomeCol = rec.fieldName(c);
                nomesCol.append(nomeCol);
                for (const ColunaEsquema& e : esquema) {
                    if (e.nome == nomeCol) {
                        colNumerica[c] = e.ehNumerica;
                        break;
                    }
                }
            }

            ResultadoTabelaTermos hitTabela;
            hitTabela.tabela = nomeTabela;
            hitTabela.pagina.tabela = nomeTabela;
            hitTabela.pagina.colunas = nomesCol;
            hitTabela.pagina.ehNumerica = colNumerica;

            qint64 lidas = 0;
            while (query.next()) {
                if ((lidas & 0xFF) == 0 && cancelado && cancelado()) {
                    res.cancelado = true;
                    break;
                }
                ++lidas;

                bool linhaCasou = false;
                QVariantList valores;
                valores.reserve(nCols);
                for (int c = 0; c < nCols; ++c) {
                    const QVariant v = query.value(c);
                    valores.append(v);
                    if (!v.isValid() || v.isNull() || v.typeId() == QMetaType::QByteArray) {
                        continue;
                    }
                    const QString textoCelula = v.toString();

                    if (!opcoes.contem) {
                        const QString normTrim = normalizarTexto(textoCelula.trimmed());
                        const auto it = indiceExato.constFind(normTrim);
                        if (it != indiceExato.cend()) {
                            encontrado[it.value()] = true;
                            linhaCasou = true;
                        }
                        if (colNumerica.at(c) && !termosNumericos.isEmpty()) {
                            bool okNum = false;
                            const double valNum = v.toDouble(&okNum);
                            if (okNum && std::isfinite(valNum)) {
                                for (const auto& par : termosNumericos) {
                                    for (const double alvo : par.second) {
                                        if (std::abs(valNum - alvo) <= toleranciaNum) {
                                            encontrado[par.first] = true;
                                            linhaCasou = true;
                                            break;
                                        }
                                    }
                                }
                            }
                        }
                    } else {
                        const QString normFull = normalizarTexto(textoCelula);
                        for (int t = 0; t < static_cast<int>(nTermos); ++t) {
                            const QString& chave = lista.chavesNormalizadas.at(t);
                            if (chave.isEmpty()) {
                                // Only match empty cells if the user explicitly kept blank lines.
                                if (lista.termosOriginais.at(t).isEmpty() &&
                                    normFull.trimmed().isEmpty()) {
                                    encontrado[t] = true;
                                    linhaCasou = true;
                                }
                                continue;
                            }
                            if (normFull.contains(chave)) {
                                encontrado[t] = true;
                                linhaCasou = true;
                            }
                        }
                    }
                }

                if (linhaCasou) {
                    ++hitTabela.linhasEncontradas;
                    if (static_cast<int>(hitTabela.pagina.linhas.size()) < limitePorTabela) {
                        hitTabela.pagina.linhas.append(std::move(valores));
                    } else {
                        hitTabela.truncado = true;
                    }
                }
            }
            if (res.cancelado) {
                break;
            }
            if (hitTabela.linhasEncontradas > 0) {
                hitTabela.pagina.totalFiltrado = hitTabela.linhasEncontradas;
                hitTabela.pagina.truncado = hitTabela.truncado;
                res.tabelas.append(std::move(hitTabela));
            }
        }

        for (int i = 0; i < static_cast<int>(nTermos); ++i) {
            if (!encontrado.at(i)) {
                res.naoEncontrados.append(lista.termosOriginais.at(i));
            }
        }
        return res;
    }

} // namespace mdb2sql
