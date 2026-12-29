#include "VideoCellModel.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QModelIndex>
#include <QString>
#include <QVariant>
#include <Qt>

#include "CameraDescriptor.h"
#include "CameraEvents.h"
#include "CameraRow.h"
#include "CameraStatus.h"
#include "FrameRouter.h"

using namespace Qt::StringLiterals;

namespace
{
/**
 * @brief What QML can ask of a cell.
 */
enum class Role : int
{
    Serial = Qt::UserRole,
    Name,
    RateText,
    LostText,
    OverlayText,
    OverlayKind
};

/**
 * @brief What covers a video that stopped.
 */
struct Overlay
{
    QString text; ///< What a person reads, in two lines
    QString kind; ///< What QML chooses the color by
};
} // namespace

/** @brief Tell whether the window shows the video of a camera. */
static bool HasCell(const CameraRow& row) noexcept
{
    return row.bChecked && (row.status == CameraStatus::Connected || row.status == CameraStatus::Lost || row.status == CameraStatus::Inspecting);
}

/** @brief Write how many images arrive for a person to read. */
static QString GetRateText(double receivedPerSecond)
{
    return u"%1장/초"_s.arg(QString::number(receivedPerSecond, 'f', 1));
}

/** @brief Write how many images did not arrive, or give an empty text when all did. */
static QString GetLostText(uint64_t lostCount)
{
    return lostCount == 0 ? QString{} : u"받지 못함 %1장"_s.arg(lostCount);
}

/** @brief Look up what covers the video of a camera, which is empty while the video goes on. */
static Overlay GetOverlay(CameraStatus status)
{
    if (status == CameraStatus::Lost)
    {
        return {.text = u"연결 끊김\n다시 연결하는 중"_s, .kind = u"lost"_s};
    }

    if (status == CameraStatus::Inspecting)
    {
        return {.text = u"검사 작업 공간이 쓰는 중\n검사가 멈추면 영상이 다시 나옵니다"_s, .kind = u"inspecting"_s};
    }

    return {};
}

CVideoCellModel::CVideoCellModel(const CCameraEvents& events, CFrameRouter& router)
    : m_router{router}
{
    connect(&events, &CCameraEvents::RosterChanged, this, &CVideoCellModel::ShowRows);
    connect(&events, &CCameraEvents::StatsChanged, this, &CVideoCellModel::ShowStats);
}

int CVideoCellModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_cells.size());
}

QVariant CVideoCellModel::data(const QModelIndex& index, int iRole) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
    {
        return {};
    }

    const Cell& cell = m_cells[static_cast<size_t>(index.row())];
    switch (static_cast<Role>(iRole))
    {
    case Role::Serial:
        return QString::fromStdString(cell.sSerialNumber);
    case Role::Name:
        return cell.name;
    case Role::RateText:
        return cell.rateText;
    case Role::LostText:
        return cell.lostText;
    case Role::OverlayText:
        return GetOverlay(cell.status).text;
    case Role::OverlayKind:
        return GetOverlay(cell.status).kind;
    }

    return {};
}

QHash<int, QByteArray> CVideoCellModel::roleNames() const
{
    return {
        {static_cast<int>(Role::Serial), "serial"},
        {static_cast<int>(Role::Name), "name"},
        {static_cast<int>(Role::RateText), "rateText"},
        {static_cast<int>(Role::LostText), "lostText"},
        {static_cast<int>(Role::OverlayText), "overlayText"},
        {static_cast<int>(Role::OverlayKind), "overlayKind"},
    };
}

CVideoCellModel::Cell CVideoCellModel::MakeCell(const CameraRow& row)
{
    return {.sSerialNumber = row.camera.sSerialNumber, .name = QString::fromStdString(GetCameraName(row.camera)), .status = row.status, .rateText = {}, .lostText = {}};
}

void CVideoCellModel::ShowRows(const std::vector<CameraRow>& rows)
{
    ForgetBeforeConnecting(rows);

    std::vector<CameraRow> shown;
    std::ranges::copy_if(rows, std::back_inserter(shown), HasCell);
    RemoveCellsExcept(shown);

    // The cells that are left have the order of the list already, because it sorts the cameras by names that never change.
    for (size_t index = 0; index < shown.size(); ++index)
    {
        const CameraRow& row = shown[index];
        if (index == m_cells.size() || m_cells[index].sSerialNumber != row.camera.sSerialNumber)
        {
            InsertCell(index, MakeCell(row));
        }
        else if (m_cells[index].status != row.status)
        {
            ChangeCell(index, MakeCell(row));
        }
    }
}

void CVideoCellModel::ShowStats(const std::vector<CameraStats>& cameras)
{
    for (const CameraStats& camera : cameras)
    {
        const auto shown = std::ranges::find(m_cells, camera.sSerialNumber, &Cell::sSerialNumber);
        // The list of cameras may have changed after they were counted.
        if (shown == m_cells.end() || shown->status != CameraStatus::Connected)
        {
            continue;
        }

        Cell counted = *shown;
        counted.rateText = GetRateText(camera.receivedPerSecond);
        counted.lostText = GetLostText(camera.lostCount);
        ChangeCell(static_cast<size_t>(shown - m_cells.begin()), std::move(counted));
    }
}

void CVideoCellModel::ForgetBeforeConnecting(const std::vector<CameraRow>& rows)
{
    std::set<std::string> connecting;
    for (const CameraRow& row : rows)
    {
        if (row.status == CameraStatus::Connecting)
        {
            connecting.insert(row.camera.sSerialNumber);
        }
    }

    for (const std::string& sSerialNumber : connecting)
    {
        // Only once, because the first image of the new connection may arrive before the camera is `Connected`.
        if (!m_connecting.contains(sSerialNumber))
        {
            m_router.Forget(sSerialNumber);
        }
    }
    m_connecting = std::move(connecting);
}

void CVideoCellModel::RemoveCellsExcept(const std::vector<CameraRow>& rows)
{
    for (int iRow = rowCount() - 1; iRow >= 0; --iRow)
    {
        const std::string sSerialNumber = m_cells[static_cast<size_t>(iRow)].sSerialNumber;
        if (std::ranges::contains(rows, sSerialNumber, [](const CameraRow& row) -> const std::string& { return row.camera.sSerialNumber; }))
        {
            continue;
        }

        beginRemoveRows({}, iRow, iRow);
        m_cells.erase(m_cells.begin() + iRow);
        endRemoveRows();
        m_router.Forget(sSerialNumber);
    }
}

void CVideoCellModel::InsertCell(size_t index, Cell cell)
{
    const int iRow = static_cast<int>(index);
    beginInsertRows({}, iRow, iRow);
    m_cells.insert(m_cells.begin() + iRow, std::move(cell));
    endInsertRows();
}

void CVideoCellModel::ChangeCell(size_t index, Cell cell)
{
    Cell& shown = m_cells[index];
    QList<int> roles;
    if (shown.rateText != cell.rateText)
    {
        roles.push_back(static_cast<int>(Role::RateText));
    }
    if (shown.lostText != cell.lostText)
    {
        roles.push_back(static_cast<int>(Role::LostText));
    }
    if (shown.status != cell.status)
    {
        roles.push_back(static_cast<int>(Role::OverlayText));
        roles.push_back(static_cast<int>(Role::OverlayKind));
    }
    if (roles.empty())
    {
        return;
    }

    shown = std::move(cell);
    const QModelIndex changed = createIndex(static_cast<int>(index), 0);
    emit dataChanged(changed, changed, roles);
}
