#pragma once

#include <QString>

// What the library, the downloads and the synchronisation need to know about files.
namespace Puls::Files
{

// Moves a file, but never over another one. Returns 0 or the number of the error.
int moveWithoutReplacing(const QString &from, const QString &to);
// Says no when the file cannot leave its folder. Qt would put a copy into the trash and say yes.
bool moveToTrash(const QString &file, QString *trashed = nullptr);

// The same for all the spellings that a phone takes for one name: it tells neither capital from
// small letters nor the two ways of writing an accent apart, and it overlooks invisible characters.
QString nameKey(const QString &path);
QString fileName(const QString &path);

// Waits until nothing that has been written to the disk of this folder could be lost in a power cut.
bool flush(const QString &folder);

// Calls `visit` with every folder the file is in, the nearest one first, until it returns true.
bool anyFolder(const QString &path, const auto &visit)
{
    for (qsizetype slash = path.lastIndexOf(u'/'); slash > 0; slash = path.lastIndexOf(u'/', slash - 1)) {
        if (visit(path.first(slash))) {
            return true;
        }
    }
    return false;
}

// The folder inside `root`, spelled the way it already exists there.
QString existingFolder(const QString &root, const QString &folder);

bool haveSameContents(const QString &one, const QString &other);

} // namespace Puls::Files
