#include "infra/Exportador.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSqlError>
#include <QSqlQuery>

namespace mdb2sql {

    namespace {

        constexpr qint64 tamanhoBlocoCopia = 256 * 1024;

        QString normalizarCaminho(const QString& caminho) {
            const QFileInfo info(caminho);
            QString canon = info.canonicalFilePath();
            if (canon.isEmpty()) {
                canon = QDir::cleanPath(info.absoluteFilePath());
            }
            return canon;
        }

        QString formatarCelulaCsv(const QVariant& v) {
            if (!v.isValid() || v.isNull()) {
                return {};
            }
            if (v.typeId() == QMetaType::QByteArray) {
                return QString::fromLatin1(v.toByteArray().toHex());
            }
            return formatarEscalarSqlite(v);
        }

        QByteArray escaparCampoCsv(const QString& valor, QChar sep) {
            const bool precisaAspas = valor.contains(sep) || valor.contains(QLatin1Char('"')) ||
                                      valor.contains(QLatin1Char('\n')) ||
                                      valor.contains(QLatin1Char('\r'));
            if (!precisaAspas) {
                return valor.toUtf8();
            }
            QString s = valor;
            s.replace(QLatin1Char('"'), QStringLiteral("\"\""));
            return (QLatin1Char('"') + s + QLatin1Char('"')).toUtf8();
        }

        bool escreverBytes(QSaveFile& arquivo, const QByteArray& dados, QString* erro) {
            if (arquivo.write(dados) != dados.size()) {
                if (erro) {
                    *erro = arquivo.errorString();
                }
                return false;
            }
            return true;
        }

        bool escreverCabecalhoCsv(QSaveFile& arquivo, const QStringList& colunas, QChar sep,
                                  bool comBom, QString* erro) {
            if (comBom) {
                const QByteArray bom("\xEF\xBB\xBF", 3);
                if (!escreverBytes(arquivo, bom, erro)) {
                    return false;
                }
            }
            const QByteArray sepBytes = QString(sep).toUtf8();
            for (qsizetype i = 0; i < colunas.size(); ++i) {
                if (i > 0 && !escreverBytes(arquivo, sepBytes, erro)) {
                    return false;
                }
                if (!escreverBytes(arquivo, escaparCampoCsv(colunas.at(i), sep), erro)) {
                    return false;
                }
            }
            return escreverBytes(arquivo, QByteArrayLiteral("\r\n"), erro);
        }

        // Writes one CSV record; `valorCelula(c)` returns the raw QVariant of column c.
        template <typename ValorCelula>
        bool escreverLinhaCsv(QSaveFile& arquivo, qsizetype nCols, ValorCelula valorCelula,
                              QChar sep, QString* erro) {
            const QByteArray sepBytes = QString(sep).toUtf8();
            for (qsizetype c = 0; c < nCols; ++c) {
                if (c > 0 && !escreverBytes(arquivo, sepBytes, erro)) {
                    return false;
                }
                if (!escreverBytes(arquivo, escaparCampoCsv(formatarCelulaCsv(valorCelula(c)), sep),
                                   erro)) {
                    return false;
                }
            }
            return escreverBytes(arquivo, QByteArrayLiteral("\r\n"), erro);
        }

        bool abrirArquivoCsv(QSaveFile& arquivo, const QStringList& colunas, QChar sep,
                             bool comBom, QString* erro) {
            if (!arquivo.open(QIODevice::WriteOnly)) {
                if (erro) {
                    *erro = arquivo.errorString();
                }
                return false;
            }
            if (!escreverCabecalhoCsv(arquivo, colunas, sep, comBom, erro)) {
                arquivo.cancelWriting();
                return false;
            }
            return true;
        }

        bool confirmarArquivo(QSaveFile& arquivo, QString* erro) {
            if (!arquivo.commit()) {
                if (erro) {
                    *erro = arquivo.errorString();
                }
                return false;
            }
            return true;
        }

