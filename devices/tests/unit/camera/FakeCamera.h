#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <ostream>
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
 * @brief Name of the setting that holds the IP address a camera has, whichever network interface it is plugged into.
 */
constexpr const char* CAMERA_IP_ADDRESS = "GevCurrentIPAddress";

/**
 * @brief Get a camera that `CAMERA_MAP` lists.
 * @return The first camera of the table
 */
KnownCamera GetKnownCamera();

/**
 * @brief IPv4 address of the computer that runs the test, with the adapter that has it.
 */
struct OwnAddress
{
    std::string sAddress;   ///< Address, for `CFakeCamera` too
    uint32_t bitsPerSecond; ///< Link speed that macOS gives in its short form: at most the highest number of 32 bits, and 0 when it is not known
};

/**
 * @brief Read the IPv4 addresses of the computer that runs the test.
 * @return Addresses of all adapters, with the one that reaches only the computer itself
 */
std::vector<OwnAddress> GetOwnAddresses();

/**
 * @brief Command that the camera got, with the settings of the connection at that moment.
 */
struct SentCommand
{
    std::string sName;  ///< What the camera was told to do
    double timeout;     ///< Time in microseconds that the computer waits for an answer
    int64_t retryCount; ///< How often the computer sends the command again when no answer comes

    bool operator==(const SentCommand&) const = default;
};

/**
 * @brief Show a command in the message of a failed test.
 * @param command Command to show
 * @param pStream Receives the text
 */
void PrintTo(const SentCommand& command, std::ostream* pStream);

// Rows of this width have bytes to fill them up when an image has three channels.
constexpr size_t IMAGE_WIDTH = 10;
constexpr size_t IMAGE_HEIGHT = 4;

// The camera writes the number of the frame times this into the image as its time.
constexpr int64_t FRAME_INTERVAL_NS = 1'000'000;

/**
 * @brief Read all bytes of an image.
 * @param image Image to read
 * @return The bytes, row by row
 */
std::vector<uint8_t> GetPixels(const StApi::IStImage& image);

/**
 * @brief Time that the code under test spends in a function of the system or of a network interface. The test fails when two threads are in one at the same time, whichever it is.
 */
class CPortCall final
{
public:
    CPortCall();
    ~CPortCall();

    CPortCall(const CPortCall&) = delete;
    CPortCall& operator=(const CPortCall&) = delete;
    CPortCall(CPortCall&&) = delete;
    CPortCall& operator=(CPortCall&&) = delete;
};

