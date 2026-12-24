#include "sync.h"

#include "database.h"
#include "files.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>

#include <fcntl.h>
#include <sys/stat.h>

namespace Puls
{
namespace
{

using Files::anyFolder;
using Files::nameKey;

constexpr qint64 kSecond = 1'000'000'000;
constexpr qint64 kMillisecond = 1'000'000;

struct Text
{
    Q_DECLARE_TR_FUNCTIONS(Sync)
};

QString errorText(int error)
{
    return QString::fromLocal8Bit(std::strerror(error));
}

qint64 timeOf(const struct stat &info)
{
    return info.st_mtim.tv_sec * kSecond + info.st_mtim.tv_nsec;
}

timespec timespecOf(qint64 time)
{
    const qint64 part = (time % kSecond + kSecond) % kSecond;
    return {(time - part) / kSecond, part};
}

// Phones round times, some to two seconds.
constexpr qint64 kRounding = 2 * kSecond;

bool sameTime(qint64 one, qint64 other)
{
    return std::abs(one - other) <= kRounding;
}

// One side of the comparison, to be searched by names the way a phone understands them.
struct Side
{
    explicit Side(const Listing &listing)
        : files(listing)
    {
        QStringList paths = listing.keys();
        paths.sort(); // two spellings of a folder must not take turns
        for (const QString &path : std::as_const(paths)) {
            const QString key = nameKey(path);
            if (names.contains(key)) {
                doubled.insert(key);
            } else {
                names.insert(key, path);
            }
            anyFolder(path, [this](const QString &folder) {
                const QString key = nameKey(folder);
                const bool known = folders.contains(key); // then those above it are known, too
                if (!known) {
                    folders.insert(key, folder);
                }
                return known;
            });
        }
    }

    // The path with its folders written the way they are on this side.
    QString spelled(const QString &path) const
    {
        QString result = path;
        anyFolder(path, [&](const QString &folder) {
            const auto found = folders.constFind(nameKey(folder));
            if (found == folders.cend()) {
                return false;
            }
            result = *found + path.sliced(folder.size());
            return true;
        });
        return result;
    }

    const Listing &files;
    QHash<QString, QString> names;
    QHash<QString, QString> folders;
    QSet<QString> doubled;
};

// Finds a song again that has another place now. Moving, editing and copying change its name, its size
// or its time, but not two of them at once.
class Search
{
public:
    // Times may differ by the `tolerance`.
    Search(const Listing &files, const QStringList &paths, qint64 tolerance)
        : m_files(files)
        , m_tolerance(tolerance)
    {
        for (const QString &path : paths) {
            m_bySize[files[path].size].append(path);
            m_byName[nameKey(Files::fileName(path))].append(path);
        }
    }

