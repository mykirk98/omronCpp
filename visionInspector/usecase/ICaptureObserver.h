#pragma once

#include <filesystem>

/**
 * @brief Receives what happens during a capture, on the thread that captures. What a call gives is valid only until the call returns.
 */
class ICaptureObserver
{
public:
    virtual ~ICaptureObserver() = default;

    ICaptureObserver(const ICaptureObserver&) = delete;
    ICaptureObserver& operator=(const ICaptureObserver&) = delete;
    ICaptureObserver(ICaptureObserver&&) = delete;
    ICaptureObserver& operator=(ICaptureObserver&&) = delete;

    /**
     * @brief Receive the start of a capture, when the camera is connected and the folder for its images exists.
     * @param folder Full path of the folder.
     */
    virtual void OnCaptureStarted(const std::filesystem::path& folder) = 0;

    /**
     * @brief Receive that the light was turned on or off.
     * @param bOn Whether the light is on now.
     */
    virtual void OnLightChanged(bool bOn) = 0;

protected:
    ICaptureObserver() = default;
};
