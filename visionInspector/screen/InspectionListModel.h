#pragma once

#include <cstddef>
#include <vector>

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QModelIndex>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include "ISessionObserver.h"
#include "InspectionItem.h"
#include "Summary.h"

class CInspectionResult;

/**
 * @brief The copy of the list of one mode that the screen shows. A change that any thread reports appears later on the thread of this object, in the order of the reports.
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
     * @brief Tell that a line was added to the end of the list, after the views know.
     * @param iIndex Position of the new line, from 0.
     */
    void ItemAppended(int iIndex);

    /**
     * @brief Tell that an image got its result, after the views know.
     * @param iIndex Position of the image in the list, from 0.
     */
    void ItemJudged(int iIndex);

private:
    /** @brief Show another list, on the thread of this object. */
    void ReplaceList(std::vector<InspectionItem> items, const Summary& summary);

    /** @brief Show a new line at the end of the list, on the thread of this object. */
    void AppendItem(InspectionItem item, const Summary& summary);

    /** @brief Show the result of an image, on the thread of this object. */
    void SetResult(size_t index, CInspectionResult result, const Summary& summary);

    std::vector<InspectionItem> m_items;
    Summary m_summary;
};
