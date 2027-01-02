#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QModelIndex>
#include <QString>
#include <QVariant>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include "SyncSet.h"

class CCameraEvents;

/**
 * @brief The copy of the list of sets that the screen shows, and the set whose images are shown in place of the live videos. The live videos come back on their own when a capture is over, even if it gave no set, and when a new folder empties the list.
 */
class CSetListModel final : public QAbstractListModel
{
    Q_OBJECT
    QML_NAMED_ELEMENT(SetListModel)
    QML_UNCREATABLE("SetListModel is made in C++")
    Q_PROPERTY(QString headText READ GetHeadText NOTIFY HeadChanged)
    Q_PROPERTY(QString worstText READ GetWorstText NOTIFY HeadChanged)
    Q_PROPERTY(QString splitText READ GetSplitText NOTIFY HeadChanged)
    Q_PROPERTY(int viewedIndex READ GetViewedIndex NOTIFY ViewedChanged)
    Q_PROPERTY(QString viewedText READ GetViewedText NOTIFY ViewedChanged)
    Q_PROPERTY(QVariantList viewedImages READ GetViewedImages NOTIFY ViewedChanged)

public:
    /**
     * @param events Tells each new set, each new folder and the end of each capture, on the thread of this object.
     */
    explicit CSetListModel(const CCameraEvents& events);

    /**
     * @brief Show the images of a set in place of the live videos.
     * @param iIndex Position in the list, from 0; another one changes nothing.
     */
    Q_INVOKABLE void View(int iIndex);

    /**
     * @brief Show the live videos again.
     */
    Q_INVOKABLE void ShowLive();

    /**
     * @brief Get how many sets the list has.
     * @return Text such as `동시 촬영 묶음 3개`, also without any set.
     */
    [[nodiscard]] QString GetHeadText() const;

    /**
     * @brief Get the largest spread of the sets without a missing camera, and the target.
     * @return Text for `Text.StyledText` with the spread in `<b>`, which is `—` when none could be measured, or an empty text without any set.
     */
    [[nodiscard]] QString GetWorstText() const;

    /**
     * @brief Get what the spreads leave out when the cameras of a set without a missing one followed more than one clock.
     * @return Text that follows `GetWorstText`, without what is to separate the two, or an empty text when there is no such set.
     */
    [[nodiscard]] QString GetSplitText() const;

    /**
     * @brief Get the set whose images are shown.
     * @return Position in the list, from 0, or -1 while the live videos are shown.
     */
    [[nodiscard]] int GetViewedIndex() const noexcept;

    /**
     * @brief Get which set is shown and how many images it has.
     * @return Text such as `묶음 003의 이미지 4장`, which counts only the images of `GetViewedImages`, or an empty text while the live videos are shown.
     */
    [[nodiscard]] QString GetViewedText() const;

    /**
     * @brief Get the saved images of the set that is shown, in the order of the cameras and without those of missing ones.
     * @return Maps with the address of the image as `source`, the `name` of the camera, and a `caption` such as `묶음 003 · 14:03:26.412`; none while the live videos are shown.
     */
    [[nodiscard]] QVariantList GetViewedImages() const;

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int iRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

signals:
    /**
     * @brief Tell that there are more sets or none any more, after the views know.
     */
    void HeadChanged();

    /**
     * @brief Tell that another set or the live videos are shown, which makes QML read the images anew.
     */
    void ViewedChanged();

private:
    /** @brief A set with what is measured only once, because the head tells about all sets each time that one is added. */
    struct Line
    {
        SyncSet set;      ///< The set, which has only the paths of its images
        SetSpread spread; ///< How far apart its cameras captured
    };

    /** @brief Put a new set at the end of the list, and let the views know. */
    void AddSet(const SyncSet& set);

    /** @brief Take all sets off the list for those of another folder. */
    void RemoveSets();

    /** @brief Show a set, or the live videos for nothing, and let QML know unless they are shown already. */
    void SetViewed(std::optional<size_t> viewed);

    std::vector<Line> m_lines;
    std::optional<size_t> m_viewed; ///< Position of the set that is shown, or nothing for the live videos
};