        bool gravarQueryComoCsv(QSqlQuery& query, const QStringList& colunas,
                                const QString& destino, QChar sep, bool comBom, QString* erro) {
            QSaveFile arquivo(destino);
            if (!abrirArquivoCsv(arquivo, colunas, sep, comBom, erro)) {
                return false;
            }
            const auto valor = [&query](qsizetype c) { return query.value(static_cast<int>(c)); };
            while (query.next()) {
                if (!escreverLinhaCsv(arquivo, colunas.size(), valor, sep, erro)) {
                    arquivo.cancelWriting();
                    return false;
                }
            }
            if (query.lastError().isValid()) {
                if (erro) {
                    *erro = query.lastError().text();
                }
                arquivo.cancelWriting();
                return false;
            }
            query.finish();
            return confirmarArquivo(arquivo, erro);
        }

    } // namespace

    bool mesmoCaminho(const QString& a, const QString& b) {
        if (a.isEmpty() || b.isEmpty()) {
            return false;
        }
        const QString na = normalizarCaminho(a);
        const QString nb = normalizarCaminho(b);
#ifdef Q_OS_WIN
        return na.compare(nb, Qt::CaseInsensitive) == 0;
#else
        return na == nb;
#endif
    }

    bool exportarConsultaCsv(CatalogoSqlite& catalogo, const ConsultaPagina& req,
                             const QString& destino, QChar separador, bool comBom, QString* erro) {
        QSqlQuery query;
        QStringList colunas;
        if (!catalogo.abrirConsultaStreaming(req, query, &colunas)) {
            if (erro) {
                *erro = catalogo.erro();
            }
            return false;
        }
        return gravarQueryComoCsv(query, colunas, destino, separador, comBom, erro);
    }

    bool exportarSqlCsv(CatalogoSqlite& catalogo, const QString& sql, const QString& destino,
                        QChar separador, bool comBom, QString* erro) {
        QSqlQuery query;
        QStringList colunas;
        if (!catalogo.abrirSqlStreaming(sql, query, &colunas)) {
            if (erro) {
                *erro = catalogo.erro();
            }
            return false;
        }
        return gravarQueryComoCsv(query, colunas, destino, separador, comBom, erro);
    }

    bool exportarPaginaCsv(const PaginaDados& pagina, const QString& destino, QChar separador,
                           bool comBom, QString* erro) {
        QSaveFile arquivo(destino);
        if (!abrirArquivoCsv(arquivo, pagina.colunas, separador, comBom, erro)) {
            return false;
        }
        const qsizetype nCols = pagina.colunas.size();
        for (const QVariantList& linha : pagina.linhas) {
            const auto valor = [&linha](qsizetype c) {
                return c < linha.size() ? linha.at(c) : QVariant();
            };
            if (!escreverLinhaCsv(arquivo, nCols, valor, separador, erro)) {
                arquivo.cancelWriting();
                return false;
            }
        }
        return confirmarArquivo(arquivo, erro);
    }

    bool salvarCopiaSqlite(const QString& origem, const QString& destino, QString* erro) {
        if (origem.isEmpty() || !QFileInfo::exists(origem)) {
            if (erro) {
                *erro = QStringLiteral("Arquivo de origem nao encontrado.");
            }
            return false;
        }
        if (mesmoCaminho(origem, destino)) {
            if (erro) {
                *erro = QStringLiteral("Nao e possivel sobrescrever o arquivo atualmente aberto.");
            }
            return false;
        }
        QFile in(origem);
        if (!in.open(QIODevice::ReadOnly)) {
            if (erro) {
                *erro = in.errorString();
            }
            return false;
        }
        QSaveFile out(destino);
        if (!out.open(QIODevice::WriteOnly)) {
            if (erro) {
                *erro = out.errorString();
            }
            return false;
        }
        while (!in.atEnd()) {
            const QByteArray bloco = in.read(tamanhoBlocoCopia);
            if (bloco.isEmpty() && in.error() != QFileDevice::NoError) {
                if (erro) {
                    *erro = in.errorString();
                }
                out.cancelWriting();
                return false;
            }
            if (!bloco.isEmpty() && !escreverBytes(out, bloco, erro)) {
                out.cancelWriting();
                return false;
            }
        }
        return confirmarArquivo(out, erro);
    }

} // namespace mdb2sql
