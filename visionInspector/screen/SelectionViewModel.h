#pragma once

#include <optional>

#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include "InspectionItem.h"

class CInspectionListModel;
class CInspectionResult;

/**
 * @brief The image that the screen shows large, with its verdict in words. It is the image inspected last until a person selects one.
 */
class CSelectionViewModel final : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(SelectionViewModel)
    QML_UNCREATABLE("SelectionViewModel is made in C++")
    Q_PROPERTY(int index READ GetIndex NOTIFY Changed)
    Q_PROPERTY(QUrl source READ GetSource NOTIFY Changed)
    Q_PROPERTY(QString caption READ GetCaption NOTIFY Changed)
    Q_PROPERTY(int imageWidth READ GetImageWidth NOTIFY Changed)
    Q_PROPERTY(int imageHeight READ GetImageHeight NOTIFY Changed)
    Q_PROPERTY(QString verdictKind READ GetVerdictKind NOTIFY Changed)
    Q_PROPERTY(QString verdictText READ GetVerdictText NOTIFY Changed)
    Q_PROPERTY(QString detailText READ GetDetailText NOTIFY Changed)
    Q_PROPERTY(bool noReference READ HasNoReference NOTIFY Changed)
    Q_PROPERTY(QVariantList regions READ GetRegions NOTIFY Changed)
    Q_PROPERTY(QVariantList listedRegions READ GetListedRegions NOTIFY Changed)
    Q_PROPERTY(QString moreRegionsText READ GetMoreRegionsText NOTIFY Changed)
    Q_PROPERTY(QString truthText READ GetTruthText NOTIFY Changed)
    Q_PROPERTY(QString matchText READ GetMatchText NOTIFY Changed)
    Q_PROPERTY(QString matchKind READ GetMatchKind NOTIFY Changed)

public:
    /**
     * @param list List to show an image of, which must outlive this object.
     */
    explicit CSelectionViewModel(const CInspectionListModel& list);

    /**
     * @brief Show the image that was inspected last in the list of another mode, and follow the inspection there.
     * @param pList List to show an image of, which must outlive this object. The list that is already shown changes nothing.
     * @throws std::invalid_argument There is no list.
     */
    void SetList(CInspectionListModel* pList);

    /**
     * @brief Show each image from now on as soon as it is inspected.
     */
    void FollowLatest();

    /**
     * @brief Select the first image of the list that could not be read, if there is one.
     */
    void SelectFirstUnreadable();

    /**
     * @brief Keep showing one image of the list, whatever is inspected meanwhile.
     * @param iIndex Position in the list, from 0. A position outside the list changes nothing.
     */
    Q_INVOKABLE void Select(int iIndex);

    /**
     * @brief Get which image is shown.
     * @return Position in the list, from 0, or -1 without an image.
     */
    [[nodiscard]] int GetIndex() const noexcept;

    /**
     * @brief Get where QML finds the image.
     * @return Address of the image file, or an empty one without an image.
     */
    [[nodiscard]] QUrl GetSource() const;

    /**
     * @brief Get what to write on the image.
     * @return Name of the line of the list, for a captured image between its camera and its time, or an empty text without an image.
     */
    [[nodiscard]] QString GetCaption() const;

    /**
     * @brief Get how wide the original image is.
     * @return Width in pixels, or 0 when it is not known.
     */
    [[nodiscard]] int GetImageWidth() const noexcept;

    /**
     * @brief Get how high the original image is.
     * @return Height in pixels, or 0 when it is not known.
     */
    [[nodiscard]] int GetImageHeight() const noexcept;

    /**
     * @brief Get what QML chooses the look of the verdict by.
     * @return `ok`, `ng`, `none` when not judged, `unreadable`, or an empty text before the inspection.
     */
    [[nodiscard]] QString GetVerdictKind() const;

    /**
     * @brief Get the verdict in large letters.
     * @return Name of the verdict, or a dash before the inspection.
     */
    [[nodiscard]] QString GetVerdictText() const;

    /**
     * @brief Get the line below the verdict.
     * @return Number of defects, or why there is no other verdict.
     */
    [[nodiscard]] QString GetDetailText() const;

    /**
     * @brief Tell whether the image was not judged because there was no reference.
     */
    [[nodiscard]] bool HasNoReference() const noexcept;

    /**
     * @brief Get every defect region to draw on the image.
     * @return Objects of `number` and `points`, the corners in pixels of the original image, where whole numbers are the middle of a pixel.
     */
    [[nodiscard]] QVariantList GetRegions() const;

    /**
     * @brief Get the defect regions to list next to the image, which are only the largest ones.
     * @return Objects of `number` and `areaText`.
     */
    [[nodiscard]] QVariantList GetListedRegions() const;

    /**
     * @brief Get how many defect regions are not listed.
     * @return Text with the number, or an empty text when all are listed.
     */
    [[nodiscard]] QString GetMoreRegionsText() const;

    /**
     * @brief Get what the part really is.
     * @return Text with the folder of the image, or an empty text when it is not known or there is no verdict to compare with it.
     */
    [[nodiscard]] QString GetTruthText() const;

    /**
     * @brief Get whether the verdict fits what the part really is.
     * @return Text that compares both, or an empty text together with that of `GetTruthText`.
     */
    [[nodiscard]] QString GetMatchText() const;

    /**
     * @brief Get what QML chooses the look of the comparison by.
     * @return `match`, `miss`, or an empty text without a comparison.
     */
    [[nodiscard]] QString GetMatchKind() const;

signals:
    /**
     * @brief Tell that another image is shown, or that the shown one has another verdict.
     */
    void Changed();

private:
    /**
     * @brief The line of the list that is shown, as it was when it was shown.
     */
    struct ShownImage
    {
        int iIndex = 0;      ///< Position in the list, from 0
        InspectionItem item; ///< Copy that stays while the list changes
    };

    /** @brief Take over the images of a list. */
    void Watch(const CInspectionListModel& list);

    /** @brief Follow the inspection, beginning with the image that was inspected last. */
    void ShowLatest();

    /** @brief Show an image of the list, and tell so when that changes what is shown. */
    void ShowImage(int iIndex);

    /** @brief Show the image again or another one, after the whole list changed. */
    void OnListReplaced();

    /** @brief Show one of the new or judged lines if it is the one to show, which is the last inspected one while the inspection is followed. */
    void OnLinesChanged(int iFirst, int iLast);

    /** @brief Get the result of the shown image, or `nullptr` when there is none. */
    [[nodiscard]] const CInspectionResult* FindResult() const noexcept;

    const CInspectionListModel* m_pList = nullptr;
    bool m_bFollowing = true;
    std::optional<ShownImage> m_shown;
};
