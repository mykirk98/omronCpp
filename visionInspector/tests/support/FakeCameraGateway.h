#pragma once

#include <chrono>
#include <expected>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "FakeConnectedCamera.h"
#include "ICameraGateway.h"
#include "IConnectedCamera.h"

/**
 * @brief A network of cameras in memory, empty at first. Connecting works for every camera at first.
 */
class CFakeCameraGateway final : public ICameraGateway
{
public:
    /**
     * @param calls List that gets a line such as `Find 30000ms` for every call, also of the connected cameras; read it only while nobody calls a fake that shares it.
     */
    explicit CFakeCameraGateway(std::vector<std::string>& calls)
        : m_calls{calls}
    {
    }

    /**
     * @brief Set what a search gives from now on, unless a stop ends it.
     * @param result Cameras in the order in which the code under test gets them, or why the search fails.
     */
    void SetFindResult(std::expected<std::vector<CameraDescriptor>, CameraError> result)
    {
        const std::scoped_lock lock{m_mutex};
        m_findResult = std::move(result);
    }

    /**
     * @brief Set whether connecting works from now on, unless a stop ends it.
     * @param result Nothing when it works, or why it does not.
     */
    void SetConnectResult(std::expected<void, CameraError> result)
    {
        const std::scoped_lock lock{m_mutex};
        m_connectResult = std::move(result);
    }

    /**
     * @brief Set what a camera does for each image.
     * @param answers Used by every camera that is connected from now on.
     */
    void SetAnswers(CameraAnswers answers)
    {
        const std::scoped_lock lock{m_mutex};
        m_answers = std::move(answers);
    }

    /**
     * @brief Run code in the middle of every search, such as code that requests a stop or waits for one.
     * @param onFind Gets the stop token on the thread that searches, before the token is checked; set it while nobody searches.
     */
    void SetOnFind(std::function<void(const std::stop_token& stopToken)> onFind)
    {
        m_onFind = std::move(onFind);
    }

    /**
     * @brief Run code in the middle of every try to connect, such as code that requests a stop or waits for one.
     * @param onConnect Gets the stop token on the thread that connects, before the token is checked; set it while nobody connects.
     */
    void SetOnConnect(std::function<void(const std::stop_token& stopToken)> onConnect)
    {
        m_onConnect = std::move(onConnect);
    }

    /**
     * @brief Run code at the end of every try to connect, such as code that requests a stop which comes too late for it.
     * @param onConnected Runs on the thread that connects, after the result is decided; set it while nobody connects.
     */
    void SetOnConnected(std::function<void()> onConnected)
    {
        m_onConnected = std::move(onConnected);
    }

    [[nodiscard]] std::expected<std::vector<CameraDescriptor>, CameraError> Find(std::chrono::milliseconds timeout, std::stop_token stopToken) override
    {
        m_calls.push_back(std::format("Find {}", timeout));
        if (m_onFind)
        {
            m_onFind(stopToken);
        }

        if (stopToken.stop_requested())
        {
            return MakeStopped();
        }

        const std::scoped_lock lock{m_mutex};
        return m_findResult;
    }

    [[nodiscard]] std::expected<std::unique_ptr<IConnectedCamera>, CameraError> Connect(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken) override
    {
        m_calls.push_back(std::format("Connect {} {}", camera.sSerialNumber, timeout));
        if (m_onConnect)
        {
            m_onConnect(stopToken);
        }

        std::expected<std::unique_ptr<IConnectedCamera>, CameraError> result = stopToken.stop_requested() ? MakeStopped() : MakeConnection();
        if (m_onConnected)
        {
            m_onConnected();
        }

        return result;
    }

private:
    [[nodiscard]] static std::unexpected<CameraError> MakeStopped()
    {
        return std::unexpected{CameraError{.kind = CameraErrorKind::Stopped, .sCause = "stop requested"}};
    }

    [[nodiscard]] std::expected<std::unique_ptr<IConnectedCamera>, CameraError> MakeConnection() const
    {
        const std::scoped_lock lock{m_mutex};
        if (!m_connectResult)
        {
            return std::unexpected{m_connectResult.error()};
        }

        return std::make_unique<CFakeConnectedCamera>(m_calls, m_answers);
    }

    std::vector<std::string>& m_calls;
    mutable std::mutex m_mutex;
    std::expected<std::vector<CameraDescriptor>, CameraError> m_findResult;
    std::expected<void, CameraError> m_connectResult;
    CameraAnswers m_answers;
    std::function<void(const std::stop_token& stopToken)> m_onFind;
    std::function<void(const std::stop_token& stopToken)> m_onConnect;
    std::function<void()> m_onConnected;
};
