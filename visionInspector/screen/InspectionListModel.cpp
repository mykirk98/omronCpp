#include "InspectionListModel.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include <QByteArray>
#include <QHash>
#include <QMetaObject>
#include <QModelIndex>
#include <QString>
#include <QVariant>
#include <Qt>

#include "ImageProvider.h"
#include "InspectionItem.h"
#include "InspectionResult.h"
#include "Summary.h"

using namespace Qt::StringLiterals;

namespace
{
/**
 * @brief What QML can ask of a line.
 */
enum class Role : int
{
    Number = Qt::UserRole,
    Name,
    Thumbnail,
    Inspected,
    Unreadable,
    BadgeText,
    BadgeKind,
    MismatchText
};

/**
 * @brief The small label of a line that shows its verdict.
 */
struct Badge
{
    QString text; ///< What a person reads
    QString kind; ///< What QML chooses the color by
};

/**
 * @brief Lines that follow each other in the list.
 */
struct LineRange
{
    int iFirst = 0; ///< Position of the first line, from 0
    int iLast = 0;  ///< Position of the last line
};
} // namespace

/** @brief Look up the badge of a result, which is empty for an image that was not inspected or could not be read. */
static Badge GetBadge(const std::optional<CInspectionResult>& result)
{
    if (!result)
    {
        return {};
    }

    switch (result->GetVerdict())
    {
    case Verdict::Ok:
        return {.text = u"OK"_s, .kind = u"ok"_s};
    case Verdict::Ng:
        return {.text = u"NG"_s, .kind = u"ng"_s};
    case Verdict::NotJudged:
        return {.text = u"–"_s, .kind = u"none"_s};
    case Verdict::Unreadable:
        return {};
    }

    return {};
}

/** @brief Name what is wrong with the verdict of an image, or give an empty text when nothing is. */
static QString GetMismatchText(const InspectionItem& item)
{
    const std::optional<Mismatch> mismatch = GetMismatch(item);
    if (!mismatch)
    {
        return {};
    }

    return mismatch == Mismatch::Missed ? u"놓침"_s : u"잘못 봄"_s;
}

/** @brief Join the positions of new results to as few ranges as possible, of which the last one ends with the newest result. */
static std::vector<LineRange> FindRanges(const std::map<size_t, CInspectionResult>& results, size_t newestResult)
{
    std::vector<LineRange> ranges;
    const auto add = [&ranges](const auto& positionAndResult) {
        const int iRow = static_cast<int>(positionAndResult.first);
        if (ranges.empty() || ranges.back().iLast + 1 != iRow)
        {
            ranges.push_back({.iFirst = iRow, .iLast = iRow});
        }
        ranges.back().iLast = iRow;
    };

    const auto behindNewest = results.upper_bound(newestResult);
    std::for_each(behindNewest, results.end(), add);
    std::for_each(results.begin(), behindNewest, add);
    return ranges;
}

const std::vector<InspectionItem>& CInspectionListModel::GetItems() const noexcept
{
    return m_items;
}

const Summary& CInspectionListModel::GetSummary() const noexcept
{
    return m_summary;
}

int CInspectionListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_items.size());
}

QVariant CInspectionListModel::data(const QModelIndex& index, int iRole) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
    {
        return {};
    }

    const InspectionItem& item = m_items[static_cast<size_t>(index.row())];
    switch (static_cast<Role>(iRole))
    {
    case Role::Number:
        return index.row() + 1;
    case Role::Name:
        return QString::fromStdString(item.sName);
    case Role::Thumbnail:
        return MakeImageUrl(item.file);
    case Role::Inspected:
        return item.result.has_value();
    case Role::Unreadable:
        return IsUnreadable(item);
    case Role::BadgeText:
        return GetBadge(item.result).text;
    case Role::BadgeKind:
        return GetBadge(item.result).kind;
    case Role::MismatchText:
        return GetMismatchText(item);
    }

    return {};
}

