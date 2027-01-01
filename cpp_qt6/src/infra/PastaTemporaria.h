// Where the converted Access files of this run stay: a folder only this user can read, gone with the program.
#pragma once

#include <QString>
#include <QStringList>
#include <QTemporaryDir>

#include <memory>

class QLockFile;

namespace mdb2sql {

    class PastaTemporaria {
    public:
        // In the first of `lugares` that takes a new folder.
        explicit PastaTemporaria(const QStringList& lugares);
        ~PastaTemporaria();
        Q_DISABLE_COPY_MOVE(PastaTemporaria)

        [[nodiscard]] QString novoArquivo(); // of a SQLite file, still to be made; empty: no place takes files

    private:
        std::unique_ptr<QTemporaryDir> pasta_;
        std::unique_ptr<QLockFile> trava_; // says that this run is alive
        int arquivos_ = 0;
    };

    // Removes from `lugar` the folders of runs that ended without cleaning (a crash, the power); how many files they had.
    int limparPastasAntigas(const QString& lugar);

} // namespace mdb2sql
