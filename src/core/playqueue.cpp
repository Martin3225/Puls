#include "playqueue.h"

#include "library.h"

#include <QRandomGenerator>

#include <algorithm>
#include <utility>

namespace Puls
{

PlayQueue::PlayQueue(Library *library, QObject *parent)
    : TrackModel(library, parent)
{
    connect(this, &PlayQueue::changed, this, &PlayQueue::nextTrackChanged);
    connect(this, &PlayQueue::currentIndexChanged, this, &PlayQueue::nextTrackChanged);
}

qint64 PlayQueue::trackAt(int row) const
{
    const Entry *found = entryAt(row);
    return found ? found->track : 0;
}

const PlayQueue::Entry *PlayQueue::entryAt(int row) const
{
    return row >= 0 && row < size() ? &m_entries[row] : nullptr;
}

const PlayQueue::Entry *PlayQueue::entry(quint64 id) const
{
    const auto found = std::find_if(m_entries.begin(), m_entries.end(), [id](const Entry &item) { return item.id == id; });
    return found == m_entries.end() ? nullptr : &*found;
}

void PlayQueue::updateCurrent(int row)
{
    if (m_current != row) {
        m_current = row;
        emit currentIndexChanged();
    }
}

void PlayQueue::shuffleRest()
{
    // The current song goes first, everything else follows in random order.
    if (m_current > 0) {
        std::rotate(m_entries.begin(), m_entries.begin() + m_current, m_entries.begin() + m_current + 1);
    }
    std::shuffle(m_entries.begin() + (m_current >= 0 ? 1 : 0), m_entries.end(), *QRandomGenerator::global());
}

void PlayQueue::assign(const QList<qint64> &tracks, int start)
{
    beginResetModel();
    m_entries.clear();
    m_entries.reserve(static_cast<std::size_t>(tracks.size()));
    for (const qint64 track : tracks) {
        m_entries.push_back({++m_lastId, track, static_cast<double>(m_entries.size()), false});
    }
    m_current = start >= 0 && start < size() ? start : -1;
    m_resumeAt = 0;
    if (m_shuffled) {
        shuffleRest();
        m_current = m_current >= 0 ? 0 : -1;
    }
    endResetModel();
    emit currentIndexChanged();
    emit changed();
}

void PlayQueue::insert(int row, const QList<qint64> &tracks, double order, double step)
{
    if (tracks.isEmpty()) {
        return;
    }
    beginInsertRows({}, row, row + static_cast<int>(tracks.size()) - 1);
    std::vector<Entry> fresh;
    for (const qint64 track : tracks) {
        fresh.push_back({++m_lastId, track, order, false});
        order += step;
    }
    m_entries.insert(m_entries.begin() + row, fresh.begin(), fresh.end());
    endInsertRows();
    if (m_current >= row) {
        updateCurrent(m_current + static_cast<int>(tracks.size()));
    } else if (m_current < 0 && m_resumeAt > row) {
        m_resumeAt += static_cast<int>(tracks.size());
    }
    emit changed();
}

int PlayQueue::insertNext(const QList<qint64> &tracks)
{
    const int row = m_current >= 0 ? m_current + 1 : std::min(m_resumeAt, size());
    const double before = row > 0 ? m_entries[row - 1].order : -1.0;
    // Squeeze in right behind the current song, also in the unshuffled order.
    double after = before + 1.0;
    for (const Entry &item : m_entries) {
        if (item.order > before) {
            after = std::min(after, item.order);
        }
    }
    const double step = (after - before) / static_cast<double>(tracks.size() + 1);
    insert(row, tracks, before + step, step);
    return row;
}

void PlayQueue::append(const QList<qint64> &tracks)
{
    double last = -1.0;
    for (const Entry &item : m_entries) {
        last = std::max(last, item.order);
    }
    insert(size(), tracks, last + 1.0, 1.0);
}

void PlayQueue::removeAt(int row)
{
    if (!entryAt(row)) {
        return;
    }
    beginRemoveRows({}, row, row);
    m_entries.erase(m_entries.begin() + row);
    endRemoveRows();
    if (row == m_current) {
        m_resumeAt = row;
        updateCurrent(-1);
    } else if (row < m_current) {
        updateCurrent(m_current - 1);
    } else if (m_current < 0 && row < m_resumeAt) {
        --m_resumeAt;
    }
    emit changed();
}

void PlayQueue::move(int from, int to)
{
    if (from == to || !entryAt(from) || !entryAt(to)) {
        return;
    }
    beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
    const auto begin = m_entries.begin();
    if (from < to) {
        std::rotate(begin + from, begin + from + 1, begin + to + 1);
    } else {
        std::rotate(begin + to, begin + from, begin + from + 1);
    }
    endMoveRows();
    if (!m_shuffled) {
        for (int row = 0; row < size(); ++row) {
            m_entries[row].order = row;
        }
    }
    if (m_current == from) {
        updateCurrent(to);
    } else if (from < m_current && to >= m_current) {
        updateCurrent(m_current - 1);
    } else if (from > m_current && to <= m_current) {
        updateCurrent(m_current + 1);
    }
    emit changed();
}

void PlayQueue::clearOthers()
{
    beginResetModel();
    const Entry *now = current();
    std::vector<Entry> kept;
    if (now) {
        kept.push_back(*now);
    }
    m_entries = std::move(kept);
    m_current = m_entries.empty() ? -1 : 0;
    m_resumeAt = 0;
    endResetModel();
    emit currentIndexChanged();
    emit changed();
}

bool PlayQueue::setCurrent(quint64 id)
{
    const Entry *found = entry(id);
    if (!found) {
        return false;
    }
    updateCurrent(static_cast<int>(found - m_entries.data()));
    return true;
}

void PlayQueue::markBroken(quint64 id)
{
    for (Entry &item : m_entries) {
        if (item.id == id && !item.broken) {
            item.broken = true;
            emit nextTrackChanged();
        }
    }
}

void PlayQueue::forgive()
{
    bool any = false;
    for (Entry &item : m_entries) {
        any |= std::exchange(item.broken, false);
    }
    if (any) {
        emit changed();
    }
}

const PlayQueue::Entry *PlayQueue::following(bool automatic) const
{
    if (const Entry *now = current(); automatic && m_repeat == Repeat::One && now && !now->broken) {
        return now;
    }
    const int start = m_current >= 0 ? m_current + 1 : m_resumeAt;
    for (int row = start; row < size(); ++row) {
        if (!m_entries[row].broken) {
            return &m_entries[row];
        }
    }
    if (m_repeat != Repeat::Off) {
        for (int row = 0; row < std::min(start, size()); ++row) {
            if (!m_entries[row].broken) {
                return &m_entries[row];
            }
        }
    }
    return nullptr;
}

qint64 PlayQueue::nextTrack() const
{
    const Entry *entry = following(true);
    return entry ? entry->track : 0;
}

const PlayQueue::Entry *PlayQueue::preceding() const
{
    for (int row = (m_current >= 0 ? m_current : m_resumeAt) - 1; row >= 0; --row) {
        if (!m_entries[row].broken) {
            return &m_entries[row];
        }
    }
    return nullptr;
}

void PlayQueue::setShuffled(bool shuffled)
{
    if (m_shuffled == shuffled) {
        return;
    }
    m_shuffled = shuffled;
    const quint64 playing = current() ? current()->id : 0;
    beginResetModel();
    if (shuffled) {
        shuffleRest();
    } else {
        std::stable_sort(m_entries.begin(), m_entries.end(), [](const Entry &a, const Entry &b) { return a.order < b.order; });
    }
    const Entry *found = playing ? entry(playing) : nullptr;
    m_current = found ? static_cast<int>(found - m_entries.data()) : -1;
    m_resumeAt = 0;
    endResetModel();
    emit currentIndexChanged();
    emit modeChanged();
    emit changed();
}

void PlayQueue::setRepeat(Repeat repeat)
{
    if (m_repeat != repeat) {
        m_repeat = repeat;
        emit modeChanged();
        emit changed();
    }
}

void PlayQueue::cycleRepeat()
{
    setRepeat(m_repeat == Repeat::Off ? Repeat::All : m_repeat == Repeat::All ? Repeat::One : Repeat::Off);
}

QVariantMap PlayQueue::save() const
{
    QVariantList tracks;
    QVariantList orders;
    for (const Entry &item : m_entries) {
        tracks.append(item.track);
        orders.append(item.order);
    }
    return {{"tracks", tracks}, {"orders", orders}, {"current", m_current}, {"shuffled", m_shuffled},
            {"repeat", static_cast<int>(m_repeat)}};
}

bool PlayQueue::restore(const QVariantMap &state)
{
    const QVariantList tracks = state.value("tracks").toList();
    const QVariantList orders = state.value("orders").toList();
    const int current = state.value("current", -1).toInt();
    beginResetModel();
    m_entries.clear();
    m_current = -1;
    bool found = false;
    for (qsizetype i = 0; i < tracks.size(); ++i) {
        const qint64 track = tracks[i].toLongLong();
        if (m_library) {
            const Track *known = m_library->track(track);
            if (!known || known->missing) {
                continue;
            }
        }
        if (current >= 0 && i >= current && m_current < 0) {
            m_current = size();
            found = i == current;
        }
        m_entries.push_back({++m_lastId, track, i < orders.size() ? orders[i].toDouble() : static_cast<double>(i), false});
    }
    if (current >= 0 && m_current < 0 && size() > 0) {
        m_current = 0; // nothing is left after it
    }
    m_shuffled = state.value("shuffled").toBool();
    m_repeat = static_cast<Repeat>(std::clamp(state.value("repeat").toInt(), 0, 2));
    endResetModel();
    emit currentIndexChanged();
    emit modeChanged();
    emit changed();
    return found;
}

} // namespace Puls
