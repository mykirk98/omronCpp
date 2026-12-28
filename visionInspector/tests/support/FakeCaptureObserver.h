#pragma once

#include <filesystem>
#include <format>
#include <string>
#include <vector>

#include "ICaptureObserver.h"

/**
 * @brief Observer that only writes down what it receives.
 */
class CFakeCaptureObserver final : public ICaptureObserver
{
public:
    /**
     * @param calls List that gets a line such as `OnLightChanged true` for every call; read it only while nobody calls a fake that shares it.
     */
    explicit CFakeCaptureObserver(std::vector<std::string>& calls) noexcept
        : m_calls{calls}
    {
    }

    void OnCaptureStarted(const std::filesystem::path& folder) override
    {
        m_calls.push_back(std::format("OnCaptureStarted {}", folder.string()));
    }

    void OnLightChanged(bool bOn) override
    {
        m_calls.push_back(std::format("OnLightChanged {}", bOn));
    }

private:
    std::vector<std::string>& m_calls;
};
