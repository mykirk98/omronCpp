#pragma once

#include <cstddef>
#include <vector>

class CInspectionResult;
struct InspectionItem;
struct Summary;

/**
 * @brief Receives every change of a list of images, on the thread that changes it. What a call gives is valid only until the call returns.
 */
class ISessionObserver
{
public:
    virtual ~ISessionObserver() = default;

    ISessionObserver(const ISessionObserver&) = delete;
    ISessionObserver& operator=(const ISessionObserver&) = delete;
    ISessionObserver(ISessionObserver&&) = delete;
    ISessionObserver& operator=(ISessionObserver&&) = delete;

    /**
     * @brief Receive a list that changed in many lines at once.
     * @param items Every line of the list after the change.
     * @param summary Summary of the list after the change.
     */
    virtual void OnListReplaced(const std::vector<InspectionItem>& items, const Summary& summary) = 0;

    /**
     * @brief Receive a line that was added to the end of the list.
     * @param item The new line.
     * @param summary Summary of the list after the change.
     */
    virtual void OnItemAppended(const InspectionItem& item, const Summary& summary) = 0;

    /**
     * @brief Receive the result of one image of the list.
     * @param index Position of the image in the list, from 0.
     * @param result The new result.
     * @param summary Summary of the list after the change.
     */
    virtual void OnItemJudged(size_t index, const CInspectionResult& result, const Summary& summary) = 0;

protected:
    ISessionObserver() = default;
};
