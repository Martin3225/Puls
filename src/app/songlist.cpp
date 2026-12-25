#include "songlist.h"

#include "core/library.h"
#include "core/player.h"
#include "services.h"

#include <QCollator>
#include <QMetaObject>

#include <algorithm>
#include <random>

namespace Puls
{
namespace
{

QCollator collator()
{
    QCollator result{QLocale()};
    result.setCaseSensitivity(Qt::CaseInsensitive);
    result.setNumericMode(true);
    result.setIgnorePunctuation(true);
    return result;
}

bool matches(const Track &track, const QStringList &words)
{
    return std::all_of(words.begin(), words.end(), [&track](const QString &word) { return track.searchText.contains(word); });
}

} // namespace

SongList::SongList(QObject *parent)
    : TrackModel(&services().library, parent)
{
    connect(m_library, &Library::tracksReset, this, &SongList::update);
    connect(m_library, &Library::trackChanged, this, &SongList::scheduleUpdate);
    scheduleUpdate();
}

void SongList::scheduleUpdate()
{
    if (!m_scheduled) {
        m_scheduled = true;
        QMetaObject::invokeMethod(this, &SongList::update, Qt::QueuedConnection);
    }
}

void SongList::setScope(Scope scope)
{
    if (m_scope != scope) {
        m_scope = scope;
        emit scopeChanged();
        scheduleUpdate();
    }
}

void SongList::setKey(const QString &key)
{
    if (m_key != key) {
        m_key = key;
        emit scopeChanged();
        scheduleUpdate();
    }
}

void SongList::setSearch(const QString &search)
{
    if (m_search != search) {
        m_search = search;
        emit searchChanged();
        update();
    }
}

void SongList::setSort(int sort)
{
    if (m_sort != sort) {
        m_sort = sort;
        emit sortChanged();
        scheduleUpdate();
    }
}

void SongList::setAscending(bool ascending)
{
    if (m_ascending != ascending) {
        m_ascending = ascending;
        emit sortChanged();
        scheduleUpdate();
    }
}

void SongList::setTracks(const QList<qint64> &tracks)
{
    m_fixed = tracks;
    m_scope = Fixed;
    emit scopeChanged();
    update();
}

QList<qint64> SongList::wanted() const
{
    const QStringList words = foldText(m_search).split(u' ', Qt::SkipEmptyParts);
    QList<qint64> result;
    if (m_scope == Fixed) {
        for (const qint64 id : m_fixed) {
            const Track *track = m_library->track(id);
            if (track && !track->missing && matches(*track, words)) {
                result.append(id);
            }
        }
        return result;
    }

    std::vector<const Track *> found;
    for (const Track &track : m_library->tracks()) {
        if (!track.missing && (m_scope != Folder || track.folder() == m_key) && (m_scope != Artist || track.shownArtist() == m_key)
            && (m_scope != Favorites || track.favorite) && matches(track, words)) {
            found.push_back(&track);
        }
    }
    const auto newest = [](const Track *a, const Track *b) { return a->mtime != b->mtime ? a->mtime > b->mtime : a->id > b->id; };
    std::sort(found.begin(), found.end(), newest);
    const auto by = [&found, this](auto less) {
        std::stable_sort(found.begin(), found.end(), [&less, this](const Track *a, const Track *b) {
            return m_ascending ? less(a, b) : less(b, a);
        });
    };
    const auto byText = [&by](auto text) {
        const QCollator collate = collator();
        QHash<const Track *, QCollatorSortKey> keys;
        const auto keyOf = [&keys, &collate, &text](const Track *track) -> const QCollatorSortKey & {
            auto item = keys.constFind(track);
            if (item == keys.constEnd()) {
                item = keys.insert(track, collate.sortKey(text(track)));
            }
            return *item;
        };
        by([&keyOf](const Track *a, const Track *b) {
            const QCollatorSortKey left = keyOf(a);
            return left < keyOf(b);
        });
    };
    switch (m_sort) {
    case ByTitle:
        byText([](const Track *track) { return track->shownTitle(); });
        break;
    case ByArtist:
        byText([](const Track *track) { return track->shownArtist(); });
        break;
    case ByDuration:
        by([](const Track *a, const Track *b) { return a->duration < b->duration; });
        break;
    case ByPlays:
        by([](const Track *a, const Track *b) { return a->playCount < b->playCount; });
        break;
    case ByLastPlayed:
        by([](const Track *a, const Track *b) { return a->lastPlayed < b->lastPlayed; });
        break;
    case ByRating:
        by([](const Track *a, const Track *b) { return a->rating < b->rating; });
        break;
    default:
        if (m_ascending) {
            std::reverse(found.begin(), found.end());
        }
        break;
    }
    result.reserve(static_cast<qsizetype>(found.size()));
    for (const Track *track : found) {
        result.append(track->id);
    }
    return result;
}

QList<qint64> SongList::everything(int sort, bool ascending)
{
    SongList list;
    list.m_sort = sort;
    list.m_ascending = ascending;
    return list.wanted();
}

void SongList::update()
{
    m_scheduled = false;
    const QList<qint64> next = wanted();
    double total = 0.0;
    for (const qint64 id : next) {
        total += m_library->track(id)->duration / 1000.0;
    }
    if (total != m_total) {
        m_total = total;
        emit summaryChanged();
    }
    if (next == m_ids) {
        return;
    }

    // A few songs more or less are inserted and removed one by one; anything else is a new list.
    const QSet<qint64> after(next.begin(), next.end());
    const QSet<qint64> before(m_ids.begin(), m_ids.end());
    QList<qint64> keptBefore;
    QList<qint64> keptAfter;
    std::copy_if(m_ids.begin(), m_ids.end(), std::back_inserter(keptBefore), [&after](qint64 id) { return after.contains(id); });
    std::copy_if(next.begin(), next.end(), std::back_inserter(keptAfter), [&before](qint64 id) { return before.contains(id); });
    const qsizetype changes = m_ids.size() + next.size() - 2 * keptBefore.size();
    if (keptBefore != keptAfter || changes > 40 || after.size() != next.size()) {
        beginResetModel();
        m_ids = next;
        endResetModel();
        return;
    }
    for (int row = size() - 1; row >= 0; --row) {
        if (!after.contains(m_ids[row])) {
            beginRemoveRows({}, row, row);
            m_ids.removeAt(row);
            endRemoveRows();
        }
    }
    for (int row = 0; row < next.size(); ++row) {
        if (row >= m_ids.size() || m_ids[row] != next[row]) {
            beginInsertRows({}, row, row);
            m_ids.insert(row, next[row]);
            endInsertRows();
        }
    }
}

void SongList::play(int row) const
{
    services().player.playTracks(m_ids, row);
}

void SongList::playShuffled() const
{
    if (m_ids.isEmpty()) {
        return;
    }
    services().queue.setShuffled(true);
    services().player.playTracks(m_ids, static_cast<int>(std::random_device{}() % m_ids.size()));
}

void SongList::playNext() const
{
    services().queue.insertNext(m_ids);
}

void SongList::enqueue() const
{
    services().queue.append(m_ids);
}

int SongList::rowOf(double track) const
{
    return static_cast<int>(m_ids.indexOf(static_cast<qint64>(track)));
}

// --- folders and artists --------------------------------------------------------------------

GroupList::GroupList(QObject *parent)
    : QAbstractListModel(parent)
{
    connect(&services().library, &Library::tracksReset, this, &GroupList::scheduleUpdate);
    connect(&services().library, &Library::trackChanged, this, &GroupList::scheduleUpdate);
    scheduleUpdate();
}

void GroupList::scheduleUpdate()
{
    if (!m_scheduled) {
        m_scheduled = true;
        QMetaObject::invokeMethod(this, &GroupList::update, Qt::QueuedConnection);
    }
}

void GroupList::setKind(Kind kind)
{
    if (m_kind != kind) {
        m_kind = kind;
        emit kindChanged();
        scheduleUpdate();
    }
}

void GroupList::setSearch(const QString &search)
{
    if (m_search != search) {
        m_search = search;
        emit searchChanged();
        update();
    }
}

void GroupList::update()
{
    m_scheduled = false;
    std::vector<const Track *> tracks;
    for (const Track &track : services().library.tracks()) {
        if (!track.missing) {
            tracks.push_back(&track);
        }
    }
    std::sort(tracks.begin(), tracks.end(), [](const Track *a, const Track *b) { return a->mtime > b->mtime; });

    QHash<QString, Group> groups;
    for (const Track *track : tracks) {
        const QString key = m_kind == Folders ? track->folder() : track->shownArtist();
        Group &group = groups[key];
        group.key = key;
        ++group.songs;
        group.seconds += track->duration / 1000.0;
        if (track->hasCover && group.covers.size() < 4) {
            group.covers.append(coverUrl(*track));
        }
    }
    const QStringList words = foldText(m_search).split(u' ', Qt::SkipEmptyParts);
    const QCollator collate = collator();
    std::vector<Group> rows;
    for (Group group : groups) {
        if (m_kind == Folders) {
            group.name = group.key.isEmpty() ? QDir(services().library.root()).dirName() : group.key.section(u'/', -1);
            group.parent = group.key.section(u'/', 0, -2);
        } else {
            group.name = group.key.isEmpty() ? tr("Unknown artist") : group.key;
        }
        const QString text = foldText(group.name);
        if (std::all_of(words.begin(), words.end(), [&text](const QString &word) { return text.contains(word); })) {
            rows.push_back(group);
        }
    }
    std::sort(rows.begin(), rows.end(), [this, &collate](const Group &a, const Group &b) {
        if (a.key.isEmpty() != b.key.isEmpty()) {
            return m_kind == Folders ? a.key.isEmpty() : b.key.isEmpty();
        }
        return collate.compare(m_kind == Folders ? a.key : a.name, m_kind == Folders ? b.key : b.name) < 0;
    });

    if (rows.size() == m_rows.size()
        && std::equal(rows.begin(), rows.end(), m_rows.begin(), [](const Group &a, const Group &b) { return a.key == b.key; })) {
        for (std::size_t row = 0; row < rows.size(); ++row) {
            if (!(rows[row] == m_rows[row])) {
                m_rows[row] = rows[row];
                emit dataChanged(index(static_cast<int>(row)), index(static_cast<int>(row)));
            }
        }
        return;
    }
    beginResetModel();
    m_rows = std::move(rows);
    endResetModel();
    emit countChanged();
}

QString GroupList::keyAt(int row) const
{
    return data(index(row), KeyRole).toString();
}

QString GroupList::nameAt(int row) const
{
    return data(index(row), NameRole).toString();
}

int GroupList::rowOf(const QString &key) const
{
    const auto found = std::find_if(m_rows.begin(), m_rows.end(), [&key](const Group &group) { return group.key == key; });
    return found == m_rows.end() ? -1 : static_cast<int>(found - m_rows.begin());
}

QHash<int, QByteArray> GroupList::roleNames() const
{
    return {{KeyRole, "key"},     {NameRole, "name"},     {ParentRole, "parentName"},
            {SongsRole, "songs"}, {CoversRole, "covers"}, {SecondsRole, "seconds"}};
}

QVariant GroupList::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= count()) {
        return {};
    }
    const Group &group = m_rows[index.row()];
    switch (role) {
    case KeyRole:
        return group.key;
    case Qt::DisplayRole:
    case NameRole:
        return group.name;
    case ParentRole:
        return group.parent;
    case SongsRole:
        return group.songs;
    case CoversRole:
        return group.covers;
    case SecondsRole:
        return group.seconds;
    default:
        return {};
    }
}

} // namespace Puls
