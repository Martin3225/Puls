#include "files.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <array>
#include <cerrno>
#include <utility>

#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

namespace Puls::Files
{
namespace
{

// Default_Ignorable_Code_Point, for example what joins two emoji into one.
bool isInvisible(char32_t character)
{
    static constexpr std::array<std::pair<char32_t, char32_t>, 17> kRanges{{{0xAD, 0xAD}, {0x34F, 0x34F}, {0x61C, 0x61C}, {0x115F, 0x1160}, {0x17B4, 0x17B5}, {0x180B, 0x180F},
                                                                           {0x200B, 0x200F}, {0x202A, 0x202E}, {0x2060, 0x206F}, {0x3164, 0x3164}, {0xFE00, 0xFE0F}, {0xFEFF, 0xFEFF},
                                                                           {0xFFA0, 0xFFA0}, {0xFFF0, 0xFFF8}, {0x1BCA0, 0x1BCA3}, {0x1D173, 0x1D17A}, {0xE0000, 0xE0FFF}}};
    return std::any_of(kRanges.begin(), kRanges.end(), [character](const auto &range) { return character >= range.first && character <= range.second; });
}

// Letters that become more than one letter when their case is folded. Qt leaves them as they are.
QString unfolded(char32_t character)
{
    switch (character) {
    case 0xDF:
    case 0x1E9E:
        return QStringLiteral("ss");
    case 0x149:
    case 0x587:
    case 0x1E9A:
        return QChar::decomposition(character);
    default:
        return (character >= 0xFB00 && character <= 0xFB06) || (character >= 0xFB13 && character <= 0xFB17) ? QChar::decomposition(character) : QString();
    }
}

} // namespace

int moveWithoutReplacing(const QString &from, const QString &to)
{
    const QByteArray source = QFile::encodeName(from);
    const QByteArray target = QFile::encodeName(to);
    if (::renameat2(AT_FDCWD, source.constData(), AT_FDCWD, target.constData(), RENAME_NOREPLACE) == 0) {
        return 0;
    }
    if (errno != EINVAL && errno != ENOSYS) {
        return errno;
    }
    // A file system that does not know the safe way.
    struct stat info{};
    if (::lstat(target.constData(), &info) == 0) {
        return EEXIST;
    }
    return ::rename(source.constData(), target.constData()) == 0 ? 0 : errno;
}

bool moveToTrash(const QString &file, QString *trashed)
{
    return QFileInfo(QFileInfo(file).path()).isWritable() && QFile::moveToTrash(file, trashed);
}

QString nameKey(const QString &path)
{
    if (std::all_of(path.begin(), path.end(), [](QChar character) { return character.unicode() < 0x80; })) {
        return path.toLower();
    }
    // The way Linux compares names in the folders of a phone (utf8nfdicf in its sources).
    QString visible;
    for (const char32_t character : path.normalized(QString::NormalizationForm_D).toUcs4()) {
        if (!isInvisible(character)) {
            const QString letters = unfolded(character);
            visible += letters.isEmpty() ? QString::fromUcs4(&character, 1) : letters;
        }
    }
    return visible.toCaseFolded().normalized(QString::NormalizationForm_C);
}

QString fileName(const QString &path)
{
    return path.section(u'/', -1);
}

bool flush(const QString &folder)
{
    const int handle = ::open(QFile::encodeName(folder).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (handle < 0) {
        return false;
    }
    const bool done = ::syncfs(handle) == 0;
    ::close(handle);
    return done;
}

QString existingFolder(const QString &root, const QString &folder)
{
    QString found;
    for (const QString &part : folder.split(u'/', Qt::SkipEmptyParts)) {
        const QStringList there = QDir(root + u'/' + found).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
        const auto alike = std::find_if(there.begin(), there.end(), [key = nameKey(part)](const QString &name) { return nameKey(name) == key; });
        found += (found.isEmpty() ? QString() : QStringLiteral("/")) + (there.contains(part) || alike == there.end() ? part : *alike);
    }
    return found;
}

bool haveSameContents(const QString &one, const QString &other)
{
    QFile first(one);
    QFile second(other);
    if (!first.open(QIODevice::ReadOnly) || !second.open(QIODevice::ReadOnly) || first.size() != second.size()) {
        return false;
    }
    while (!first.atEnd()) {
        const QByteArray part = first.read(1 << 20);
        if (part.isEmpty() || part != second.read(part.size())) {
            return false;
        }
    }
    return true;
}

} // namespace Puls::Files
