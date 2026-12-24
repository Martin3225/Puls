#include "mixlist.h"

#include "core/trackmodel.h"
#include "services.h"
#include "songlist.h"

#include <QDateTime>
#include <QJsonDocument>

#include <algorithm>

namespace Puls
{
namespace
{

qint64 now()
{
    return QDateTime::currentMSecsSinceEpoch();
}

} // namespace

MixList::MixList(Services &services, QObject *parent)
    : QAbstractListModel(parent)
    , m_services(services)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(400);
    connect(&m_timer, &QTimer::timeout, this, &MixList::refresh);
    connect(&services.library, &Library::tracksReset, this, &MixList::scheduleRefresh);
    connect(&services.library, &Library::trackChanged, this, &MixList::scheduleRefresh);
    connect(&services.library, &Library::trackAnalysed, this, &MixList::scheduleRefresh);
    load();
}

QStringList MixList::groups() const
{
    QStringList groups;
    for (const Mix &mix : m_mixes) {
        if (!groups.contains(mix.group)) {
            groups.append(mix.group);
        }
    }
    return groups;
}

void MixList::load()
{
    beginResetModel();
    m_mixes.clear();
    const auto add = [this](const char *key, const QString &group, const QString &name, const QString &note, const char *icon, MixRules rules) {
        m_mixes.push_back({QString::fromLatin1(key), name, note, QString::fromLatin1(icon), group, std::move(rules)});
    };
    using Order = MixRules::Order;
    const QString chance = tr("Random");
    add("random", chance, tr("Completely random"), tr("Everything, no rules"), "shuffle", {.order = Order::Random, .limit = 0});
    add("clever", chance, tr("Mix for me"), tr("Favourites and long unheard songs go first"), "mix", {});

    const QString mood = tr("By mood");
    add("calm", mood, tr("Calm"), tr("Quiet and slow"), "wave", {.moods = {QStringLiteral("Calm")}, .energyTo = 0.36});
    add("focus", mood, tr("Focus"), tr("Flows without disturbing"), "clock",
        {.moods = {QStringLiteral("Focus")}, .energyFrom = 0.18, .energyTo = 0.52, .brightnessTo = 0.55});
    add("energy", mood, tr("Energetic"), tr("Fast and loud"), "play", {.moods = {QStringLiteral("Energetic"), QStringLiteral("Workout")}, .energyFrom = 0.66});
    add("happy", mood, tr("Happy"), tr("Bright sound and a brisk tempo"), "star", {.moods = {QStringLiteral("Happy")}, .energyFrom = 0.45, .brightnessFrom = 0.5, .tempoFrom = 100});
    add("dark", mood, tr("Dark"), tr("Deep sound with tension"), "volume", {.moods = {QStringLiteral("Dark")}, .energyFrom = 0.35, .brightnessTo = 0.36});
    add("sad", mood, tr("Melancholic"), tr("Slow and muted"), "heart",
        {.moods = {QStringLiteral("Sad"), QStringLiteral("Nostalgic")}, .energyTo = 0.45, .brightnessTo = 0.45, .tempoTo = 105});

    const QString habit = tr("By listening");
    add("usual", habit, tr("What I usually play now"), tr("By the hour and the day"), "clock", {.order = Order::Usual});
    add("most", habit, tr("Most played"), tr("From the most frequent"), "stats", {.order = Order::MostPlayed, .playsFrom = 1});
    add("liked", habit, tr("Favourites"), tr("With a heart or at least four stars"), "heart-filled", {.limit = 0, .liked = true});
    add("forgotten", habit, tr("Long unheard"), tr("Played, but not in the last two months"), "restore",
        {.order = Order::LongestUnheard, .playsFrom = 1, .unheardDays = 60});
    add("unheard", habit, tr("Never played"), tr("Waiting to be heard for the first time"), "info", {.order = Order::Random, .playsTo = 0});
    add("new", habit, tr("Recently added"), tr("In the last two months"), "download", {.order = Order::Newest, .limit = 0, .addedWithinDays = 60});
    add("year", habit, tr("A year ago"), tr("What played around this day last year"), "calendar", {.limit = 0});

    m_services.database.attempt([this] {
        Statement query = m_services.database.prepare("SELECT id, name, rules FROM playlists WHERE rules != '' ORDER BY name COLLATE NOCASE");
        while (query.step()) {
            Mix mix;
            mix.key = QStringLiteral("own/%1").arg(query.integer(0));
            mix.name = query.text(1);
            mix.note = tr("By your own rules");
            mix.icon = QStringLiteral("sort");
            mix.group = tr("My mixes");
            mix.rules = MixRules::fromJson(QJsonDocument::fromJson(query.text(2).toUtf8()).object());
            mix.own = true;
            m_mixes.push_back(std::move(mix));
        }
    });
    endResetModel();
    emit groupsChanged();
    scheduleRefresh();
}

void MixList::setActive(bool active)
{
    if (m_active != active) {
        m_active = active;
        emit activeChanged();
        if (m_active && m_stale) {
            refresh();
        }
    }
}

void MixList::scheduleRefresh()
{
    m_stale = true;
    if (m_active && !m_timer.isActive()) {
        m_timer.start();
    }
}

void MixList::refresh()
{
    m_stale = false;
    const qint64 time = now();
    for (std::size_t row = 0; row < m_mixes.size(); ++row) {
        Mix &mix = m_mixes[row];
        const QList<qint64> songs = songsOf(mix);
        mix.songs = mix.rules.limit > 0 ? countMatches(mix.rules, m_services.library, m_services.database, time) : static_cast<int>(songs.size());
        QStringList covers;
        for (const qint64 id : songs) {
            const Track *track = m_services.library.track(id);
            if (track && track->hasCover) {
                covers.append(coverUrl(*track));
            }
            if (covers.size() == 4) {
                break;
            }
        }
        mix.covers = covers;
    }
    if (!m_mixes.empty()) {
        emit dataChanged(index(0), index(rowCount() - 1), {SongsRole, CoversRole});
    }
}

