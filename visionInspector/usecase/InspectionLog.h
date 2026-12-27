#pragma once

#include <cstddef>
#include <string>

class ILogger;
struct LogField;
struct VerdictBasis;

/**
 * @brief The first and the last line that one inspection logs. The last one follows when the object goes away, so an exception does not prevent it.
 */
class CInspectionLog final
{
public:
    /**
     * @param logger Gets both lines; must outlive this object.
     * @param sName Kind of the inspection in lower case, such as `reinspection`, which both events begin with.
     * @param about What is inspected, such as the number of images, as the first value of the first line.
     * @param basis What the images are judged with.
     */
    CInspectionLog(ILogger& logger, std::string sName, const LogField& about, const VerdictBasis& basis);

    ~CInspectionLog();

    CInspectionLog(const CInspectionLog&) = delete;
    CInspectionLog& operator=(const CInspectionLog&) = delete;
    CInspectionLog(CInspectionLog&&) = delete;
    CInspectionLog& operator=(CInspectionLog&&) = delete;

    /**
     * @brief Count an image that this inspection gave a verdict.
     */
    void CountImage() noexcept;

private:
    ILogger& m_logger;
    const std::string m_sName;
    size_t m_inspectedCount = 0;
};