QHash<int, QByteArray> CInspectionListModel::roleNames() const
{
    return {
        {static_cast<int>(Role::Number), "number"},
        {static_cast<int>(Role::Name), "name"},
        {static_cast<int>(Role::Thumbnail), "thumbnail"},
        {static_cast<int>(Role::Inspected), "inspected"},
        {static_cast<int>(Role::Unreadable), "unreadable"},
        {static_cast<int>(Role::BadgeText), "badgeText"},
        {static_cast<int>(Role::BadgeKind), "badgeKind"},
        {static_cast<int>(Role::MismatchText), "mismatchText"},
    };
}

// The three functions below run on the thread that changes the list, and only leave their change for the thread of this
// object. The screen needs longer to show a change than an image that cannot be read needs to be judged. With an event for
// each change, the events would pile up, and a press of a button would wait behind all of them.

void CInspectionListModel::OnListReplaced(const std::vector<InspectionItem>& items, const Summary& summary)
{
    WaitingChanges changes;
    changes.newList = items;
    changes.summary = summary;

    // The lock ends before `changes`, so what is obsolete now is freed without it.
    const std::scoped_lock lock{m_mutex};
    std::swap(m_waiting, changes);
    QueueShowing();
}

void CInspectionListModel::OnItemAppended(const InspectionItem& item, const Summary& summary)
{
    InspectionItem newItem = item;

    const std::scoped_lock lock{m_mutex};
    if (newItem.result && !m_waiting.results.empty())
    {
        // It is newer than the waiting results, so it has to be told after them.
        m_waiting.newestResult = summary.imageCount - 1;
        m_waiting.results.insert_or_assign(m_waiting.newestResult, *newItem.result);
    }
    m_waiting.newItems.push_back(std::move(newItem));
    m_waiting.summary = summary;
    QueueShowing();
}

void CInspectionListModel::OnItemJudged(size_t index, const CInspectionResult& result, const Summary& summary)
{
    CInspectionResult newResult = result;

    const std::scoped_lock lock{m_mutex};
    m_waiting.results.insert_or_assign(index, std::move(newResult));
    m_waiting.newestResult = index;
    m_waiting.summary = summary;
    QueueShowing();
}

void CInspectionListModel::QueueShowing()
{
    if (m_bShowingQueued)
    {
        return;
    }

    // Queued under the lock, so what is queued after a report runs after the report shows. Qt drops it when this object is destroyed first.
    QMetaObject::invokeMethod(this, &CInspectionListModel::ShowChanges, Qt::QueuedConnection);
    m_bShowingQueued = true;
}

CInspectionListModel::WaitingChanges CInspectionListModel::TakeChanges()
{
    const std::scoped_lock lock{m_mutex};
    m_bShowingQueued = false;
    return std::exchange(m_waiting, WaitingChanges{});
}

void CInspectionListModel::ShowChanges()
{
    WaitingChanges changes = TakeChanges();
    const bool bReplaced = changes.newList.has_value();
    const std::vector<LineRange> judged = FindRanges(changes.results, changes.newestResult);

    m_summary = changes.summary;
    if (bReplaced)
    {
        ReplaceList(std::move(*changes.newList));
    }
    const int iFirstNew = rowCount();
    AppendItems(std::move(changes.newItems));
    for (auto& [index, result] : changes.results)
    {
        m_items.at(index).result = std::move(result);
    }
    for (const LineRange& range : judged)
    {
        emit dataChanged(createIndex(range.iFirst, 0), createIndex(range.iLast, 0));
    }

    // These signals come after all changes, so whoever hears of one change finds all of them.
    if (bReplaced)
    {
        emit ListReplaced();
    }
    if (iFirstNew < rowCount())
    {
        emit ItemsAppended(iFirstNew, rowCount() - 1);
    }
    for (const LineRange& range : judged)
    {
        emit ItemsJudged(range.iFirst, range.iLast);
    }
}

void CInspectionListModel::ReplaceList(std::vector<InspectionItem> items)
{
    beginResetModel();
    m_items = std::move(items);
    endResetModel();
}

void CInspectionListModel::AppendItems(std::vector<InspectionItem> items)
{
    if (items.empty())
    {
        return;
    }

    const int iFirst = rowCount();
    beginInsertRows({}, iFirst, iFirst + static_cast<int>(items.size()) - 1);
    std::ranges::move(items, std::back_inserter(m_items));
    endInsertRows();
}