    QStringList find(const QString &path, qint64 size, qint64 mtime) const
    {
        const QString name = nameKey(Files::fileName(path));
        const auto isAsOld = [&](const QString &other) { return std::abs(m_files[other].mtime - mtime) <= m_tolerance; };
        QStringList found;
        for (const QString &other : m_bySize.value(size)) {
            if (isAsOld(other) || nameKey(Files::fileName(other)) == name) {
                found.append(other);
            }
        }
        for (const QString &other : m_byName.value(name)) {
            if (m_files[other].size != size && isAsOld(other)) {
                found.append(other);
            }
        }
        return found;
    }

private:
    const Listing &m_files;
    qint64 m_tolerance;
    QHash<qint64, QStringList> m_bySize;
    QHash<QString, QStringList> m_byName;
};

// A file that vanished from one place and appeared in another was moved. It has to be certain, so
// a file that fits more than one place, or a place that fits more than one file, does not count.
// `before` tells the size and the time that the vanished one had on the side where it was moved.
QList<std::pair<QString, QString>> pairMoves(QStringList &vanished, QStringList &appeared, const Listing &files, qint64 tolerance, const auto &before)
{
    const Search search(files, appeared, tolerance);
    QHash<QString, QStringList> sources; // by the new place
    for (const QString &from : std::as_const(vanished)) {
        const auto [size, mtime] = before(from);
        if (const QStringList places = search.find(from, size, mtime); places.size() == 1) {
            sources[places.front()].append(from);
        }
    }
    QList<std::pair<QString, QString>> moves;
    for (auto move = sources.cbegin(); move != sources.cend(); ++move) {
        if (move->size() == 1) {
            moves.append({move->front(), move.key()});
            vanished.removeOne(move->front());
            appeared.removeOne(move.key());
        }
    }
    return moves;
}

} // namespace

bool SyncPlan::wantsTheSameAs(const SyncPlan &other) const
{
    return toPhone == other.toPhone && toComputer == other.toComputer && changedHere == other.changedHere && changedThere == other.changedThere
        && movedHere == other.movedHere && movedThere == other.movedThere && elsewhere == other.elsewhere && goneHere == other.goneHere
        && goneThere == other.goneThere && different == other.different;
}

// --- listings -------------------------------------------------------------------------------

QStringList listingArguments(const QString &folder, Where where)
{
    return {folder + u'/', QStringLiteral("-printf"), where == Where::Here ? QStringLiteral("%y %D %F %i %s %T@ %P\\0") : QStringLiteral("%y %D %F 0 %s %T@ %P\\0")};
}

FolderListing parseListing(const QByteArray &output)
{
    // "f 57 fuse.sshfs 0 4718229 1719312345.1234567890 Rock/Song.m4a"
    static const QRegularExpression pattern(QStringLiteral("^(\\S+) (\\d+) (\\S+) (\\d+) (\\d+) (-?\\d+)(?:\\.(\\d+))? (.*)$"), QRegularExpression::DotMatchesEverythingOption);
    FolderListing listing;
    for (const QByteArray &line : output.split('\0')) {
        const QRegularExpressionMatch parts = pattern.match(QFile::decodeName(line));
        if (!parts.hasMatch()) {
            continue;
        }
        const QString type = parts.captured(1);
        const QString path = parts.captured(8);
        if (path.isEmpty()) { // the folder itself
            listing.device = parts.captured(2).toLongLong();
            listing.fileSystem = parts.captured(3);
            continue;
        }
        if (type == u"d") {
            if (path == kStagingFolder) {
                listing.leftovers.append(path);
            }
            continue;
        }
        if (type == u"f" && !unfinishedCopyOf(path).isEmpty()) {
            listing.leftovers.append(path);
            continue;
        }
        FileState state;
        state.size = type != u"f" ? FileState::kNoFile : !line.endsWith(QFile::encodeName(path)) ? FileState::kUnreadableName : parts.captured(5).toLongLong();
        state.mtime = parts.captured(6).toLongLong() * kSecond + parts.captured(7).leftJustified(9, u'0', true).toLongLong();
        state.inode = parts.captured(4).toULongLong();
        if (!isSyncable(path)) {
            continue;
        }
        if (state.size == 0) { // an unfinished download, never a song
            listing.empty.append(path);
        } else {
            listing.files.insert(path, state);
        }
    }
    return listing;
}

bool isSyncable(const QString &path)
{
    static constexpr std::array kNames{"desktop.ini", "thumbs.db", "ehthumbs.db", "ehthumbs_vista.db", "$recycle.bin", "system volume information"};
    for (const QString &part : path.split(u'/')) {
        // Hidden files belong to systems and programs. A title may start with three dots, though.
        if (part.isEmpty() || (part.startsWith(u'.') && !part.startsWith(u".."))) {
            return false;
        }
        for (const char *name : kNames) {
            if (part.compare(QLatin1StringView(name), Qt::CaseInsensitive) == 0) {
                return false;
            }
        }
    }
    return !path.endsWith(u".part") && !path.endsWith(u".crdownload") && !path.endsWith(u".ytdl");
}

QString unfinishedCopyOf(const QString &path)
{
    static const QRegularExpression pattern(QStringLiteral("^((?:.*/)?)\\.([^/]+)\\.[0-9A-Za-z]{6}$"), QRegularExpression::DotMatchesEverythingOption);
    const QRegularExpressionMatch match = pattern.match(path);
    const QString finished = match.hasMatch() ? match.captured(1) + match.captured(2) : QString();
    return isSyncable(finished) ? finished : QString();
}

// --- comparing ------------------------------------------------------------------------------

SyncPlan compareFolders(const Listing &computer, const Listing &phone, const Manifest &manifest, const Edits &edits)
{
    SyncPlan plan;
    const Side here(computer);
    const Side there(phone);

    // Nothing is done about a name that does not mean one song on each side. rsync would even
    // delete a file to make room for a folder of the same name.
    QSet<QString> untouchable;
    const auto leaveOut = [&](const Side &side, const Side &other) {
        for (auto file = side.files.cbegin(); file != side.files.cend(); ++file) {
            const QString key = nameKey(file.key());
            const QString reason = file->size == FileState::kNoFile ? Text::tr("it is not a file, only a link")
                : file->size == FileState::kUnreadableName ? Text::tr("the name contains unreadable characters")
                : side.doubled.contains(key) || side.folders.contains(key) ? Text::tr("the phone cannot tell this name from another one")
                : other.folders.contains(key) ? Text::tr("a folder on the other side has this name")
                                              : QString();
            if (!reason.isEmpty()) {
                untouchable.insert(key);
                plan.skipped.append({file.key(), reason});
            }
        }
    };
    leaveOut(here, there);
    leaveOut(there, here);
    const auto isLeftOut = [&untouchable](const QString &key) {
        const auto listed = [&untouchable](const QString &name) { return untouchable.contains(name); };
        return !untouchable.isEmpty() && (listed(key) || anyFolder(key, listed));
    };
    const auto lastTime = [&manifest](const QString &path) { return manifest.value(nameKey(path)); };

    // Decides about a song that is on both sides, `item.path` on the computer and `item.to` in the
    // phone. Says whether both have the same version.
    const auto compare = [&plan](const FileState &mine, const FileState &theirs, const SyncedState *last, qint64 editedAt, SyncItem item) {
        const bool edited = editedAt > (last ? last->edited : 0);
        const bool changedHere = last && (edited || mine.size != last->size || mine.mtime != last->mtime);
        const bool changedThere = last && (theirs.size != last->size || !sameTime(theirs.mtime, last->phoneMtime));
        const bool sameSize = mine.size == theirs.size;
        const bool sameAge = sameTime(mine.mtime, theirs.mtime);
        item.size = mine.size;
        if (last && !changedHere && !changedThere) {
            return true;
        }
        if (last && !changedThere) {
            plan.changedHere.append(item);
        } else if (last && !changedHere) {
            plan.changedThere.append({.path = item.to, .to = item.path, .size = theirs.size});
        } else if (sameSize && !edited && (!last || sameAge)) {
            return true; // somebody else has already copied it
        } else if (edited && sameAge && (!last || sameSize)) {
            // An edit leaves the time as it was. A version that is just as old is therefore either
            // the one from before the edit, or a copy that was cut off before it could be noted.
            plan.changedHere.append(item);
        } else {
            const qint64 changed = std::max(mine.mtime, editedAt * kMillisecond);
            item.otherSize = theirs.size;
            item.newer = sameTime(changed, theirs.mtime) ? 0 : changed > theirs.mtime ? 1 : -1;
            plan.different.append(item);
        }
        return false;
    };

    QStringList newHere;
    QStringList vanishedThere; // the phone had these the last time
    for (auto file = computer.cbegin(); file != computer.cend(); ++file) {
        const QString key = nameKey(file.key());
        if (isLeftOut(key)) {
            continue;
        }
        const auto last = manifest.constFind(key);
        const auto other = there.names.constFind(key);
        if (other == there.names.cend()) {
            (last == manifest.cend() ? newHere : vanishedThere).append(file.key());
        } else if (compare(*file, phone[*other], last == manifest.cend() ? nullptr : &*last, edits.value(file.key()), {.path = file.key(), .to = *other})) {
            plan.same.insert(file.key(), *other);
        }
    }
    QStringList newThere;
    QStringList vanishedHere;
    for (auto file = phone.cbegin(); file != phone.cend(); ++file) {
        const QString key = nameKey(file.key());
        if (!here.names.contains(key) && !isLeftOut(key)) {
            (manifest.contains(key) ? vanishedHere : newThere).append(file.key());
        }
    }

    // A song may have been moved on one side and changed on the other, or both on the same one.
    const auto move = [&](const QString &mine, const QString &theirs) {
        return SyncMove{.here = mine, .there = theirs, .hereAsThere = here.spelled(theirs), .size = computer[mine].size};
    };
    const auto movedHere = pairMoves(vanishedHere, newHere, computer, 0, [&](const QString &path) { return std::pair(lastTime(path).size, lastTime(path).mtime); });
    for (const auto &[from, to] : movedHere) {
        plan.movedHere.append(move(to, from));
        const SyncedState last = lastTime(from);
        // The library may still know it by the old name.
        compare(computer[to], phone[from], &last, std::max(edits.value(from), edits.value(to)), {.path = to, .to = from});
    }
    const auto movedThere = pairMoves(vanishedThere, newThere, phone, 0, [&](const QString &path) { return std::pair(lastTime(path).size, lastTime(path).phoneMtime); });
    for (const auto &[from, to] : movedThere) {
        plan.movedThere.append(move(from, to));
        const SyncedState last = lastTime(from);
        compare(computer[from], phone[to], &last, edits.value(from), {.path = from, .to = to});
    }

    // What has vanished from one side and is a new version on the other must not be lost with it.
    for (const QString &path : std::as_const(vanishedThere)) {
        const SyncedState last = lastTime(path);
        const FileState &mine = computer[path];
        if (mine.size != last.size || mine.mtime != last.mtime || edits.value(path) > last.edited) {
            newHere.append(path);
        } else {
            plan.goneThere.append({.path = path, .to = path, .size = mine.size});
        }
    }
    const auto coming = [&](const QString &path) { return SyncItem{.path = path, .to = here.spelled(path), .size = phone[path].size, .time = lastTime(path).mtime}; };
    for (const QString &path : std::as_const(vanishedHere)) {
        const SyncedState last = lastTime(path);
        const FileState &theirs = phone[path];
        if (theirs.size != last.size || !sameTime(theirs.mtime, last.phoneMtime)) {
            newThere.append(path);
        } else {
            plan.goneHere.append(coming(path));
        }
    }

    // When each side keeps a song in a folder of its own and nobody remembers why, copying would
    // leave it twice on both of them. Somebody has to say which folder is the right one. A song that
    // has more counterparts is left alone; whether the versions differ is a question for later.
    for (const auto &[mine, theirs] : pairMoves(newHere, newThere, phone, kRounding, [&](const QString &path) { return std::pair(computer[path].size, computer[path].mtime); })) {
        plan.elsewhere.append(move(mine, theirs));
    }
    const Search inPhone(phone, newThere, kRounding);
    QSet<QString> elsewhere;
    for (const QString &path : std::as_const(newHere)) {
        const QStringList others = inPhone.find(path, computer[path].size, computer[path].mtime);
        if (others.isEmpty()) {
            plan.toPhone.append({.path = path, .to = path, .size = computer[path].size});
            continue;
        }
        plan.skipped.append({path, Text::tr("in the phone it is elsewhere: %1").arg(others.front())});
        for (const QString &other : others) {
            if (!elsewhere.contains(other)) {
                elsewhere.insert(other);
                plan.skipped.append({other, Text::tr("in the computer it is elsewhere: %1").arg(path)});
            }
        }
    }
    for (const QString &path : std::as_const(newThere)) {
        if (!elsewhere.contains(path)) {
            plan.toComputer.append(coming(path));
        }
    }

    // A song that was moved and edited at once is not recognised, only its name can give it away. Many
    // files of one name say nothing.
    const auto findNamesakes = [](QList<SyncItem> &items, const Listing &others) {
        QHash<QString, QString> places;
        for (auto file = others.cbegin(); file != others.cend() && !items.isEmpty(); ++file) {
            const QString name = nameKey(Files::fileName(file.key()));
            places[name] = places.contains(name) ? QString() : file.key();
        }
        for (SyncItem &item : items) {
            item.namesake = places.value(nameKey(Files::fileName(item.path)));
        }
    };
    findNamesakes(plan.toPhone, phone);
    findNamesakes(plan.goneThere, phone);
    findNamesakes(plan.toComputer, computer);
    findNamesakes(plan.goneHere, computer);

    const auto byPath = [](const auto &a, const auto &b) { return a.path < b.path; };
    for (QList<SyncItem> *items : {&plan.toPhone, &plan.toComputer, &plan.changedHere, &plan.changedThere, &plan.goneHere, &plan.goneThere, &plan.different}) {
        std::sort(items->begin(), items->end(), byPath);
    }
    for (QList<SyncMove> *moves : {&plan.movedHere, &plan.movedThere, &plan.elsewhere}) {
        std::sort(moves->begin(), moves->end(), [](const SyncMove &a, const SyncMove &b) { return a.here < b.here; });
    }
    std::sort(plan.skipped.begin(), plan.skipped.end(), byPath);
    return plan;
}

// --- memory ---------------------------------------------------------------------------------

Edits loadEdits(Database &database)
{
    Edits edits;
    Statement query = database.prepare("SELECT path, edited FROM tracks WHERE edited > 0");
    while (query.step()) {
        edits.insert(query.text(0), query.integer(1));
    }
    return edits;
}

Manifest loadManifest(Database &database, const QString &place)
{
    Manifest manifest;
    Statement query = database.prepare("SELECT name, size, mtime, phone_mtime, edited FROM synced WHERE place = ?");
    query.bind(place);
    while (query.step()) {
        manifest.insert(query.text(0), {query.integer(1), query.integer(2), query.integer(3), query.integer(4)});
    }
    return manifest;
}

std::optional<FileState> stateOf(const QString &file)
{
    struct stat info{};
    if (::lstat(QFile::encodeName(file).constData(), &info) != 0) {
        return {};
    }
    return FileState{S_ISREG(info.st_mode) ? static_cast<qint64>(info.st_size) : FileState::kNoFile, timeOf(info), static_cast<quint64>(info.st_ino)};
}

void applyMoves(const SyncMoves &moves, BothSides &sides, Edits &edits)
{
    const auto rename = [&edits](Listing &files, const QHash<QString, QString> &moves) {
        for (auto move = moves.cbegin(); move != moves.cend(); ++move) {
            files.insert(move.value(), files.take(move.key()));
            if (const qint64 edited = edits.value(move.key())) {
                edits[move.value()] = std::max(edits.value(move.value()), edited);
            }
        }
    };
    rename(sides.phone, moves.inPhone);
    rename(sides.computer, moves.here);
}

void remember(Database &database, const QString &place, const QHash<QString, SyncedState> &files)
{
    Statement insert = database.prepare("INSERT OR REPLACE INTO synced (place, name, size, mtime, phone_mtime, edited) VALUES (?, ?, ?, ?, ?, ?)");
    for (auto file = files.cbegin(); file != files.cend(); ++file) {
        insert.bind(place, nameKey(file.key()), file->size, file->mtime, file->phoneMtime, file->edited).run();
    }
}

void storeManifest(Database &database, const QString &place, const SyncPlan &plan, const Listing &computer, const Listing &phone, const Edits &edits)
{
    const Manifest before = loadManifest(database, place);
    const Side here(computer);
    const Side there(phone);
    QHash<QString, SyncedState> news;
    for (auto file = plan.same.cbegin(); file != plan.same.cend(); ++file) {
        const FileState mine = computer.value(file.key());
        const SyncedState state{mine.size, mine.mtime, phone.value(file.value()).mtime, edits.value(file.key())};
        if (const auto last = before.constFind(nameKey(file.key())); last == before.cend() || *last != state) {
            news.insert(file.key(), state);
        }
    }
    Database::Transaction transaction(database);
    remember(database, place, news);
    for (auto file = before.cbegin(); file != before.cend(); ++file) {
        if (!here.names.contains(file.key()) && !there.names.contains(file.key())) {
            database.run("DELETE FROM synced WHERE place = ? AND name = ?", place, file.key());
        }
    }
    transaction.commit();
}

void rememberCopies(Database &database, const QString &place, const QList<SyncCopy> &copies, const Listing &before, const BothSides &after, const Edits &edits)
{
    const Side there(after.phone);
    QHash<QString, SyncedState> arrived;
    for (const SyncCopy &copy : copies) {
        const auto mine = after.computer.constFind(copy.here);
        const auto theirs = after.phone.constFind(there.names.value(nameKey(copy.there))); // the phone may write the name in its own way
        if (copy.confirmed && mine != after.computer.cend() && theirs != after.phone.cend() && mine->size == theirs->size && before.value(copy.here) == *mine) {
            arrived.insert(copy.here, {mine->size, mine->mtime, theirs->mtime, edits.value(copy.here)});
        }
    }
    Database::Transaction transaction(database);
    remember(database, place, arrived);
    transaction.commit();
}

void rememberMoves(Database &database, const QString &place, const SyncMoves &moves, const BothSides &after)
{
    const Side here(after.computer);
    const Side there(after.phone);
    Database::Transaction transaction(database);
    for (const QHash<QString, QString> &side : {moves.here, moves.inPhone}) {
        for (auto move = side.cbegin(); move != side.cend(); ++move) {
            const QString from = nameKey(move.key());
            const QString to = nameKey(move.value());
            if (here.names.contains(to) && there.names.contains(to) && !here.names.contains(from) && !there.names.contains(from)) {
                // What has been learned about the new place since then is worth more.
                database.run("UPDATE OR IGNORE synced SET name = ? WHERE place = ? AND name = ?", to, place, from);
            }
        }
    }
    transaction.commit();
}

// --- files ----------------------------------------------------------------------------------

QString moveFile(const QString &root, const QString &from, const QString &to)
{
    if (!QDir().mkpath(root + u'/' + to.section(u'/', 0, -2))) {
        return Text::tr("The folder for %1 cannot be created.").arg(to);
    }
    if (const std::optional<FileState> old = stateOf(root + u'/' + to); old && old->size == 0) {
        Files::moveToTrash(root + u'/' + to); // an unfinished download
    }
    if (const int error = Files::moveWithoutReplacing(root + u'/' + from, root + u'/' + to)) {
        return Text::tr("%1 cannot be moved: %2").arg(from, errorText(error));
    }
    for (qsizetype slash = from.lastIndexOf(u'/'); slash > 0 && QDir().rmdir(root + u'/' + from.first(slash)); slash = from.lastIndexOf(u'/', slash - 1)) {
    }
    return {};
}

QString putInPlace(const QString &file, const QString &root, const QString &path, const std::optional<FileState> &known, qint64 time)
{
    const QString target = root + u'/' + path;
    struct stat old{};
    const bool exists = ::lstat(QFile::encodeName(target).constData(), &old) == 0;
    if (known && !exists) {
        return Text::tr("%1 was moved or deleted in the computer meanwhile.").arg(path);
    }
    const bool isEmpty = exists && S_ISREG(old.st_mode) && old.st_size == 0; // an unfinished download
    if (known ? stateOf(target) != known : exists && !isEmpty) {
        return Text::tr("%1 has changed in the computer meanwhile, it stays as it is.").arg(path);
    }
    if (known && Files::haveSameContents(file, target)) {
        return {};
    }
    if (!QDir().mkpath(target.section(u'/', 0, -2))) {
        return Text::tr("The folder for %1 cannot be created.").arg(path);
    }
    // The list of songs is sorted by time, so a new version must stay where the old one was.
    if (known || time != 0) {
        const timespec times[2] = {{0, UTIME_OMIT}, known ? old.st_mtim : timespecOf(time)};
        if (::utimensat(AT_FDCWD, QFile::encodeName(file).constData(), times, 0) != 0) {
            const int error = errno;
            return Text::tr("%1 cannot be saved: %2").arg(path, errorText(error));
        }
    }
    QString trashed;
    if (exists && !Files::moveToTrash(target, &trashed)) {
        return Text::tr("The old version of %1 cannot be moved to the trash, so it stays in its place.").arg(path);
    }
    if (const int error = Files::moveWithoutReplacing(file, target)) {
        if (!trashed.isEmpty() && Files::moveWithoutReplacing(trashed, target) == 0) {
            const qsizetype slash = trashed.lastIndexOf(u'/');
            QFile::remove(trashed.first(slash).section(u'/', 0, -2) + QStringLiteral("/info") + trashed.sliced(slash) + QStringLiteral(".trashinfo"));
        }
        return Text::tr("%1 cannot be saved: %2").arg(path, errorText(error));
    }
    return {};
}

} // namespace Puls