/**
 * @brief Network interface with one camera, simulated in memory. The camera takes over the IP address that the code under test forces on it, and sends an image for a signal of the interface whose keys it has while it waits for one.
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
     * @brief Get the network interface that the camera is connected to, whose name is `Port of ` and the serial number, and whose ID is that name in brackets.
     * @return Interface to hand to the code under test
     */
    StApi::IStInterface* GetInterface() noexcept;

    /**
     * @brief Tell the network interface whether the system still lists it, after which the code under test must not use it any more.
     * @param bListed Whether the system lists it
     */
    void SetInterfaceListed(bool bListed) noexcept;

    /**
     * @brief Plug the camera in or unplug it, which the next search for cameras notices.
     * @param bPluggedIn Whether a search finds the camera
     */
    void SetPluggedIn(bool bPluggedIn) noexcept;

    /**
     * @brief Plug another camera into the same network interface, which lists it behind this one while both are plugged in.
     * @param neighbor Camera that gets the next free IP address; it must outlive this one
     */
    void AddNeighbor(CFakeCamera& neighbor);

    /**
     * @brief Make the network interface list the cameras that are plugged in now, as a search does.
     */
    void UpdateList() noexcept;

    /**
     * @brief Decide who may use the camera while the code under test is not connected to it, such as nobody else when another program is.
     * @param status What the network interface tells about the camera
     */
    void SetAccessStatus(STGENTL_NAMESPACE::DEVICE_ACCESS_STATUS status) noexcept;

    /**
     * @brief Run code in the middle of every search for cameras at the network interface, such as code that requests a stop or plugs the camera in.
     * @param onSearch Runs on the thread that searches, before the result is decided; set it while nothing is searching
     */
    void SetOnSearch(std::function<void()> onSearch);

    /**
     * @brief Run code whenever a network interface is asked for the information about the camera, such as code that requests a stop or throws.
     * @param onRead Runs on the thread that asks, before it gets the information
     */
    void SetOnRead(std::function<void()> onRead);

    /**
     * @brief Run code whenever the image of a buffer is read, such as code that acts while the code under test converts the image.
     * @param onImageRead Runs on the thread that reads, before it gets the image; set it while no image is delivered
     */
    void SetOnImageRead(std::function<void()> onImageRead);

    /**
     * @brief Run code whenever a setting is written or a command is executed, such as code that requests a stop or delivers an image, and for the camera also when the computer forgets the values that it has read.
     * @param sName Name of the node of the network interface or of the camera
     * @param onWrite Runs on the thread that writes, after the node has its new value
     */
    void SetOnWrite(const std::string& sName, std::function<void()> onWrite);

    /**
     * @brief Tell whether the code under test is connected to the camera.
     */
    bool IsConnected() const noexcept;

    /**
     * @brief Tell whether the code under test is connected to a camera of the network interface, this one or a neighbor.
     */
    bool IsNetworkInUse() const noexcept;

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
     * @brief Get the commands that start or stop the camera or let go of it, except those that it refused.
     * @return Commands named `AcquisitionStart`, `AcquisitionStop` and `Release`, from the first to the last
     */
    const std::vector<SentCommand>& GetSentCommands() const noexcept;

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
     * @brief Make a setting of the network interface, of the camera or of the connection read-only.
     * @param sName Name of the node
     */
    void LockSetting(const std::string& sName);

    /**
     * @brief Change a setting the way the camera does on its own, which the computer learns only when it asks the camera again.
     * @param sName Name of the node of the camera
     * @param sValue New value as text, such as `On`
     */
    void ChangeSetting(const std::string& sName, const std::string& sValue);

    /**
     * @brief Let the camera get on with matching its clock to those of others, which a computer can read while `PtpEnable` is on, and only as it was at the last `PtpDataSetLatch`.
     * @param sStatus How far the camera is in its own words, `Initializing` at first; only a `Master` and a `Slave` tell their clock
     * @param clockID Number of the clock that the camera follows, which is its own when it is the `Master`
     */
    void SetClock(const std::string& sStatus, uint64_t clockID);

    /**
     * @brief Leave everything that the camera is asked or told from now on unanswered, as after its cable was pulled out, which the SDK reports as a communication error.
     * @param iAnswersLeft How often the camera still answers before that, to pull the cable out in the middle of something
     */
    void StopAnswering(int iAnswersLeft = 0) noexcept;

    /**
     * @brief Get how long a computer would have waited for the answers that did not come.
     * @return Sum over all commands, with their repetitions
     */
    std::chrono::duration<double> GetTimeWaited() const noexcept;

    /**
     * @brief Read a setting of the network interface, of the camera or of the connection.
     * @param sName Name of the node; those of the signal, such as `ActionGroupKey`, are in the network interface, and what the camera has for them is in `ActionGroupKeyRegister` and the like
     * @return Its value as text, such as `On` or `192.168.0.1`
     */
    std::string GetSetting(const std::string& sName) const;

    /**
     * @brief Read every setting of the network interface and of the camera, to compare them later.
     * @return Values as text, by the name of the node
     */
    std::map<std::string, std::string> GetSettings() const;

    /**
     * @brief Read every setting of the camera and its IP address, but nothing of the network interface, to compare them later.
     * @return Values as text, by the name of the node
     */
    std::map<std::string, std::string> GetCameraSettings() const;

    /**
     * @brief Tell whether a command of the network interface or of the camera was executed.
     * @param sName Name of the command node
     */
    bool IsExecuted(const std::string& sName) const;

    /**
     * @brief Deliver an image whose bytes all hold the frame number, and overwrite it once its buffer is given back. Its time is the frame number times `FRAME_INTERVAL_NS`.
     * @param frameID Number of the frame, below 255
     * @param pixelFormat Format of the image
     */
    void DeliverImage(uint64_t frameID, StApi::EStPixelFormatNamingConvention_t pixelFormat);

    /**
     * @brief Deliver an image with certain bytes, and overwrite it once its buffer is given back.
     * @param pixels Bytes for each row of `IMAGE_WIDTH` pixels, one row after the other
     * @param pixelFormat Format of the image, whose rows must have no bytes to fill them up
     */
    void DeliverPixels(const std::vector<uint8_t>& pixels, StApi::EStPixelFormatNamingConvention_t pixelFormat);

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
    class CRegisterPort;

    GenApi::CNodePtr GetNode(const std::string& sName) const;
    void SwitchOn(const std::optional<std::string>& missingNode);
    void LatchClock();
    void SendSignal();
    void TakeSignal(uint64_t deviceKey, uint64_t groupKey, uint64_t groupMask);
    void Answer();
    CPortCall UseInterface() const;
    void ConnectInterfaceMocks();
    void ConnectDeviceMocks();
    void ConnectStreamMocks();
    void ConnectBufferMocks();
    void Search();
    CFakeCamera& GetCamera(size_t index);
    CFakeCamera& GetSelectedCamera();
    void ShowSelectedCamera();
    void TakeOverForcedAddress();
    const StApi::IStDeviceInfo* ReadInfo();
    StApi::IStDeviceReleasable* Connect();
    void RecordCommand(const std::string& sName);
    void DestroyCallback();
    void FillImage(uint8_t value);
    void AnnounceImage(uint64_t frameID);
    void AnnounceBuffer();

    StApi::CStApiAutoInit m_stApi;
    StApi::CIStImageBufferPtr m_pImage;
    GenApi::CNodeMapRef m_interfaceNodes;
    std::vector<uint8_t> m_registers;                 // Memory of the camera with the values of its settings
    std::unique_ptr<CRegisterPort> m_pComputerAccess; // Both ports are destroyed after the node maps that use them
    std::unique_ptr<CRegisterPort> m_pOwnAccess;
    GenApi::CNodeMapRef m_cameraNodes;
    GenApi::CNodeMapRef m_ownNodes; // The settings as the camera sees them, without the copies that the computer keeps
    GenApi::CNodeMapRef m_connectionNodes;
    testing::NiceMock<CMockPort> m_interfacePort;
    testing::NiceMock<CMockPort> m_cameraPort;
    testing::NiceMock<CMockPort> m_connectionPort;
    testing::NiceMock<CMockInterfaceInfo> m_interfaceInfo;
    testing::NiceMock<CMockDeviceInfo> m_deviceInfo;
    testing::NiceMock<CMockInterface> m_interface;
    testing::NiceMock<CMockDevice> m_device;
    testing::NiceMock<CMockDataStream> m_dataStream;
    testing::NiceMock<CMockStreamBufferInfo> m_bufferInfo;
    testing::NiceMock<CMockStreamBuffer> m_buffer;
    StApi::IStCallback* m_pCallback{nullptr};
    std::vector<std::reference_wrapper<CFakeCamera>> m_neighbors;
    std::optional<int64_t> m_forcedAddress; // Taken over when the camera is found again
    std::function<void()> m_onSearch;
    std::function<void()> m_onRead;
    std::function<void()> m_onImageRead;
    std::vector<GenApi::CallbackHandleType> m_writeCallbacks;
    std::atomic<bool> m_bInterfaceListed{true};
    std::atomic<bool> m_bPluggedIn{true};
    std::atomic<bool> m_bListed{true}; // Whether the last search found the camera
    std::atomic<STGENTL_NAMESPACE::DEVICE_ACCESS_STATUS> m_accessStatus{STGENTL_NAMESPACE::DEVICE_ACCESS_STATUS_READWRITE};
    std::optional<int> m_answersLeft; // Nothing while the camera answers everything
    std::chrono::duration<double> m_timeWaited{0};
    std::atomic<bool> m_bConnected{false};
    int m_iConnectionCount{0};
    bool m_bReceiving{false};
    std::string m_sStopReceivingFailure;
    int m_iStartCount{0};
    bool m_bCapturing{false};
    uint64_t m_signaledImages{0}; // Since the last start
    std::vector<SentCommand> m_sentCommands;
    int m_iBuffersInUse{0};
};
