#include "CameraListModel.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include <QByteArray>
#include <QHash>
#include <QModelIndex>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <Qt>

#include "CameraActions.h"
#include "CameraDescriptor.h"
#include "CameraEvents.h"
#include "CameraFormat.h"
#include "CameraRow.h"
#include "CameraStatus.h"

using namespace Qt::StringLiterals;

namespace
{
/**
 * @brief What QML can ask of a line.
 */
enum class Role : int
{
    Serial = Qt::UserRole,
    Name,
    DetailText,
    StatusText,
    StatusKind,
    Checked,
    Checkable
};

/**
 * @brief How a line shows the status of its camera.
 */
struct StatusLabel
{
    QString text; ///< What a person reads
    QString kind; ///< What QML chooses the color by
};
} // namespace

/** @brief Look up how a line shows a status. */
static StatusLabel GetStatusLabel(CameraStatus status)
{
    switch (status)
    {
    case CameraStatus::Found:
        return {.text = u"찾음"_s, .kind = u"found"_s};
    case CameraStatus::Connecting:
        return {.text = u"연결하는 중"_s, .kind = u"connecting"_s};
    case CameraStatus::Connected:
        return {.text = u"연결됨"_s, .kind = u"connected"_s};
    case CameraStatus::Lost:
        return {.text = u"연결 끊김"_s, .kind = u"lost"_s};
    case CameraStatus::InUse:
        return {.text = u"사용 중"_s, .kind = u"inUse"_s};
    case CameraStatus::Inspecting:
        return {.text = u"검사 중"_s, .kind = u"inspecting"_s};
    }

    return {};
}

/** @brief Write the model and the port of a camera, and what its images are like once that is known. */
static QString GetDetailText(const CameraRow& row)
{
    QStringList details{QString::fromStdString(row.camera.sModelName), u"포트 %1"_s.arg(row.iPortNumber)};
    if (row.format)
    {
        details.append(u"%1×%2"_s.arg(row.format->iWidth).arg(row.format->iHeight));
        details.append(row.format->kind == PixelKind::Bayer8 ? u"컬러"_s : u"흑백"_s);
    }

    return details.join(u" · "_s);
}

/** @brief Tell which camera a line is about. */
static const std::string& GetSerialNumber(const CameraRow& row) noexcept
{
    return row.camera.sSerialNumber;
}

CCameraListModel::CCameraListModel(const CCameraEvents& events)
{
    connect(&events, &CCameraEvents::RosterChanged, this, &CCameraListModel::ShowRows);
}

void CCameraListModel::SetSearching(bool bSearching)
{
    if (bSearching == m_bSearching)
    {
        return;
    }

    m_bSearching = bSearching;
    if (!m_rows.empty())
    {
        emit dataChanged(index(0), index(rowCount() - 1), {static_cast<int>(Role::Checkable)});
    }
}

int CCameraListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant CCameraListModel::data(const QModelIndex& index, int iRole) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
    {
        return {};
    }

    const CameraRow& row = m_rows[static_cast<size_t>(index.row())];
    switch (static_cast<Role>(iRole))
    {
    case Role::Serial:
        return QString::fromStdString(row.camera.sSerialNumber);
    case Role::Name:
        return QString::fromStdString(GetCameraName(row.camera));
    case Role::DetailText:
        return GetDetailText(row);
    case Role::StatusText:
        return GetStatusLabel(row.status).text;
    case Role::StatusKind:
        return GetStatusLabel(row.status).kind;
    case Role::Checked:
        return row.bChecked;
    case Role::Checkable:
        return CanCheck(row.status, m_bSearching);
    }

    return {};
}

QHash<int, QByteArray> CCameraListModel::roleNames() const
{
    return {
        {static_cast<int>(Role::Serial), "serial"},
        {static_cast<int>(Role::Name), "name"},
        {static_cast<int>(Role::DetailText), "detailText"},
        {static_cast<int>(Role::StatusText), "statusText"},
        {static_cast<int>(Role::StatusKind), "statusKind"},
        {static_cast<int>(Role::Checked), "checked"},
        {static_cast<int>(Role::Checkable), "checkable"},
    };
}

void CCameraListModel::ShowRows(const std::vector<CameraRow>& rows)
{
    RemoveOthers(rows);
    for (size_t index = 0; index < rows.size(); ++index)
    {
        PlaceRow(static_cast<int>(index), rows[index]);
    }
}

void CCameraListModel::RemoveOthers(const std::vector<CameraRow>& rows)
{
    // From the end, so that the positions of the lines still to come stay the same.
    for (int iRow = rowCount() - 1; iRow >= 0; --iRow)
    {
        const auto row = m_rows.begin() + iRow;
        if (!std::ranges::contains(rows, GetSerialNumber(*row), GetSerialNumber))
        {
            beginRemoveRows({}, iRow, iRow);
            m_rows.erase(row);
            endRemoveRows();
        }
    }
}

void CCameraListModel::PlaceRow(int iRow, const CameraRow& row)
{
    const auto place = m_rows.begin() + iRow;
    // The cameras that stay keep their order, because their names do not change. So another camera here means that this one is new.
    if (place == m_rows.end() || GetSerialNumber(*place) != GetSerialNumber(row))
    {
        beginInsertRows({}, iRow, iRow);
        m_rows.insert(place, row);
        endInsertRows();
        return;
    }

    if (*place != row)
    {
        *place = row;
        emit dataChanged(index(iRow), index(iRow));
    }
}
