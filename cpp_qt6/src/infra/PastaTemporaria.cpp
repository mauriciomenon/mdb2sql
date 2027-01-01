#include "infra/PastaTemporaria.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QRegularExpression>

#include <algorithm>
#include <chrono>

namespace mdb2sql {

    namespace {

        constexpr auto kNome = "mdb2sql-cpp-";
        constexpr auto kTrava = "em-uso.lock";

        std::unique_ptr<QLockFile> travaDe(const QString& pasta) {
            auto trava = std::make_unique<QLockFile>(QDir(pasta).filePath(QLatin1StringView(kTrava)));
            trava->setStaleLockTime(std::chrono::milliseconds{0}); // only the process decides: a long run is never old
            return trava;
        }

        QFileInfoList conteudo(const QDir& pasta) {
            return pasta.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        }

        // A folder of this program: with the name QTemporaryDir gives and nothing inside but the files a run makes. A folder of
        // the user may start with the same name, and the place may be the one of the Access file.
        bool ehPastaDoPrograma(const QString& nome, const QFileInfoList& arquivos) {
            static const QRegularExpression daPasta(QRegularExpression::anchoredPattern(QLatin1StringView(kNome) + QStringLiteral("[A-Za-z]{6}")));
            static const QRegularExpression doArquivo(QRegularExpression::anchoredPattern(
                QStringLiteral("em-uso\\.lock(\\.rmlock)?|(conv-\\d+\\.sqlite|\\.mdb2sql-.+\\.tmp)(-journal|-wal|-shm)?")));
            return daPasta.match(nome).hasMatch() && std::ranges::all_of(arquivos, [](const QFileInfo& arquivo) {
                return arquivo.isFile() && !arquivo.isSymLink() && doArquivo.match(arquivo.fileName()).hasMatch();
            });
        }

    } // namespace

    PastaTemporaria::PastaTemporaria(const QStringList& lugares) {
        for (const QString& lugar : lugares) {
            auto pasta = std::make_unique<QTemporaryDir>(QDir(lugar).filePath(QLatin1StringView(kNome) + QStringLiteral("XXXXXX")));
            if (!pasta->isValid()) {
                continue;
            }
            trava_ = travaDe(pasta->path());
            if (trava_->tryLock(std::chrono::milliseconds{0})) {
                pasta_ = std::move(pasta);
                return;
            }
        }
    }

    PastaTemporaria::~PastaTemporaria() {
        if (pasta_) {
            trava_->unlock(); // its file would keep the folder
        }
    }

    QString PastaTemporaria::novoArquivo() {
        return pasta_ ? pasta_->filePath(QStringLiteral("conv-%1.sqlite").arg(arquivos_++)) : QString();
    }

    int limparPastasAntigas(const QString& lugar) {
        int apagados = 0;
        const QDir base(lugar);
        for (const QString& nome : base.entryList({QLatin1StringView(kNome) + QLatin1Char('*')}, QDir::Dirs | QDir::NoSymLinks)) {
            const QDir pasta(base.filePath(nome));
            const QFileInfoList arquivos = conteudo(pasta);
            if (!ehPastaDoPrograma(nome, arquivos)) {
                continue;
            }
            if (!pasta.exists(QLatin1StringView(kTrava)) &&
                QFileInfo(pasta.path()).lastModified() > QDateTime::currentDateTime().addDays(-1)) {
                continue; // another program is making it now; an old one is what a removal that failed left
            }
            const auto trava = travaDe(pasta.path());
            if (trava->tryLock(std::chrono::milliseconds{0})) { // its process is gone
                for (const QFileInfo& arquivo : arquivos) {
                    if (arquivo.fileName() != QLatin1StringView(kTrava) && QFile::remove(arquivo.filePath()) && arquivo.suffix() == QLatin1StringView("sqlite")) {
                        ++apagados;
                    }
                }
                trava->unlock(); // its file goes too
                base.rmdir(nome); // only when it is empty
            }
        }
        return apagados;
    }

} // namespace mdb2sql
