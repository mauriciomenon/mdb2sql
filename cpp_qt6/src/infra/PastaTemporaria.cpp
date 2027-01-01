#include "infra/PastaTemporaria.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLockFile>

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
            QDir pasta(base.filePath(nome));
            if (!pasta.exists(QLatin1StringView(kTrava)) &&
                QFileInfo(pasta.path()).lastModified() > QDateTime::currentDateTime().addDays(-1)) {
                continue; // another program is making it now; an old one is what a removal that failed left
            }
            const auto trava = travaDe(pasta.path());
            if (trava->tryLock(std::chrono::milliseconds{0})) { // its process is gone
                // so o que o conversor grava (conv-N.sqlite); o resto da pasta, se houver, nao e dele e fica
                for (const QString& arquivo : pasta.entryList({QStringLiteral("conv-*.sqlite")}, QDir::Files)) {
                    if (pasta.remove(arquivo)) {
                        ++apagados;
                    }
                }
                trava->unlock(); // apaga o proprio arquivo de trava
                base.rmdir(nome); // so sai se ficou vazia
            }
        }
        return apagados;
    }

} // namespace mdb2sql
