#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <StApi_IP.h>
#include <StApi_TL.h>
#include <gmock/gmock.h>

#include "StApiMocks.h"

/**
 * @brief One camera of `CAMERA_MAP`, with the address of a computer that can reach it.
 */
struct KnownCamera
{
    std::string sSerialNumber; ///< Serial number the camera reports
    std::string sAddress;      ///< IP address the table assigns to it
    std::string sName;         ///< Name the table assigns to it
    std::string sHostAddress;  ///< Another address on the camera's subnet
};

/**
 * @brief Get a camera that `CAMERA_MAP` lists.
 * @return The first camera of the table
 */
KnownCamera GetKnownCamera();

/**
 * @brief Read all bytes of an image.
 * @param image Image to read
 * @return The bytes, row by row
 */
std::vector<uint8_t> GetPixels(const StApi::IStImage& image);

/**
 * @brief Network interface with one camera, simulated in memory. The camera takes over the IP address that the code under test forces on it.
 */
class CFakeCamera final
{
public:
    /**
     * @param sSerialNumber Serial number the camera reports
     * @param sHostAddress IP address of the computer, whose subnet has 24 bits
     * @param missingNode Name of a node that the camera does not have, if one is missing
     */
    CFakeCamera(const std::string& sSerialNumber, const std::string& sHostAddress, const std::optional<std::string>& missingNode = std::nullopt);
    ~CFakeCamera();

    CFakeCamera(const CFakeCamera&) = delete;
    CFakeCamera& operator=(const CFakeCamera&) = delete;
    CFakeCamera(CFakeCamera&&) = delete;
    CFakeCamera& operator=(CFakeCamera&&) = delete;

    /**
     * @brief Get the network interface that the camera is connected to.
     * @return Interface to hand to the code under test
     */
    StApi::IStInterface* GetInterface() noexcept;

    /**
     * @brief Plug the camera in or unplug it, which the next search for cameras notices.
     * @param bPluggedIn Whether a search finds the camera
     */
    void SetPluggedIn(bool bPluggedIn) noexcept;

    /**
     * @brief Plug another camera into the same network interface, which lists it behind this one, and only while this one is plugged in.
     * @param neighbor Camera whose information can be read there, but which cannot be connected to there; it must outlive this one
     */
    void AddNeighbor(CFakeCamera& neighbor);

    /**
     * @brief Run code in the middle of every search for cameras, such as code that requests a stop or plugs the camera in.
     * @param onSearch Runs on the thread that searches, before the result is decided; set it while nothing is searching
     */
    void SetOnSearch(std::function<void()> onSearch);

    /**
     * @brief Run code whenever a network interface is asked for the information about the camera, such as code that requests a stop or throws.
     * @param onRead Runs on the thread that asks, before it gets the information
     */
    void SetOnRead(std::function<void()> onRead);

    /**
     * @brief Tell whether the code under test is connected to the camera.
     */
    bool IsConnected() const noexcept;

    /**
     * @brief Get how often the code under test connected to the camera.
     * @return Number of connections, including those that have ended
     */
    int GetConnectionCount() const noexcept;

    /**
     * @brief Get how often the camera was told to start capturing.
     * @return Number of starts
     */
    int GetStartCount() const noexcept;

    /**
     * @brief Tell whether the computer waits for images of the camera.
     */
    bool IsReceiving() const noexcept;

    /**
     * @brief Make the camera fail whenever it is told to start capturing.
     * @param sCause Description of the failure
     */
    void RefuseToStart(const std::string& sCause);

    /**
     * @brief Make the camera fail whenever it is told to stop capturing.
     * @param sCause Description of the failure
     */
    void RefuseToStop(const std::string& sCause);

    /**
     * @brief Make the computer fail the next time it is told to stop waiting for images, and only then.
     * @param sCause Description of the failure
     */
    void FailToStopReceivingOnce(const std::string& sCause);

    /**
     * @brief Make a setting of the network interface or of the camera read-only.
     * @param sName Name of the node
     */
    void LockSetting(const std::string& sName);

    /**
     * @brief Read a setting of the network interface or of the camera.
     * @param sName Name of the node
     * @return Its value as text, such as `On` or `192.168.0.1`
     */
    std::string GetSetting(const std::string& sName) const;

    /**
     * @brief Read every setting of the network interface and of the camera, to compare them later.
     * @return Values as text, by the name of the node
     */
    std::map<std::string, std::string> GetSettings() const;

    /**
     * @brief Tell whether a command of the network interface or of the camera was executed.
     * @param sName Name of the command node
     */
    bool IsExecuted(const std::string& sName) const;

    /**
     * @brief Deliver an image whose bytes all hold the frame number, and overwrite it once its buffer is given back.
     * @param frameID Number of the frame, below 255
     * @param pixelFormat Format of the image
     */
    void DeliverImage(uint64_t frameID, StApi::EStPixelFormatNamingConvention_t pixelFormat);

    /**
     * @brief Announce a buffer that holds no image.
     */
    void DeliverEmptyBuffer();

    /**
     * @brief Announce an image that fails to be read, now and later.
     * @param sCause Description of the failure
     */
    void DeliverUnreadableImage(const std::string& sCause);

    /**
     * @brief Get how many buffers the code under test has taken and not given back.
     * @return Number of buffers
     */
    int GetBuffersInUse() const noexcept;

private:
    GenApi::CNodePtr GetNode(const std::string& sName) const;
    void ConnectMocks();
    void ConnectStreamMocks();
    void Search();
    const StApi::IStDeviceInfo* ReadInfo(size_t index) const;
    void DestroyCallback();
    void FillImage(uint8_t value);
    void AnnounceBuffer();

    StApi::CStApiAutoInit m_stApi;
    StApi::CIStImageBufferPtr m_pImage;
    GenApi::CNodeMapRef m_interfaceNodes;
    GenApi::CNodeMapRef m_cameraNodes;
    testing::NiceMock<CMockPort> m_interfacePort;
    testing::NiceMock<CMockPort> m_cameraPort;
    testing::NiceMock<CMockInterfaceInfo> m_interfaceInfo;
    testing::NiceMock<CMockDeviceInfo> m_deviceInfo;
    testing::NiceMock<CMockInterface> m_interface;
    testing::NiceMock<CMockDevice> m_device;
    testing::NiceMock<CMockDataStream> m_dataStream;
    testing::NiceMock<CMockStreamBufferInfo> m_bufferInfo;
    testing::NiceMock<CMockStreamBuffer> m_buffer;
    StApi::IStCallback* m_pCallback{nullptr};
    std::vector<std::reference_wrapper<const CFakeCamera>> m_neighbors;
    std::function<void()> m_onSearch;
    std::function<void()> m_onRead;
    bool m_bPluggedIn{true};
    bool m_bConnected{false};
    int m_iConnectionCount{0};
    bool m_bReceiving{false};
    std::string m_sStopReceivingFailure;
    int m_iStartCount{0};
    int m_iBuffersInUse{0};
};
