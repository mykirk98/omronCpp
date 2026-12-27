#pragma once

#include <sstream>
#include <streambuf>
#include <string>

/**
 * @brief Collects what `CLogger` writes while this object exists. Nothing of it appears on the screen.
 */
class CCapturedLog final
{
public:
    CCapturedLog();
    ~CCapturedLog();

    CCapturedLog(const CCapturedLog&) = delete;
    CCapturedLog& operator=(const CCapturedLog&) = delete;
    CCapturedLog(CCapturedLog&&) = delete;
    CCapturedLog& operator=(CCapturedLog&&) = delete;

    /**
     * @brief Get the text that was written so far, once the logger has stopped.
     * @return One line for each message
     */
    std::string GetText() const;

private:
    std::ostringstream m_text;
    std::streambuf* m_pScreen;
};
