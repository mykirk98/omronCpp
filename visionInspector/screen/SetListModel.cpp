#include "SetListModel.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <optional>
#include <utility>

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QModelIndex>
#include <QString>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <Qt>

#include "CameraDescriptor.h"
#include "CameraEvents.h"
#include "ImageProvider.h"
#include "LocalTime.h"
#include "SyncSet.h"

using namespace Qt::StringLiterals;

namespace
{
/**
 * @brief What QML can ask of a set.
 */
enum class Role : int
{
    NumberText = Qt::UserRole,
    MissingFlags,
    BadgeText,
    BadgeKind
};

/**
 * @brief What a person reads first about a set.
 */
struct Badge
{
    QString text; ///< How far apart the cameras captured, or how many of them did
    QString kind; ///< What QML chooses the color by
};
} // namespace

/** @brief Tell whether the set has an image of every camera. */
static bool IsComplete(const SyncSet& set) noexcept
{
    return sets::CountSaved(set) == set.shots.size();
}

/** @brief Write the number of a set as wide as those of the first 999 sets. */
static QString GetNumberText(const SyncSet& set)
{
    return QString::fromStdString(std::format("{:03}", set.number));
}

/** @brief Write how far apart cameras captured, or a dash when that could not be measured. */
static QString GetSpreadText(const std::optional<double>& milliseconds)
{
    return milliseconds ? QString::number(*milliseconds, 'f', 2) + u"ms"_s : u"—"_s;
}

/** @brief Judge a set by its missing cameras first and then by how far apart the others captured. */
static Badge GetBadge(const SyncSet& set, const std::optional<double>& milliseconds)
{
    if (!IsComplete(set))
    {
        return {.text = u"%1대만"_s.arg(sets::CountSaved(set)), .kind = u"ng"_s};
    }

    if (!milliseconds)
    {
        return {.text = GetSpreadText(milliseconds), .kind = u"none"_s};
    }

    return {.text = GetSpreadText(milliseconds), .kind = *milliseconds > sets::TARGET_SPREAD_MS ? u"ng"_s : u"ok"_s};
}

/** @brief Tell for each camera of a set whether it is missing. */
static QList<bool> GetMissingFlags(const SyncSet& set)
{
    QList<bool> flags;
    for (const SetShot& shot : set.shots)
    {
        flags.push_back(shot.missing.has_value());
    }

    return flags;
}

/** @brief Write which set an image belongs to and when its first signal was sent. */
static QString GetCaption(const SyncSet& set)
{
    const LocalTime& time = set.requestedAt;
    return u"묶음 "_s + GetNumberText(set) + QString::fromStdString(std::format(" · {:02}:{:02}:{:02}.{:03}", time.iHour, time.iMinute, time.iSecond, time.iMillisecond));
}

CSetListModel::CSetListModel(const CCameraEvents& events)
{
    connect(&events, &CCameraEvents::SetAdded, this, &CSetListModel::AddSet);
    connect(&events, &CCameraEvents::SetsCleared, this, &CSetListModel::RemoveSets);
    connect(&events, &CCameraEvents::CaptureChanged, this, [this](const std::optional<size_t>& capturingSetNumber) {
        if (!capturingSetNumber)
        {
            ShowLive();
        }
    });
}

void CSetListModel::View(int iIndex)
{
    if (iIndex >= 0 && iIndex < rowCount())
    {
        SetViewed(static_cast<size_t>(iIndex));
    }
}

void CSetListModel::ShowLive()
{
    SetViewed(std::nullopt);
}

QString CSetListModel::GetHeadText() const
{
    return u"동시 촬영 묶음 %1개"_s.arg(m_lines.size());
}

QString CSetListModel::GetWorstText() const
{
    if (m_lines.empty())
    {
        return {};
    }

    std::optional<double> worst;
    for (const Line& line : m_lines)
    {
        if (IsComplete(line.set))
        {
            // Nothing is less than every number.
            worst = std::max(worst, line.spread.milliseconds);
        }
    }

    return u"촬영 시각의 차이 가장 큰 값 <b>%1</b> · 목표 %2ms 이하"_s.arg(GetSpreadText(worst), QString::number(sets::TARGET_SPREAD_MS));
}

QString CSetListModel::GetSplitText() const
{
    const bool bSplit = std::ranges::any_of(m_lines, [](const Line& line) { return line.spread.bSplit && IsComplete(line.set); });
    return bSplit ? u"시계가 다른 카메라 사이는 재지 못함"_s : QString{};
}

int CSetListModel::GetViewedIndex() const noexcept
{
    return m_viewed ? static_cast<int>(*m_viewed) : -1;
}

QString CSetListModel::GetViewedText() const
{
    if (!m_viewed)
    {
        return {};
    }

    const SyncSet& set = m_lines[*m_viewed].set;
    return u"묶음 %1의 이미지 %2장"_s.arg(GetNumberText(set)).arg(sets::CountSaved(set));
}

QVariantList CSetListModel::GetViewedImages() const
{
    if (!m_viewed)
    {
        return {};
    }

    const SyncSet& set = m_lines[*m_viewed].set;
    const QString caption = GetCaption(set);
    QVariantList images;
    for (const SetShot& shot : set.shots)
    {
        if (!shot.missing)
        {
            images.push_back(QVariantMap{{"source", MakeImageUrl(shot.image)}, {"name", QString::fromStdString(GetCameraName(shot.camera))}, {"caption", caption}});
        }
    }

    return images;
}

int CSetListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_lines.size());
}

QVariant CSetListModel::data(const QModelIndex& index, int iRole) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
    {
        return {};
    }

    const Line& line = m_lines[static_cast<size_t>(index.row())];
    switch (static_cast<Role>(iRole))
    {
    case Role::NumberText:
        return GetNumberText(line.set);
    case Role::MissingFlags:
        return QVariant::fromValue(GetMissingFlags(line.set));
    case Role::BadgeText:
        return GetBadge(line.set, line.spread.milliseconds).text;
    case Role::BadgeKind:
        return GetBadge(line.set, line.spread.milliseconds).kind;
    }

    return {};
}

QHash<int, QByteArray> CSetListModel::roleNames() const
{
    return {
        {static_cast<int>(Role::NumberText), "numberText"},
        {static_cast<int>(Role::MissingFlags), "missingFlags"},
        {static_cast<int>(Role::BadgeText), "badgeText"},
        {static_cast<int>(Role::BadgeKind), "badgeKind"},
    };
}

void CSetListModel::AddSet(const SyncSet& set)
{
    const int iRow = rowCount();
    beginInsertRows({}, iRow, iRow);
    m_lines.push_back({.set = set, .spread = sets::MeasureSpread(set)});
    endInsertRows();
    emit HeadChanged();
}

void CSetListModel::RemoveSets()
{
    // Before the set that is shown goes away.
    ShowLive();

    beginResetModel();
    m_lines.clear();
    endResetModel();
    emit HeadChanged();
}

void CSetListModel::SetViewed(std::optional<size_t> viewed)
{
    if (std::exchange(m_viewed, viewed) != viewed)
    {
        emit ViewedChanged();
    }
}