int MixList::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_mixes.size());
}

QVariant MixList::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }
    const Mix &mix = m_mixes[index.row()];
    switch (role) {
    case KeyRole:
        return mix.key;
    case Qt::DisplayRole:
    case NameRole:
        return mix.name;
    case NoteRole:
        return mix.note;
    case IconRole:
        return mix.icon;
    case SongsRole:
        return mix.songs;
    case CoversRole:
        return mix.covers;
    case GroupRole:
        return mix.group;
    case OwnRole:
        return mix.own;
    default:
        return {};
    }
}

QHash<int, QByteArray> MixList::roleNames() const
{
    return {
        {KeyRole, "key"}, {NameRole, "name"}, {NoteRole, "note"}, {IconRole, "iconName"}, {SongsRole, "songs"}, {CoversRole, "covers"}, {GroupRole, "group"}, {OwnRole, "own"},
    };
}

const MixList::Mix *MixList::find(const QString &key) const
{
    const auto found = std::find_if(m_mixes.begin(), m_mixes.end(), [&key](const Mix &mix) { return mix.key == key; });
    return found == m_mixes.end() ? nullptr : &*found;
}

QList<qint64> MixList::songsOf(const Mix &mix)
{
    MixRules rules = mix.rules;
    if (mix.key == u"year") {
        const QDateTime middle = QDateTime::currentDateTime().addYears(-1);
        rules.heardFromMs = middle.addDays(-15).toMSecsSinceEpoch();
        rules.heardToMs = middle.addDays(15).toMSecsSinceEpoch();
    }
    return makeMix(rules, m_services.library, m_services.database, now(), m_random);
}

void MixList::play(const QString &key)
{
    const Mix *mix = find(key);
    const QList<qint64> songs = mix ? songsOf(*mix) : QList<qint64>();
    if (songs.isEmpty()) {
        m_services.app.notify(tr("No song matches this mix now"));
        return;
    }
    m_services.player.playTracks(songs, 0);
}

void MixList::fill(const QString &key, SongList *list)
{
    const Mix *mix = find(key);
    if (mix && list) {
        list->setTracks(songsOf(*mix));
    }
}

void MixList::playSimilar(double track)
{
    const auto id = static_cast<qint64>(track);
    MixRules rules;
    rules.order = MixRules::Order::Similar;
    rules.similarTo = id;
    rules.limit = 60;
    QList<qint64> songs = makeMix(rules, m_services.library, m_services.database, now(), m_random);
    if (songs.isEmpty()) {
        return;
    }
    if (m_services.player.trackId() == id) {
        // The song goes on, the similar ones come after it.
        m_services.queue.clearOthers();
        m_services.queue.append(songs);
    } else {
        songs.prepend(id);
        m_services.player.playTracks(songs, 0);
    }
    if (const Track *found = m_services.library.track(id)) {
        m_services.app.notify(tr("Playing %1 and similar songs").arg(found->shownTitle()));
    }
}

QString MixList::nameOf(const QString &key) const
{
    const Mix *mix = find(key);
    return mix ? mix->name : QString();
}

bool MixList::isFixed(const QString &key) const
{
    const Mix *mix = find(key);
    return mix && (mix->rules.order == MixRules::Order::Newest || mix->rules.order == MixRules::Order::MostPlayed || mix->rules.order == MixRules::Order::LongestUnheard);
}

MixGroup::MixGroup(QObject *parent)
    : QSortFilterProxyModel(parent)
{
    setSourceModel(&services().mixes);
}

void MixGroup::setGroup(const QString &group)
{
    if (m_group != group) {
        beginFilterChange();
        m_group = group;
        endFilterChange();
        emit groupChanged();
    }
}

bool MixGroup::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    return sourceModel()->index(row, 0, parent).data(MixList::GroupRole).toString() == m_group;
}

// --- own mixes ------------------------------------------------------------------------------

QVariantMap MixList::rulesOf(const QString &key) const
{
    const Mix *mix = find(key);
    return (mix ? mix->rules : MixRules()).toJson().toVariantMap();
}

int MixList::count(const QVariantMap &rules) const
{
    return countMatches(MixRules::fromJson(QJsonObject::fromVariantMap(rules)), m_services.library, m_services.database, now());
}

QString MixList::save(const QString &key, const QString &name, const QVariantMap &rules)
{
    const QString text = QString::fromUtf8(
        QJsonDocument(MixRules::fromJson(QJsonObject::fromVariantMap(rules)).toJson()).toJson(QJsonDocument::Compact));
    const QString clean = name.trimmed().isEmpty() ? tr("My mix") : name.trimmed();
    QString saved = key;
    m_services.database.attempt([&] {
        if (const Mix *mix = find(key); mix && mix->own) {
            m_services.database.run("UPDATE playlists SET name = ?, rules = ? WHERE id = ?", clean, text, key.section(u'/', 1).toLongLong());
        } else {
            m_services.database.run("INSERT INTO playlists (name, rules, created) VALUES (?, ?, ?)", clean, text, now());
            saved = QStringLiteral("own/%1").arg(m_services.database.lastInsertId());
        }
    });
    load();
    return saved;
}

void MixList::remove(const QString &key)
{
    if (const Mix *mix = find(key); mix && mix->own) {
        m_services.database.attempt([&] { m_services.database.run("DELETE FROM playlists WHERE id = ?", key.section(u'/', 1).toLongLong()); });
        load();
    }
}

} // namespace Puls
