#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

// Compares the music folder with the one in a phone and says what has to be done to make them
// alike. It never guesses: when each side has a version of its own, somebody has to choose.
namespace Puls
{

class Database;

// A hidden folder on both sides for files that are on their way.
inline constexpr QLatin1StringView kStagingFolder{".puls-sync"};

struct FileState
{
    // Things that are not copied but take up the name have a negative size.
    static constexpr qint64 kNoFile = -1;
    static constexpr qint64 kUnreadableName = -2;

    qint64 size = 0;
    qint64 mtime = 0; // nanoseconds; a phone knows only whole seconds
    // Another number is another file, even if it looks the same: an edit of the tags keeps the time
    // and often the size. In a phone the numbers are made up by the connection, so there it is 0.
    quint64 inode = 0;

    bool operator==(const FileState &) const = default;
};
using Listing = QHash<QString, FileState>; // by the path inside the folder

struct FolderListing
{
    Listing files;
    qint64 device = 0; // the file system the folder is on
    QString fileSystem;
    QStringList leftovers; // hidden files and the staging folder of transfers that were cut off
    QStringList empty; // files with nothing in them, which are no songs but take up a name
};

// When the tags of a song were last changed in the player, in milliseconds. The file does not show
// it by itself: its time stays the same and often its size as well.
using Edits = QHash<QString, qint64>;

// How a file looked on both sides after the last synchronisation.
struct SyncedState
{
    qint64 size = 0;
    qint64 mtime = 0;
    qint64 phoneMtime = 0;
    qint64 edited = 0;

    bool operator==(const SyncedState &) const = default;
};
using Manifest = QHash<QString, SyncedState>; // by Files::nameKey()

// Places are those of the present. Moves come first, so a file may have to be looked for elsewhere
// when its turn comes.
struct SyncItem
{
    QString path; // on the side the file comes from
    QString to; // on the other side, where the folders may be spelled differently
    qint64 size = 0;
    qint64 time = 0; // which the file used to have on the computer, if it returns there
    QString namesake; // a file of the same name in another folder of the side that lacks this one
    // Only for files that differ. `path` and `size` are those of the computer.
    qint64 otherSize = 0;
    int newer = 0; // 1: the version of the computer, -1: that of the phone, 0: nobody knows

    bool operator==(const SyncItem &) const = default;
};

// A song that each side keeps in another place.
struct SyncMove
{
    QString here; // on the computer; the phone has room for it there
    QString there; // in the phone
    QString hereAsThere; // its place on the computer if the phone is right
    qint64 size = 0;

    bool operator==(const SyncMove &) const = default;
};

struct SyncPlan
{
    struct Skipped
    {
        QString path;
        QString reason;

        bool operator==(const Skipped &) const = default;
    };

    QList<SyncItem> toPhone; // new ones
    QList<SyncItem> toComputer;
    QList<SyncItem> changedHere; // on the computer only, so the phone gets the new version
    QList<SyncItem> changedThere;
    QList<SyncMove> movedHere; // on the computer, so the phone has to follow
    QList<SyncMove> movedThere;
    QList<SyncMove> elsewhere; // nobody remembers which side has moved these
    QList<SyncItem> goneHere; // used to be on both sides, now only the phone has it
    QList<SyncItem> goneThere;
    QList<SyncItem> different; // two versions, and nothing says which one is the right one
    QList<Skipped> skipped; // names that do not mean one song on each side
    QHash<QString, QString> same; // alike on both sides: path on the computer → on the phone

    bool wantsTheSameAs(const SyncPlan &other) const;
};

enum class Where { Here, InPhone };
// Arguments for `find` that print a listing for `parseListing`.
QStringList listingArguments(const QString &folder, Where where);
FolderListing parseListing(const QByteArray &output);
// Everything but the leftovers of systems and downloaders.
bool isSyncable(const QString &path);
// The file that a hidden temporary file of rsync was going to be. Empty for any other name.
QString unfinishedCopyOf(const QString &path);

SyncPlan compareFolders(const Listing &computer, const Listing &phone, const Manifest &manifest, const Edits &edits);

Edits loadEdits(Database &database);

// How a file looks now, nothing when it is not there.
std::optional<FileState> stateOf(const QString &file);

struct BothSides
{
    Listing computer;
    Listing phone;
};
// The moves that were chosen, from the old places to the new ones.
struct SyncMoves
{
    QHash<QString, QString> here;
    QHash<QString, QString> inPhone;

    bool isEmpty() const { return here.isEmpty() && inPhone.isEmpty(); }
};
// How it looks when the files that are to be moved have been moved.
void applyMoves(const SyncMoves &moves, BothSides &sides, Edits &edits);

// What was synchronised is remembered for each `place` apart: one phone and one pair of folders.
Manifest loadManifest(Database &database, const QString &place);
// Remembers what is alike and forgets what is on neither side.
void storeManifest(Database &database, const QString &place, const SyncPlan &plan, const Listing &computer, const Listing &phone, const Edits &edits);

// Files that are known to be the same on both sides, by their place on the computer.
void remember(Database &database, const QString &place, const QHash<QString, SyncedState> &files);
// A file that was on its way to the phone.
struct SyncCopy
{
    QString here;
    QString there;
    bool confirmed = false; // it is known to be in its place; a new file proves that by being there
};
// Remembers the copies that have arrived and that nobody has changed in the meantime, although their
// times may differ. `before` and `edits` have to be those from before the copying.
void rememberCopies(Database &database, const QString &place, const QList<SyncCopy> &copies, const Listing &before, const BothSides &after, const Edits &edits);
// Files that have changed their place on both sides keep what is known about them.
void rememberMoves(Database &database, const QString &place, const SyncMoves &moves, const BothSides &after);

// Work on the computer's side. Both give an empty string or what went wrong.
// Folders that are empty after a move disappear.
QString moveFile(const QString &root, const QString &from, const QString &to);
// Moves a file that has arrived from the phone to its place. If it is to replace a version, that has
// to be the one that is known; it passes on its time and goes to the trash. Any other file gets the
// `time`, unless that is 0.
QString putInPlace(const QString &file, const QString &root, const QString &path, const std::optional<FileState> &known, qint64 time = 0);

} // namespace Puls
