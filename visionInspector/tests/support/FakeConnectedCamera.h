#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <format>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <opencv2/core.hpp>

#include "CameraError.h"
#include "IConnectedCamera.h"

/**
 * @brief What a camera in memory does for each image. A function gets the number of the request since the connection, from 1, and may also wait, request a stop or throw.
 */
struct CameraAnswers
{
    std::function<std::expected<void, CameraError>(size_t number)> onRequest = [](size_t) { return std::expected<void, CameraError>{}; };      ///< Tells whether the camera can be asked for the image
    std::function<std::expected<cv::Mat, CameraError>(size_t number)> onWait = [](size_t) { return cv::Mat(8, 8, CV_8UC1, cv::Scalar{128}); }; ///< Gives the image, which the camera does not keep, or tells why there is none
};

/**
 * @brief A connected camera in memory, which `CFakeCameraGateway` makes.
 */
class CFakeConnectedCamera final : public IConnectedCamera
{
public:
    /**
     * @param calls List that gets a line for every call and for the end of the connection.
     * @param answers What the camera does for each image.
     */
    CFakeConnectedCamera(std::vector<std::string>& calls, CameraAnswers answers)
        : m_calls{calls},
          m_answers{std::move(answers)}
    {
    }

    ~CFakeConnectedCamera() override
    {
        m_calls.emplace_back("Disconnect");
    }

    CFakeConnectedCamera(const CFakeConnectedCamera&) = delete;
    CFakeConnectedCamera& operator=(const CFakeConnectedCamera&) = delete;
    CFakeConnectedCamera(CFakeConnectedCamera&&) = delete;
    CFakeConnectedCamera& operator=(CFakeConnectedCamera&&) = delete;

    [[nodiscard]] std::expected<void, CameraError> RequestImage() override
    {
        m_calls.emplace_back("RequestImage");
        ++m_requestCount;
        return m_answers.onRequest(m_requestCount);
    }

    [[nodiscard]] std::expected<cv::Mat, CameraError> WaitForImage(std::chrono::milliseconds timeout) override
    {
        m_calls.push_back(std::format("WaitForImage {}", timeout));
        return m_answers.onWait(m_requestCount);
    }

private:
    std::vector<std::string>& m_calls;
    const CameraAnswers m_answers;
    size_t m_requestCount = 0;
};
