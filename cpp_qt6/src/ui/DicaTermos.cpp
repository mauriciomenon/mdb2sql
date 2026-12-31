#include "ui/DicaTermos.h"

#include "ui/Tema.h"

#include <QEvent>
#include <QList>
#include <QPainter>
#include <QPlainTextEdit>
#include <QResizeEvent>
#include <QStringList>

#include <algorithm>

namespace mdb2sql {

    namespace {

        constexpr int kColunas = 3;
        constexpr int kMinimoExemplos = 2; // the third one only when it fits whole
        constexpr int kRespiroX = 13;      // padding and border of the fields
        constexpr int kRespiroY = 5;

        struct Bloco {
            QString regra;
            QList<QStringList> linhas;
            QList<int> colunas;
            int largura = 0;
        };

        Bloco montarBloco(bool contem, const QFontMetrics& metrica) {
            Bloco bloco;
            bloco.regra = contem ? QStringLiteral("Contém: a célula contém o termo")
                                 : QStringLiteral("Exato: a célula inteira é igual ao termo");
            bloco.colunas = QList<int>(kColunas, 0);
            for (const ExemploTermo& exemplo : kExemplosTermos) {
                if (exemplo.contem != contem) {
                    continue;
                }
                const QStringList linha = {exemplo.termo.toString(),
                                           QStringLiteral("encontra: %1").arg(exemplo.acha),
                                           QStringLiteral("não encontra: %1").arg(exemplo.naoAcha)};
                for (int c = 0; c < kColunas; ++c) {
                    bloco.colunas[c] = std::max(bloco.colunas.at(c), metrica.horizontalAdvance(linha.at(c)));
                }
                bloco.linhas.append(linha);
            }
            const int exemplos = bloco.colunas.at(0) + bloco.colunas.at(1) + bloco.colunas.at(2) +
                                 (kColunas - 1) * tema::espacoBarraFluxoH;
            bloco.largura = 2 * kRespiroX + std::max(metrica.horizontalAdvance(bloco.regra), exemplos);
            return bloco;
        }

    } // namespace

    DicaTermos::DicaTermos(QPlainTextEdit* editor) : QWidget(editor->viewport()) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        editor->viewport()->installEventFilter(this);
    }

    void DicaTermos::definirContem(bool contem) {
        contem_ = contem;
        update();
    }

    bool DicaTermos::eventFilter(QObject* /*alvo*/, QEvent* evento) {
        if (evento->type() == QEvent::Resize) {
            resize(static_cast<QResizeEvent*>(evento)->size());
        }
        return false;
    }

    void DicaTermos::paintEvent(QPaintEvent* /*evento*/) {
        const QFontMetrics metrica = fontMetrics();
        const Bloco primeiro = montarBloco(contem_, metrica);
        const Bloco segundo = montarBloco(!contem_, metrica);
        const int metade = (width() - tema::espacoGrupo) / 2;
        const bool cabemOsDois = primeiro.largura <= metade && segundo.largura <= metade;
        const int alturaLinha = metrica.height();
        const int cabem = (height() - 2 * kRespiroY) / alturaLinha - 1;
        const qsizetype exemplos = std::clamp(cabem, kMinimoExemplos, kExemplosPorModo);

        QPainter pintor(this);
        const bool escuro = palette().color(QPalette::Window).lightness() < 128;
        pintor.setPen(QColor(QLatin1StringView(tema::cores(escuro).hint)));
        const auto pintar = [&](const Bloco& bloco, int esquerda, int largura) {
            pintor.setClipRect(QRect(esquerda, 0, largura, height()).adjusted(kRespiroX, 0, -kRespiroX, 0));
            int base = kRespiroY + metrica.ascent();
            pintor.drawText(esquerda + kRespiroX, base, bloco.regra);
            for (const QStringList& linha : bloco.linhas.first(exemplos)) {
                base += alturaLinha;
                int x = esquerda + kRespiroX;
                for (int c = 0; c < kColunas; ++c) {
                    pintor.drawText(x, base, linha.at(c));
                    x += bloco.colunas.at(c) + tema::espacoBarraFluxoH;
                }
            }
        };
        if (cabemOsDois) {
            pintar(primeiro, 0, metade);
            pintar(segundo, metade + tema::espacoGrupo, metade);
        } else {
            pintar(primeiro, 0, width());
        }
    }

} // namespace mdb2sql
