#pragma once

#include <cstddef>
#include <set>
#include <string>
#include <vector>

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QModelIndex>
#include <QString>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include "CameraRow.h"
#include "CameraStatus.h"

class CCameraEvents;
class CFrameRouter;

/**
 * @brief The cells of the videos, one for each checked camera that is `Connected`, `Lost` or `Inspecting`, in the order of the list of cameras. It also lets the router forget images that no cell may show any more.
 */
class CVideoCellModel final : public QAbstractListModel
{
    Q_OBJECT
    QML_NAMED_ELEMENT(VideoCellModel)
    QML_UNCREATABLE("VideoCellModel is made in C++")

public:
    /**
     * @param events Tells how the cameras are doing and how well their images arrive.
     * @param router Keeps the images that the cells show; must outlive this object.
     */
    CVideoCellModel(const CCameraEvents& events, CFrameRouter& router);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int iRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

private:
    /** @brief What a cell shows. */
    struct Cell
    {
        std::string sSerialNumber;                     ///< Serial number of the camera
        QString name;                                  ///< Name of the camera
        CameraStatus status = CameraStatus::Connected; ///< How the camera is doing
        QString rateText;                              ///< Images per second that arrive, empty until they were counted since the camera is `Connected`
        QString lostText;                              ///< Images that did not arrive, empty without any and as long as `rateText`
    };

    /** @brief Make the cell of a camera whose images were not counted yet. */
    [[nodiscard]] static Cell MakeCell(const CameraRow& row);

    /** @brief Show the cells of another list of cameras. */
    void ShowRows(const std::vector<CameraRow>& rows);

    /** @brief Show how many images arrive in the cells of the connected cameras. */
    void ShowStats(const std::vector<CameraStats>& cameras);

    /** @brief Forget the images of the cameras that begin to connect, which are from their connection before. */
    void ForgetBeforeConnecting(const std::vector<CameraRow>& rows);

    /** @brief Remove the cells of all cameras but some, and forget their images. */
    void RemoveCellsExcept(const std::vector<CameraRow>& rows);

    /** @brief Put a new cell before the one at a position, and let the views know. */
    void InsertCell(size_t index, Cell cell);

    /** @brief Change what a cell shows of its camera, and let the views know which parts differ. */
    void ChangeCell(size_t index, Cell cell);

    CFrameRouter& m_router;
    std::vector<Cell> m_cells;
    std::set<std::string> m_connecting; ///< Serial numbers of the cameras that are `Connecting`
};
