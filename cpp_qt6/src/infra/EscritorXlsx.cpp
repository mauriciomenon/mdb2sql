#include "infra/EscritorXlsx.h"

#include "dominio/Formatacao.h"

#include <QDate>
#include <QLocale>
#include <QRegularExpression>
#include <QTime>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace mdb2sql {

    namespace {

        constexpr QChar kBarraInvertida(char(0x5C));
        constexpr QChar kAspaSimples(char(0x27));
        constexpr QChar kAspaDupla(char(0x22));
        constexpr int kMaxDigitosExcel = 15;
        constexpr qlonglong kMaxInteiroExatoExcel = 9007199254740992LL; // 2^53 exact IEEE-754 double limit
        constexpr uint32_t kDosTimeFixo =
            (uint32_t(46) << 25) | (uint32_t(1) << 21) | (uint32_t(1) << 16); // 2026-01-01

        const std::array<uint32_t, 256>& tabelaCrc32() {
            static const std::array<uint32_t, 256> tab = [] {
                std::array<uint32_t, 256> t{};
                for (uint32_t i = 0; i < 256; ++i) {
                    uint32_t c = i;
                    for (int k = 0; k < 8; ++k) {
                        c = (c & 1U) ? (0xEDB88320U ^ (c >> 1U)) : (c >> 1U);
                    }
                    t[i] = c;
                }
                return t;
            }();
            return tab;
        }

        uint32_t calcularCrc32(const QByteArray& dados) {
            const auto& tab = tabelaCrc32();
            uint32_t crc = 0xFFFFFFFFU;
            const auto* ptr = reinterpret_cast<const uint8_t*>(dados.constData());
            for (qsizetype i = 0; i < dados.size(); ++i) {
                crc = tab[(crc ^ ptr[i]) & 0xFFU] ^ (crc >> 8U);
            }
            return crc ^ 0xFFFFFFFFU;
        }

        // Qt's qCompress returns [4B uncompressed size BE][2B zlib header][RAW DEFLATE][4B Adler-32].
        QByteArray comprimirRawDeflate(const QByteArray& dados) {
            const QByteArray zlib = qCompress(dados, 6);
            if (zlib.size() < 10) {
                return {};
            }
            return zlib.mid(6, zlib.size() - 10);
        }

        void appendLe16(QByteArray& out, uint16_t v) {
            out.append(char(v & 0xFFU));
            out.append(char((v >> 8U) & 0xFFU));
        }

        void appendLe32(QByteArray& out, uint32_t v) {
            out.append(char(v & 0xFFU));
            out.append(char((v >> 8U) & 0xFFU));
            out.append(char((v >> 16U) & 0xFFU));
            out.append(char((v >> 24U) & 0xFFU));
        }

        QString truncarUtf16Seguro(const QString& s, qsizetype maxUnidadesUtf16) {
            if (s.size() <= maxUnidadesUtf16) {
                return s;
            }
            qsizetype n = maxUnidadesUtf16;
            if (n > 0 && s.at(n - 1).isHighSurrogate()) {
                --n;
            }
            return s.left(n);
        }

        bool anexarEntidadeBasicaXml(QByteArray& out, QChar ch) {
            const ushort u = ch.unicode();
            if (u == '&') {
                out.append("&amp;");
                return true;
            }
            if (u == '<') {
                out.append("&lt;");
                return true;
            }
            if (u == '>') {
                out.append("&gt;");
                return true;
            }
            if (ch == kAspaDupla) {
                out.append("&quot;");
                return true;
            }
            return false;
        }

        void anexarTextoXmlXlsx(QByteArray& out, const QString& textoOriginal) {
            const QString texto = truncarUtf16Seguro(textoOriginal, kMaxUnidadesCelulaXlsx);
            for (qsizetype i = 0; i < texto.size(); ++i) {
                const QChar ch = texto.at(i);
                const ushort u = ch.unicode();
                if (anexarEntidadeBasicaXml(out, ch)) {
                    continue;
                }
                if (u == '_' && i + 6 < texto.size() && texto.at(i + 1) == QLatin1Char('x') &&
                    texto.at(i + 6) == QLatin1Char('_')) {
                    bool hex4 = true;
                    for (int k = 2; k <= 5; ++k) {
                        const ushort hc = texto.at(i + k).unicode();
                        const bool isHex = (hc >= '0' && hc <= '9') || (hc >= 'a' && hc <= 'f') ||
                                           (hc >= 'A' && hc <= 'F');
                        if (!isHex) {
                            hex4 = false;
                            break;
                        }
                    }
                    out.append(hex4 ? "_x005F_" : "_");
                } else if ((u < 0x20U && u != 0x09U && u != 0x0AU && u != 0x0DU) ||
                           u == 0xFFFEU || u == 0xFFFFU) {
                    const QByteArray hex =
                        QStringLiteral("_x%1_").arg(u, 4, 16, QLatin1Char('0')).toUpper().toUtf8();
                    out.append(hex);
                } else if (ch.isHighSurrogate() && i + 1 < texto.size() &&
                           texto.at(i + 1).isLowSurrogate()) {
                    out.append(texto.mid(i, 2).toUtf8());
                    ++i;
                } else if (ch.isSurrogate()) {
                    const QByteArray hex =
                        QStringLiteral("_x%1_").arg(u, 4, 16, QLatin1Char('0')).toUpper().toUtf8();
                    out.append(hex);
                } else {
                    out.append(QString(ch).toUtf8());
                }
            }
        }

        void anexarAtributoXml(QByteArray& out, const QString& texto) {
            for (qsizetype i = 0; i < texto.size(); ++i) {
                const QChar ch = texto.at(i);
                const ushort u = ch.unicode();
                if (anexarEntidadeBasicaXml(out, ch)) {
                    continue;
                }
                if ((u < 0x20U && u != 0x09U && u != 0x0AU && u != 0x0DU) || u == 0xFFFEU ||
                    u == 0xFFFFU) {
                    continue;
                }
                if (ch.isHighSurrogate() && i + 1 < texto.size() &&
                    texto.at(i + 1).isLowSurrogate()) {
                    out.append(texto.mid(i, 2).toUtf8());
                    ++i;
                } else if (ch.isSurrogate()) {
                    continue;
                } else {
                    out.append(QString(ch).toUtf8());
                }
            }
        }

        QString limparNomeBaseAba(const QString& bruto) {
            QString limpo;
            limpo.reserve(bruto.size());
            for (qsizetype i = 0; i < bruto.size(); ++i) {
                const QChar ch = bruto.at(i);
                const ushort u = ch.unicode();
                if (ch == kBarraInvertida || ch == QLatin1Char('/') || ch == QLatin1Char('?') ||
                    ch == QLatin1Char('*') || ch == QLatin1Char('[') || ch == QLatin1Char(']') ||
                    ch == QLatin1Char(':') || u < 0x20U || u == 0xFFFEU || u == 0xFFFFU) {
                    limpo.append(QLatin1Char('_'));
                } else if (ch.isHighSurrogate() && i + 1 < bruto.size() &&
                           bruto.at(i + 1).isLowSurrogate()) {
                    limpo.append(ch);
                    limpo.append(bruto.at(i + 1));
                    ++i;
                } else if (ch.isSurrogate()) {
                    limpo.append(QLatin1Char('_'));
                } else {
                    limpo.append(ch);
                }
            }
            while (limpo.startsWith(kAspaSimples)) {
                limpo.remove(0, 1);
            }
            while (limpo.endsWith(kAspaSimples)) {
                limpo.chop(1);
            }
            limpo = limpo.trimmed();
            return limpo.isEmpty() ? QStringLiteral("Sheet") : limpo;
        }

        void anexarCelulaNumericaXlsx(QByteArray& xml, const QByteArray& ref,
                                      const QByteArray& numTxt, int& larguraMaxCol) {
            larguraMaxCol = std::max(larguraMaxCol, static_cast<int>(numTxt.size()));
            xml.append(R"xml(<c r=")xml");
            xml.append(ref);
            xml.append(R"xml("><v>)xml");
            xml.append(numTxt);
            xml.append(R"xml(</v></c>)xml");
        }

        // The number of a cell when Excel keeps it exactly; none for the other values.
        std::optional<QByteArray> numeroExatoNoExcel(const QVariant& val) {
            switch (val.typeId()) {
                case QMetaType::Int:
                case QMetaType::LongLong: {
                    const qlonglong n = val.toLongLong();
                    const bool cabe = n >= -kMaxInteiroExatoExcel && n <= kMaxInteiroExatoExcel;
                    return cabe ? std::optional(QByteArray::number(n)) : std::nullopt;
                }
                case QMetaType::UInt:
                case QMetaType::ULongLong: {
                    const qulonglong u = val.toULongLong();
                    const bool cabe = u <= static_cast<qulonglong>(kMaxInteiroExatoExcel);
                    return cabe ? std::optional(QByteArray::number(u)) : std::nullopt;
                }
                case QMetaType::Double:
                case QMetaType::Float: {
                    const double d = val.toDouble();
                    return std::isfinite(d)
                               ? std::optional(QLocale::c().toString(d, 'g', QLocale::FloatingPointShortest).toLatin1())
                               : std::nullopt;
                }
                default:
                    return std::nullopt;
            }
        }

        // False when the text is longer than Excel keeps in a cell (it goes cut).
        bool anexarCelulaTextoXlsx(QByteArray& xml, const QByteArray& ref, const QString& txt, int& larguraMaxCol) {
            const int compVisivel = std::min<int>(static_cast<int>(txt.size()), kMaxLarguraColunaXlsx);
            larguraMaxCol = std::max(larguraMaxCol, compVisivel);
            static const QRegularExpression reEspaco(QStringLiteral(R"(^\s|\s$|[\n\r\t])"));
            xml.append(R"xml(<c r=")xml");
            xml.append(ref);
            xml.append(R"xml(" t="inlineStr"><is><t)xml");
            if (txt.contains(reEspaco)) {
                xml.append(R"xml( xml:space="preserve")xml");
            }
            xml.append(">");
            anexarTextoXmlXlsx(xml, txt);
            xml.append(R"xml(</t></is></c>)xml");
            return txt.size() <= kMaxUnidadesCelulaXlsx;
        }

        // An exact DECIMAL arrives as text; Excel keeps 15 digits, so a longer one stays text.
        bool ehDecimalQueCabeNoExcel(const QString& texto) {
            static const QRegularExpression re(QStringLiteral(R"(^-?0*(\d*)(?:\.(\d*?)0*)?$)"));
            const QRegularExpressionMatch m = re.match(texto);
            return m.hasMatch() && !texto.isEmpty() && texto.back().isDigit() &&
                   m.captured(1).size() + m.captured(2).size() <= kMaxDigitosExcel;
        }

    } // namespace

    bool anexarCelulaXlsx(QByteArray& xml, int colIdx, int row1Based, const QVariant& val,
                          FormatoColunaXlsx formato, int& larguraMaxCol) {
        if (!val.isValid() || val.isNull()) {
            return true;
        }
        const QByteArray ref = letrasColunaExcel(colIdx) + QByteArray::number(row1Based);

        if (val.typeId() == QMetaType::Bool) {
            larguraMaxCol = std::max(larguraMaxCol, 5);
            xml.append(R"xml(<c r=")xml");
            xml.append(ref);
            xml.append(R"xml(" t="b"><v>)xml");
            xml.append(val.toBool() ? "1" : "0");
            xml.append(R"xml(</v></c>)xml");
            return true;
        }

        if (const auto numero = numeroExatoNoExcel(val)) {
            anexarCelulaNumericaXlsx(xml, ref, *numero, larguraMaxCol);
            return true;
        }

        const QString txt = val.typeId() == QMetaType::QByteArray ? textoDeBytes(val.toByteArray()) : val.toString();
        if (formato.numerica && ehDecimalQueCabeNoExcel(txt)) {
            anexarCelulaNumericaXlsx(xml, ref, txt.toLatin1(), larguraMaxCol);
            return true;
        }

        if (const auto dataExcel = formato.data ? converterDataSerialExcel(txt) : std::nullopt) {
            larguraMaxCol = std::max(larguraMaxCol, dataExcel->temHora ? 19 : 10);
            xml.append(R"xml(<c r=")xml");
            xml.append(ref);
            xml.append(dataExcel->temHora ? R"xml(" s="3"><v>)xml" : R"xml(" s="2"><v>)xml");
            xml.append(QByteArray::number(dataExcel->serial, 'g', 17));
            xml.append(R"xml(</v></c>)xml");
            return true;
        }

        return anexarCelulaTextoXlsx(xml, ref, txt, larguraMaxCol);
    }

    namespace {

        QByteArray montarXmlPlanilhaCabecalho(const QStringList& colunas,
                                              const QList<int>& largurasCols) {
            QByteArray xml;
            xml.reserve(1024);
            xml.append(R"xml(<?xml version="1.0" encoding="UTF-8" standalone="yes"?><worksheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><sheetViews><sheetView workbookViewId="0">)xml");
            if (!colunas.isEmpty()) {
                xml.append(R"xml(<pane ySplit="1" topLeftCell="A2" activePane="bottomLeft" state="frozen"/>)xml");
            }
            xml.append(R"xml(</sheetView></sheetViews>)xml");
            if (!colunas.isEmpty()) {
                xml.append("<cols>");
                for (qsizetype c = 0; c < colunas.size(); ++c) {
                    const int w =
                        std::clamp(largurasCols.value(c, 8) + 2, 6, kMaxLarguraColunaXlsx + 2);
                    xml.append(R"xml(<col min=")xml");
                    xml.append(QByteArray::number(c + 1));
                    xml.append(R"xml(" max=")xml");
                    xml.append(QByteArray::number(c + 1));
                    xml.append(R"xml(" width=")xml");
                    xml.append(QByteArray::number(w));
                    xml.append(R"xml(" customWidth="1"/>)xml");
                }
                xml.append("</cols>");
            }
            xml.append("<sheetData>");
            if (!colunas.isEmpty()) {
                xml.append(R"xml(<row r="1">)xml");
                for (qsizetype c = 0; c < colunas.size(); ++c) {
                    xml.append(R"xml(<c r=")xml");
                    xml.append(letrasColunaExcel(static_cast<int>(c)));
                    xml.append(R"xml(1" s="1" t="inlineStr"><is><t xml:space="preserve">)xml");
                    anexarTextoXmlXlsx(xml, colunas.at(c));
                    xml.append(R"xml(</t></is></c>)xml");
                }
                xml.append("</row>");
            }
            return xml;
        }

    } // namespace

    QString nomeAbaXlsxUnico(const QString& tabela, int parte, QSet<QString>& usados) {
        const QString base = limparNomeBaseAba(tabela);
        const QString sufixoParte =
            (parte > 1) ? QStringLiteral(" (%1)").arg(parte) : QString();

        auto montarCandidato = [&](const QString& sufixoColisao) {
            const qsizetype reserva = sufixoParte.size() + sufixoColisao.size();
            const qsizetype maxBase = std::max<qsizetype>(1, kMaxUnidadesNomeAbaXlsx - reserva);
            QString tronco = truncarUtf16Seguro(base, maxBase);
            while (tronco.endsWith(kAspaSimples)) {
                tronco.chop(1);
            }
            if (tronco.isEmpty()) {
                tronco = QStringLiteral("_");
            }
            return tronco + sufixoParte + sufixoColisao;
        };

        auto ocupado = [&](const QString& cand) {
            const QString key = cand.toLower();
            return key == QLatin1StringView("history") || usados.contains(key);
        };

        QString cand = montarCandidato(QString());
        int tentativa = 2;
        while (ocupado(cand)) {
            cand = montarCandidato(QStringLiteral("~%1").arg(tentativa));
            ++tentativa;
        }
        usados.insert(cand.toLower());
        return cand;
    }

    QByteArray letrasColunaExcel(int indiceZeroBased) {
        QByteArray letras;
        int n = std::max(0, indiceZeroBased);
        for (;;) {
            letras.prepend(char('A' + (n % 26)));
            n = (n / 26) - 1;
            if (n < 0) {
                break;
            }
        }
        return letras;
    }

    std::optional<SerialDataExcel> converterDataSerialExcel(const QString& texto) {
        if (texto.size() < 10 || texto.size() > 32) {
            return std::nullopt;
        }
        if (texto.at(4) != QLatin1Char('-') || texto.at(7) != QLatin1Char('-')) {
            return std::nullopt;
        }
        const QDate data = QDate::fromString(texto.left(10), QStringLiteral("yyyy-MM-dd"));
        static const QDate kMinExcel(1900, 3, 1);
        static const QDate kEpocaExcel(1899, 12, 30);
        if (!data.isValid() || data < kMinExcel || data.year() > 9999) {
            return std::nullopt;
        }
        const double dias = static_cast<double>(kEpocaExcel.daysTo(data));
        if (texto.size() == 10) {
            return SerialDataExcel{dias, false};
        }
        if (texto.size() < 19 || texto.at(10) != QLatin1Char(' ') ||
            texto.at(13) != QLatin1Char(':') || texto.at(16) != QLatin1Char(':')) {
            return std::nullopt;
        }
        bool okH = false;
        bool okM = false;
        bool okS = false;
        const int hh = texto.mid(11, 2).toInt(&okH);
        const int mm = texto.mid(14, 2).toInt(&okM);
        const double ss = QLocale::c().toDouble(texto.mid(17), &okS);
        if (!okH || !okM || !okS || hh < 0 || hh > 23 || mm < 0 || mm > 59 || ss < 0.0 ||
            ss >= 60.0) {
            return std::nullopt;
        }
        const double fracao = (hh * 3600.0 + mm * 60.0 + ss) / 86400.0;
        return SerialDataExcel{dias + fracao, true};
    }

    EscritorXlsx::EscritorXlsx() = default;

    EscritorXlsx::~EscritorXlsx() {
        if (aberto_ && !finalizado_) {
            arquivo_.cancelWriting();
        }
    }

    bool EscritorXlsx::abrir(const QString& caminhoDestino, QString* erroOut) {
        arquivo_.setFileName(caminhoDestino);
        if (!arquivo_.open(QIODevice::WriteOnly)) {
            if (erroOut) {
                *erroOut = arquivo_.errorString();
            }
            return false;
        }
        posAtual_ = 0;
        entradasZip_.clear();
        nomesAbas_.clear();
        abasUsadasLower_.clear();
        celulasCortadas_ = 0;
        aberto_ = true;
        finalizado_ = false;
        return true;
    }

    bool EscritorXlsx::escreverCursor(const QString& nomeBaseAba, ICursorDados& cursor,
                                      const TokenCancelamento& token, QString* erroOut) {
        if (!aberto_) {
            if (erroOut) {
                *erroOut = QStringLiteral("Arquivo XLSX não está aberto.");
            }
            return false;
        }
        const QStringList colunas = cursor.colunas();
        const QList<bool> numericas = cursor.colunasNumericas();
        const QStringList tipos = cursor.tiposDeclarados();
        QList<FormatoColunaXlsx> formatos;
        for (qsizetype c = 0; c < colunas.size(); ++c) {
            const QString tipo = tipos.value(c).trimmed().toUpper();
            formatos.append({numericas.value(c),
                             tipo.isEmpty() || tipo.contains(QLatin1StringView("DATE")) ||
                                 tipo.contains(QLatin1StringView("TIMESTAMP"))});
        }
        if (colunas.size() > kMaxColunasXlsx) {
            if (erroOut) {
                *erroOut = QStringLiteral("Tabela excede o limite de %1 colunas do Excel.")
                               .arg(kMaxColunasXlsx);
            }
            return false;
        }

        if (token.cancelado()) {
            if (erroOut) {
                *erroOut = kExportacaoCancelada.toString();
            }
            return false;
        }

        int parte = 1;
        bool escreveuAlguma = false;
        bool temPendente = cursor.proximo();
        if (!cursor.erro().isEmpty()) {
            if (erroOut) {
                *erroOut = cursor.erro();
            }
            return false;
        }

        while (temPendente || !escreveuAlguma) {
            escreveuAlguma = true;
            const int indiceAba1Based = static_cast<int>(nomesAbas_.size()) + 1;
            const int parteAtual = parte;
            ++parte;

            QList<int> larguras(colunas.size(), 8);
            for (qsizetype c = 0; c < colunas.size(); ++c) {
                larguras[c] = std::min<int>(static_cast<int>(colunas.at(c).size()),
                                            kMaxLarguraColunaXlsx);
            }

            QByteArray corpoLinhas;
            corpoLinhas.reserve(64 * 1024);
            int linhasNaAba = 0;
            while (temPendente && linhasNaAba < kMaxLinhasDadosXlsx) {
                if ((linhasNaAba & 0xFF) == 0 && token.cancelado()) {
                    if (erroOut) {
                        *erroOut = kExportacaoCancelada.toString();
                    }
                    return false;
                }
                const int rowExcel = linhasNaAba + 2;
                corpoLinhas.append(R"xml(<row r=")xml");
                corpoLinhas.append(QByteArray::number(rowExcel));
                corpoLinhas.append(R"xml(">)xml");
                for (qsizetype c = 0; c < colunas.size(); ++c) {
                    if (!anexarCelulaXlsx(corpoLinhas, static_cast<int>(c), rowExcel,
                                          cursor.valor(static_cast<int>(c)), formatos.at(c),
                                          larguras[c])) {
                        ++celulasCortadas_;
                    }
                }
                corpoLinhas.append("</row>");
                ++linhasNaAba;

                temPendente = cursor.proximo();
                if (!cursor.erro().isEmpty()) {
                    if (erroOut) {
                        *erroOut = cursor.erro();
                    }
                    return false;
                }
            }

            QByteArray xmlCompleto = montarXmlPlanilhaCabecalho(colunas, larguras);
            xmlCompleto.append(corpoLinhas);
            corpoLinhas.clear();
            corpoLinhas.squeeze();
            xmlCompleto.append("</sheetData></worksheet>");

            const QByteArray caminhoInterno =
                QByteArray("xl/worksheets/sheet") + QByteArray::number(indiceAba1Based) + ".xml";
            if (!gravarEntradaZip(caminhoInterno, xmlCompleto, erroOut)) {
                return false;
            }
            const QString nomeAba =
                nomeAbaXlsxUnico(nomeBaseAba, parteAtual, abasUsadasLower_);
            nomesAbas_.append(nomeAba);
        }
        return true;
    }

    bool EscritorXlsx::escreverPagina(const QString& nomeBaseAba, const PaginaDados& pagina,
                                      const TokenCancelamento& token, QString* erroOut) {
        CursorPaginaDados cur(pagina);
        return escreverCursor(nomeBaseAba, cur, token, erroOut);
    }

    bool EscritorXlsx::gravarEntradaZip(const QByteArray& nomeInterno,
                                        const QByteArray& conteudoBruto, QString* erroOut) {
        constexpr uint64_t kMaxZip32 = (std::numeric_limits<uint32_t>::max)();
        constexpr qsizetype kMaxEntradasZip32 = (std::numeric_limits<uint16_t>::max)();
        if (entradasZip_.size() >= kMaxEntradasZip32 || posAtual_ > kMaxZip32 ||
            static_cast<uint64_t>(conteudoBruto.size()) > kMaxZip32) {
            if (erroOut) {
                *erroOut = QStringLiteral("Arquivo XLSX excede o limite do formato ZIP32.");
            }
            return false;
        }
        const QByteArray comprimido = comprimirRawDeflate(conteudoBruto);
        if (comprimido.isEmpty()) {
            if (erroOut) {
                *erroOut = QStringLiteral("Falha ao comprimir entrada XLSX.");
            }
            return false;
        }
        if (static_cast<uint64_t>(comprimido.size()) > kMaxZip32) {
            if (erroOut) {
                *erroOut = QStringLiteral("Entrada comprimida XLSX excede o limite ZIP32.");
            }
            return false;
        }
        const uint32_t crc = calcularCrc32(conteudoBruto);
        const auto csize = static_cast<uint32_t>(comprimido.size());
        const auto usize = static_cast<uint32_t>(conteudoBruto.size());

        QByteArray localHdr;
        localHdr.reserve(30 + nomeInterno.size());
        appendLe32(localHdr, 0x04034B50U);
        appendLe16(localHdr, 20);
        appendLe16(localHdr, 0x0800U);
        appendLe16(localHdr, 8);
        appendLe32(localHdr, kDosTimeFixo);
        appendLe32(localHdr, crc);
        appendLe32(localHdr, csize);
        appendLe32(localHdr, usize);
        appendLe16(localHdr, static_cast<uint16_t>(nomeInterno.size()));
        appendLe16(localHdr, 0);
        localHdr.append(nomeInterno);

        const uint64_t offsetEntrada = posAtual_;
        if (posAtual_ + static_cast<uint64_t>(localHdr.size() + comprimido.size()) > kMaxZip32) {
            if (erroOut) {
                *erroOut = QStringLiteral("Arquivo XLSX excede o limite de 4 GiB do formato ZIP32.");
            }
            return false;
        }
        if (arquivo_.write(localHdr) != localHdr.size() ||
            arquivo_.write(comprimido) != comprimido.size()) {
            if (erroOut) {
                *erroOut = arquivo_.errorString();
            }
            return false;
        }
        posAtual_ += static_cast<uint64_t>(localHdr.size() + comprimido.size());
        entradasZip_.append({nomeInterno, offsetEntrada, crc, csize, usize});
        return true;
    }

    bool EscritorXlsx::finalizar(QString* erroOut) {
        if (!aberto_) {
            if (erroOut) {
                *erroOut = QStringLiteral("Arquivo XLSX não está aberto.");
            }
            return false;
        }
        if (nomesAbas_.isEmpty()) {
            PaginaDados vazia;
            if (!escreverPagina(QStringLiteral("Sheet1"), vazia, {}, erroOut)) {
                return false;
            }
        }

        QByteArray contentTypes(
            R"xml(<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/xl/workbook.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml"/><Override PartName="/xl/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml"/>)xml");
        for (int i = 0; i < nomesAbas_.size(); ++i) {
            contentTypes.append(R"xml(<Override PartName="/xl/worksheets/sheet)xml");
            contentTypes.append(QByteArray::number(i + 1));
            contentTypes.append(
                R"xml(.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml"/>)xml");
        }
        contentTypes.append("</Types>");
        if (!gravarEntradaZip("[Content_Types].xml", contentTypes, erroOut)) {
            return false;
        }

        const QByteArray rootRels(
            R"xml(<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="xl/workbook.xml"/></Relationships>)xml");
        if (!gravarEntradaZip("_rels/.rels", rootRels, erroOut)) {
            return false;
        }

        QByteArray workbook(
            R"xml(<?xml version="1.0" encoding="UTF-8" standalone="yes"?><workbook xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"><sheets>)xml");
        for (int i = 0; i < nomesAbas_.size(); ++i) {
            workbook.append(R"xml(<sheet name=")xml");
            anexarAtributoXml(workbook, nomesAbas_.at(i));
            workbook.append(R"xml(" sheetId=")xml");
            workbook.append(QByteArray::number(i + 1));
            workbook.append(R"xml(" r:id="rId)xml");
            workbook.append(QByteArray::number(i + 1));
            workbook.append(R"xml("/>)xml");
        }
        workbook.append("</sheets></workbook>");
        if (!gravarEntradaZip("xl/workbook.xml", workbook, erroOut)) {
            return false;
        }

        QByteArray wbRels(
            R"xml(<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)xml");
        for (int i = 0; i < nomesAbas_.size(); ++i) {
            wbRels.append(R"xml(<Relationship Id="rId)xml");
            wbRels.append(QByteArray::number(i + 1));
            wbRels.append(
                R"xml(" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet" Target="worksheets/sheet)xml");
            wbRels.append(QByteArray::number(i + 1));
            wbRels.append(R"xml(.xml"/>)xml");
        }
        wbRels.append(R"xml(<Relationship Id="rId)xml");
        wbRels.append(QByteArray::number(nomesAbas_.size() + 1));
        wbRels.append(
            R"xml(" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles" Target="styles.xml"/></Relationships>)xml");
        if (!gravarEntradaZip("xl/_rels/workbook.xml.rels", wbRels, erroOut)) {
            return false;
        }

        const QByteArray styles(
            R"xml(<?xml version="1.0" encoding="UTF-8" standalone="yes"?><styleSheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><numFmts count="2"><numFmt numFmtId="164" formatCode="yyyy-mm-dd"/><numFmt numFmtId="165" formatCode="yyyy-mm-dd hh:mm:ss"/></numFmts><fonts count="2"><font><sz val="11"/><name val="Calibri"/></font><font><b/><sz val="11"/><name val="Calibri"/></font></fonts><fills count="2"><fill><patternFill patternType="none"/></fill><fill><patternFill patternType="gray125"/></fill></fills><borders count="1"><border><left/><right/><top/><bottom/><diagonal/></border></borders><cellStyleXfs count="1"><xf numFmtId="0" fontId="0" fillId="0" borderId="0"/></cellStyleXfs><cellXfs count="4"><xf numFmtId="0" fontId="0" fillId="0" borderId="0" xfId="0"/><xf numFmtId="0" fontId="1" fillId="0" borderId="0" xfId="0" applyFont="1"/><xf numFmtId="164" fontId="0" fillId="0" borderId="0" xfId="0" applyNumberFormat="1"/><xf numFmtId="165" fontId="0" fillId="0" borderId="0" xfId="0" applyNumberFormat="1"/></cellXfs></styleSheet>)xml");
        if (!gravarEntradaZip("xl/styles.xml", styles, erroOut)) {
            return false;
        }

        const uint64_t cdInicio = posAtual_;
        if (cdInicio > (std::numeric_limits<uint32_t>::max)() ||
            entradasZip_.size() > (std::numeric_limits<uint16_t>::max)()) {
            if (erroOut) {
                *erroOut = QStringLiteral("Diretório central XLSX excede o limite ZIP32.");
            }
            aberto_ = false;
            return false;
        }
        QByteArray cd;
        cd.reserve(entradasZip_.size() * 64);
        for (const EntradaZip& e : entradasZip_) {
            appendLe32(cd, 0x02014B50U);
            appendLe16(cd, 20);
            appendLe16(cd, 20);
            appendLe16(cd, 0x0800U);
            appendLe16(cd, 8);
            appendLe32(cd, kDosTimeFixo);
            appendLe32(cd, e.crc32);
            appendLe32(cd, e.tamanhoComprimido);
            appendLe32(cd, e.tamanhoOriginal);
            appendLe16(cd, static_cast<uint16_t>(e.nomeUtf8.size()));
            appendLe16(cd, 0);
            appendLe16(cd, 0);
            appendLe16(cd, 0);
            appendLe16(cd, 0);
            appendLe32(cd, 0);
            appendLe32(cd, static_cast<uint32_t>(e.offsetLocal));
            cd.append(e.nomeUtf8);
        }

        const auto cdTamanho = static_cast<uint32_t>(cd.size());
        appendLe32(cd, 0x06054B50U);
        appendLe16(cd, 0);
        appendLe16(cd, 0);
        appendLe16(cd, static_cast<uint16_t>(entradasZip_.size()));
        appendLe16(cd, static_cast<uint16_t>(entradasZip_.size()));
        appendLe32(cd, cdTamanho);
        appendLe32(cd, static_cast<uint32_t>(cdInicio));
        appendLe16(cd, 0);

        if (arquivo_.write(cd) != cd.size() || !arquivo_.commit()) {
            if (erroOut) {
                *erroOut = arquivo_.errorString();
            }
            aberto_ = false;
            return false;
        }
        finalizado_ = true;
        aberto_ = false;
        if (erroOut && celulasCortadas_ > 0) {
            *erroOut = QStringLiteral("%1 texto(s) cortado(s) em %2 caracteres, o limite de uma "
                                      "c\u00E9lula do Excel")
                           .arg(celulasCortadas_)
                           .arg(kMaxUnidadesCelulaXlsx);
        }
        return true;
    }

    void EscritorXlsx::cancelar() {
        if (aberto_ && !finalizado_) {
            arquivo_.cancelWriting();
        }
        aberto_ = false;
    }

} // namespace mdb2sql
