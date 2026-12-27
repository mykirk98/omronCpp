#pragma once

#include <cstddef>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QModelIndex>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include "ISessionObserver.h"
#include "InspectionItem.h"
#include "InspectionResult.h"
#include "Summary.h"

/**
 * @brief The copy of the list of one mode that the screen shows. What any thread reports appears later on the thread of this object, and everything that waits by then appears at once.
 */
class CInspectionListModel final : public QAbstractListModel, public ISessionObserver
{
    Q_OBJECT
    QML_NAMED_ELEMENT(InspectionListModel)
    QML_UNCREATABLE("InspectionListModel is made in C++")

public:
    /**
     * @brief Read the lines that the screen shows.
     * @return Every line in its order.
     */
    [[nodiscard]] const std::vector<InspectionItem>& GetItems() const noexcept;

    /**
     * @brief Read the summary of the lines that the screen shows.
     * @return Counts and rates that came with the last change.
     */
    [[nodiscard]] const Summary& GetSummary() const noexcept;

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int iRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    void OnListReplaced(const std::vector<InspectionItem>& items, const Summary& summary) override;
    void OnItemAppended(const InspectionItem& item, const Summary& summary) override;
    void OnItemJudged(size_t index, const CInspectionResult& result, const Summary& summary) override;

signals:
    /**
     * @brief Tell that the whole list changed, after the views know.
     */
    void ListReplaced();

    /**
     * @brief Tell that lines were added to the end of the list, after the views know.
     * @param iFirst Position of the first new line, from 0.
     * @param iLast Position of the newest line, which is the last one of the list.
     */
    void ItemsAppended(int iFirst, int iLast);

    /**
     * @brief Tell that images that follow each other in the list got their results, after the views know.
     * @param iFirst Position of the first of these images, from 0.
     * @param iLast Position of the last of these images; in the last of several calls, it is the image that was judged last.
     */
    void ItemsJudged(int iFirst, int iLast);

private:
    /**
     * @brief What was reported but does not show yet, without what a later report made obsolete.
     */
    struct WaitingChanges
    {
        std::optional<std::vector<InspectionItem>> newList; ///< Every line, if the whole list changed
        std::vector<InspectionItem> newItems;               ///< Lines that were added after that
        std::map<size_t, CInspectionResult> results;        ///< Results that came after that, by the position in the list
        size_t newestResult = 0;                            ///< Position of the newest one of these results
        Summary summary;                                    ///< Summary after all of this
    };

    /** @brief Let the waiting changes show later on the thread of this object, while the caller holds the lock. */
    void QueueShowing();

    /** @brief Take over what waits, so that the next report is shown separately. */
    [[nodiscard]] WaitingChanges TakeChanges();

    /** @brief Show all waiting changes, on the thread of this object. */
    void ShowChanges();

    /** @brief Put another list in place, and let the views know. */
    void ReplaceList(std::vector<InspectionItem> items);

    /** @brief Put lines at the end of the list, and let the views know. */
    void AppendItems(std::vector<InspectionItem> items);

    std::vector<InspectionItem> m_items;
    Summary m_summary;
    std::mutex m_mutex;
    WaitingChanges m_waiting;      ///< Guarded by `m_mutex`
    bool m_bShowingQueued = false; ///< Whether `ShowChanges` is about to run; guarded by `m_mutex`
};
