#pragma once

#include <vector>

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QModelIndex>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include "CameraRow.h"

class CCameraEvents;

/**
 * @brief The copy of the list of cameras that the screen shows. A line stays the same line for the views as long as its camera is in the list.
 */
class CCameraListModel final : public QAbstractListModel
{
    Q_OBJECT
    QML_NAMED_ELEMENT(CameraListModel)
    QML_UNCREATABLE("CameraListModel is made in C++")

public:
    /**
     * @param events Tells each change of the list, on the thread of this object.
     */
    explicit CCameraListModel(const CCameraEvents& events);

    /**
     * @brief Take over whether a search for cameras runs, during which no check can be changed.
     * @param bSearching Whether a search runs.
     */
    void SetSearching(bool bSearching);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int iRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

private:
    /** @brief Show another list, and let the views know only what changed. */
    void ShowRows(const std::vector<CameraRow>& rows);

    /** @brief Remove the lines of the cameras that are not in another list. */
    void RemoveOthers(const std::vector<CameraRow>& rows);

    /** @brief Change the line at a position to that of a camera, or insert it there when the camera is new, once all lines before it are in place. */
    void PlaceRow(int iRow, const CameraRow& row);

    std::vector<CameraRow> m_rows;
    bool m_bSearching = false;
};
