#include "InspectionListModel.h"

#include <cstddef>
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
} // namespace

/** @brief Tell whether an image was inspected but its file could not be read. */
static bool IsUnreadable(const InspectionItem& item) noexcept
{
    return item.result && item.result->GetVerdict() == Verdict::Unreadable;
}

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

// The three functions below run on the thread that changes the list. They touch no member and only queue a copy, which Qt
// hands over in the order of the calls and drops when this object is destroyed first.

void CInspectionListModel::OnListReplaced(const std::vector<InspectionItem>& items, const Summary& summary)
{
    QMetaObject::invokeMethod(this, [this, newItems = items, summary]() mutable { ReplaceList(std::move(newItems), summary); }, Qt::QueuedConnection);
}

void CInspectionListModel::OnItemAppended(const InspectionItem& item, const Summary& summary)
{
    QMetaObject::invokeMethod(this, [this, newItem = item, summary]() mutable { AppendItem(std::move(newItem), summary); }, Qt::QueuedConnection);
}

void CInspectionListModel::OnItemJudged(size_t index, const CInspectionResult& result, const Summary& summary)
{
    QMetaObject::invokeMethod(this, [this, index, newResult = result, summary]() mutable { SetResult(index, std::move(newResult), summary); }, Qt::QueuedConnection);
}

void CInspectionListModel::ReplaceList(std::vector<InspectionItem> items, const Summary& summary)
{
    beginResetModel();
    m_items = std::move(items);
    m_summary = summary;
    endResetModel();

    emit ListReplaced();
}

void CInspectionListModel::AppendItem(InspectionItem item, const Summary& summary)
{
    const int iRow = rowCount();
    beginInsertRows({}, iRow, iRow);
    m_items.push_back(std::move(item));
    m_summary = summary;
    endInsertRows();

    emit ItemAppended(iRow);
}

void CInspectionListModel::SetResult(size_t index, CInspectionResult result, const Summary& summary)
{
    m_items.at(index).result = std::move(result);
    m_summary = summary;
    const int iRow = static_cast<int>(index);
    const QModelIndex changed = createIndex(iRow, 0);
    emit dataChanged(changed, changed);

    emit ItemJudged(iRow);
}
