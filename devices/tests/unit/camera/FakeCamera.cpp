#include "FakeCamera.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <ostream>
#include <ratio>
#include <regex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <arpa/inet.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include "config.h"

using testing::_;
using testing::An;
using testing::Return;

static constexpr const char* DOCUMENT_START = R"(<?xml version="1.0" encoding="utf-8"?>
<RegisterDescription ModelName="Fake" VendorName="Fake" StandardNameSpace="None"
    SchemaMajorVersion="1" SchemaMinorVersion="1" SchemaSubMinorVersion="0"
    MajorVersion="1" MinorVersion="0" SubMinorVersion="0"
    ProductGuid="11111111-1111-1111-1111-111111111111" VersionGuid="22222222-2222-2222-2222-222222222222"
    xmlns="http://www.genicam.org/GenApi/Version_1_1"
    xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance"
    xsi:schemaLocation="http://www.genicam.org/GenApi/Version_1_1 http://www.genicam.org/GenApi/GenApiSchema_Version_1_1.xsd">)";

static constexpr const char* DOCUMENT_END = "</RegisterDescription>";

// The `GevDevice` nodes show the camera that `DeviceSelector` selects. A command writes 1 into the node named after it with `Done` at the end.
static constexpr const char* INTERFACE_NODES = R"(
  <Category Name="Root"/>
  <Integer Name="GevInterfaceSubnetIPAddress"><Value>0</Value><Representation>IPV4Address</Representation></Integer>
  <Integer Name="GevInterfaceSubnetMask"><Value>0xFFFFFF00</Value><Representation>IPV4Address</Representation></Integer>
  <Integer Name="DeviceSelector"><Value>0</Value><Min>0</Min><Max>3</Max></Integer>
  <Integer Name="GevDeviceIPAddress"><Value>0</Value><Representation>IPV4Address</Representation></Integer>
  <Integer Name="GevDeviceSubnetMask"><Value>0xFFFF0000</Value><Representation>IPV4Address</Representation></Integer>
  <Integer Name="GevDeviceForceIPAddress"><Value>0</Value><Representation>IPV4Address</Representation></Integer>
  <Integer Name="GevDeviceForceSubnetMask"><Value>0</Value><Representation>IPV4Address</Representation></Integer>
  <Command Name="GevDeviceForceIP"><pValue>GevDeviceForceIPDone</pValue><CommandValue>1</CommandValue></Command>
  <Integer Name="GevDeviceForceIPDone"><Value>0</Value></Integer>
  <Integer Name="ActionDeviceKey"><Value>0</Value></Integer>
  <Integer Name="ActionGroupKey"><Value>0</Value></Integer>
  <Integer Name="ActionGroupMask"><Value>0</Value></Integer>
  <Command Name="ActionCommand"><pValue>ActionCommandDone</pValue><CommandValue>1</CommandValue></Command>
  <Integer Name="ActionCommandDone"><Value>0</Value></Integer>)";

// Only settings below `Root` that are streamable can be saved in a file. A node with `pValue` keeps its value in the register of that name.
static constexpr const char* CAMERA_NODES = R"(
  <Category Name="Root"><pFeature>TriggerMode</pFeature></Category>
  <Port Name="Device"/>
  <Enumeration Name="TriggerSelector">
    <EnumEntry Name="ExposureStart"><Value>0</Value></EnumEntry>
    <EnumEntry Name="FrameStart"><Value>1</Value></EnumEntry>
    <pValue>TriggerSelectorRegister</pValue>
  </Enumeration>
  <Enumeration Name="TriggerMode">
    <Streamable>Yes</Streamable>
    <EnumEntry Name="Off"><Value>0</Value></EnumEntry>
    <EnumEntry Name="On"><Value>1</Value></EnumEntry>
    <pValue>TriggerModeRegister</pValue>
  </Enumeration>
  <Enumeration Name="TriggerSource">
    <pIsLocked>TriggerModeIsOff</pIsLocked>
    <EnumEntry Name="Line0"><Value>0</Value></EnumEntry>
    <EnumEntry Name="Software"><Value>1</Value></EnumEntry>
    <EnumEntry Name="Action0"><Value>2</Value></EnumEntry>
    <pValue>TriggerSourceRegister</pValue>
  </Enumeration>
  <IntSwissKnife Name="TriggerModeIsOff"><pVariable Name="MODE">TriggerModeRegister</pVariable><Formula>MODE = 0</Formula></IntSwissKnife>
  <Integer Name="ActionDeviceKey"><ImposedAccessMode>WO</ImposedAccessMode><pValue>ActionDeviceKeyRegister</pValue></Integer>
  <Integer Name="ActionGroupKey"><pValue>ActionGroupKeyRegister</pValue></Integer>
  <Integer Name="ActionGroupMask"><pValue>ActionGroupMaskRegister</pValue></Integer>
  <Integer Name="GevCurrentIPAddress"><Value>0xA9FE0101</Value><Representation>IPV4Address</Representation></Integer>
  <Integer Name="GevHeartbeatTimeout"><Value>3000</Value></Integer>
  <Command Name="TriggerSoftware"><pValue>TriggerSoftwareDone</pValue><CommandValue>1</CommandValue></Command>
  <Integer Name="Width"><pValue>WidthRegister</pValue></Integer>
  <Integer Name="Height"><pValue>HeightRegister</pValue></Integer>
  <Integer Name="PayloadSize"><pValue>PayloadSizeRegister</pValue></Integer>
  <Enumeration Name="PixelFormat">
    <EnumEntry Name="Mono8"><Value>0</Value></EnumEntry>
    <EnumEntry Name="Mono12"><Value>1</Value></EnumEntry>
    <EnumEntry Name="BayerRG8"><Value>2</Value></EnumEntry>
    <EnumEntry Name="BayerGR8"><Value>3</Value></EnumEntry>
    <EnumEntry Name="BayerGB8"><Value>4</Value></EnumEntry>
    <EnumEntry Name="BayerBG8"><Value>5</Value></EnumEntry>
    <EnumEntry Name="BayerRG12"><Value>6</Value></EnumEntry>
    <EnumEntry Name="RGB8"><Value>7</Value></EnumEntry>
    <pValue>PixelFormatRegister</pValue>
  </Enumeration>
  <Float Name="ExposureTime"><pValue>ExposureTimeRegister</pValue><Min>1</Min><Max>16777215</Max><Unit>us</Unit></Float>
  <Float Name="Gain"><pValue>GainRegister</pValue><Min>0</Min><Max>208</Max></Float>
  <Float Name="AcquisitionFrameRate"><pValue>FrameRateRegister</pValue><Min>0.0596047</Min><pMax>HighestFrameRate</pMax><Unit>Hz</Unit></Float>
  <Float Name="HighestFrameRate"><pValue>HighestFrameRateRegister</pValue></Float>
  <Enumeration Name="BalanceRatioSelector">
    <EnumEntry Name="Red"><Value>0</Value></EnumEntry>
    <EnumEntry Name="Green"><Value>1</Value></EnumEntry>
    <EnumEntry Name="Blue"><Value>2</Value></EnumEntry>
    <pValue>BalanceRatioSelectorRegister</pValue>
  </Enumeration>
  <Float Name="BalanceRatio"><pValue>BalanceRatioRegister</pValue><Min>0</Min><Max>959</Max></Float>
  <Enumeration Name="BalanceWhiteAuto">
    <EnumEntry Name="Off"><Value>0</Value></EnumEntry>
    <EnumEntry Name="Once"><Value>1</Value></EnumEntry>
    <EnumEntry Name="Continuous"><Value>2</Value></EnumEntry>
    <pValue>BalanceWhiteAutoRegister</pValue>
  </Enumeration>
  <Boolean Name="PtpEnable"><pValue>PtpEnableRegister</pValue><OnValue>1</OnValue><OffValue>0</OffValue></Boolean>
  <Command Name="PtpDataSetLatch"><pIsAvailable>PtpEnableRegister</pIsAvailable><pValue>PtpDataSetLatchDone</pValue><CommandValue>1</CommandValue></Command>
  <Enumeration Name="PtpStatus">
    <pIsAvailable>PtpEnableRegister</pIsAvailable>
    <EnumEntry Name="Initializing"><Value>1</Value></EnumEntry>
    <EnumEntry Name="Faulty"><Value>2</Value></EnumEntry>
    <EnumEntry Name="Disabled"><Value>3</Value></EnumEntry>
    <EnumEntry Name="Listening"><Value>4</Value></EnumEntry>
    <EnumEntry Name="PreMaster"><Value>5</Value></EnumEntry>
    <EnumEntry Name="Master"><Value>6</Value></EnumEntry>
    <EnumEntry Name="Passive"><Value>7</Value></EnumEntry>
    <EnumEntry Name="Uncalibrated"><Value>8</Value></EnumEntry>
    <EnumEntry Name="Slave"><Value>9</Value></EnumEntry>
    <pValue>LatchedPtpStatusRegister</pValue>
  </Enumeration>
  <Integer Name="PtpGrandmasterClockID"><pIsAvailable>PtpClockIsKnown</pIsAvailable><pValue>LatchedPtpClockRegister</pValue><Representation>HexNumber</Representation></Integer>
  <IntSwissKnife Name="PtpClockIsKnown">
    <pVariable Name="ON">PtpEnableRegister</pVariable>
    <pVariable Name="STATUS">LatchedPtpStatusRegister</pVariable>
    <Formula>(ON = 1) &amp;&amp; ((STATUS = 6) || (STATUS = 9))</Formula>
  </IntSwissKnife>)";

/**
 * @brief Place in the memory of the camera that holds the value of a setting.
 */
struct Register
{
    const char* pszName;                  ///< Name of its node
    const char* pszSelector = nullptr;    ///< Register that selects one of several values, if there are several
    bool bFloat = false;                  ///< Whether it holds a floating-point number instead of a whole one
    std::vector<double> valuesAtStart{0}; ///< Values when the camera is switched on, one for each position of the selector
};

static constexpr size_t REGISTER_SIZE = 8;
static constexpr size_t REGISTERS_PER_SETTING = 4;

// What the nodes of the camera above make of `FrameStart`, `On` and `Action0`.
static constexpr size_t FRAME_START_VALUE = 1;
static constexpr uint64_t TRIGGER_ON_VALUE = 1;
static constexpr uint64_t ACTION_SOURCE_VALUE = 2;

// The numbers of a real camera, STC-MCS500POE, except for the size of the image.
static const std::vector<Register> REGISTERS{
    {.pszName = "TriggerSelectorRegister"},
    {.pszName = "TriggerModeRegister", .pszSelector = "TriggerSelectorRegister"},
    {.pszName = "TriggerSourceRegister", .pszSelector = "TriggerSelectorRegister"},
    {.pszName = "TriggerSoftwareDone"},
    {.pszName = "ActionDeviceKeyRegister"},
    {.pszName = "ActionGroupKeyRegister"},
    {.pszName = "ActionGroupMaskRegister"},
    {.pszName = "WidthRegister", .valuesAtStart = {IMAGE_WIDTH}},
    {.pszName = "HeightRegister", .valuesAtStart = {IMAGE_HEIGHT}},
    {.pszName = "PayloadSizeRegister", .valuesAtStart = {IMAGE_WIDTH * IMAGE_HEIGHT}},
    {.pszName = "PixelFormatRegister"},
    {.pszName = "ExposureTimeRegister", .valuesAtStart = {45345}},
    {.pszName = "GainRegister", .valuesAtStart = {57}},
    {.pszName = "FrameRateRegister", .bFloat = true, .valuesAtStart = {21.954}},
    {.pszName = "HighestFrameRateRegister", .bFloat = true, .valuesAtStart = {21.954}},
    {.pszName = "BalanceRatioSelectorRegister"},
    {.pszName = "BalanceRatioRegister", .pszSelector = "BalanceRatioSelectorRegister", .bFloat = true, .valuesAtStart = {24, 5, 99}},
    {.pszName = "BalanceWhiteAutoRegister"},
    {.pszName = "PtpEnableRegister"},
    {.pszName = "PtpDataSetLatchDone"},
    {.pszName = "PtpStatusRegister", .valuesAtStart = {1}},
    {.pszName = "PtpClockRegister"},
    {.pszName = "LatchedPtpStatusRegister", .valuesAtStart = {1}},
    {.pszName = "LatchedPtpClockRegister"}};

static constexpr const char* LINK_COMMAND_TIMEOUT = "LinkCommandTimeout";
static constexpr const char* LINK_COMMAND_RETRY_COUNT = "LinkCommandRetryCount";

// The computer keeps these for each connection, and the camera does not know them. Types and values are those of the SDK.
static constexpr const char* CONNECTION_NODES = R"(
  <Category Name="Root"/>
  <Float Name="LinkCommandTimeout"><Value>1010000</Value><Unit>us</Unit></Float>
  <Integer Name="LinkCommandRetryCount"><Value>3</Value><Min>0</Min></Integer>)";

/**
 * @brief Describe a register the way the camera describes it to the computer.
 * @param description Register to describe
 * @param address Place of its first value in the memory
 * @return Node of the register
 */
static std::string DescribeRegister(const Register& description, size_t address)
{
    const std::string sIndex = description.pszSelector == nullptr ? "" : std::format("<pIndex Offset=\"{}\">{}</pIndex>", REGISTER_SIZE, description.pszSelector);
    const std::string sPlace = std::format("<Address>{}</Address>{}<Length>{}</Length><AccessMode>RW</AccessMode><pPort>Device</pPort>", address, sIndex, REGISTER_SIZE);
    return description.bFloat ? std::format("<FloatReg Name=\"{}\">{}<Endianess>LittleEndian</Endianess></FloatReg>", description.pszName, sPlace)
                              : std::format("<IntReg Name=\"{}\">{}<Sign>Unsigned</Sign><Endianess>LittleEndian</Endianess></IntReg>", description.pszName, sPlace);
}

static std::string GetCameraDocument(const std::optional<std::string>& missingNode)
{
    std::string sNodes = CAMERA_NODES;
    for (size_t i = 0; i < REGISTERS.size(); ++i)
    {
        sNodes += DescribeRegister(REGISTERS.at(i), i * REGISTERS_PER_SETTING * REGISTER_SIZE);
    }
    // Renamed instead of cut out, because other nodes refer to it by name.
    return DOCUMENT_START + (missingNode ? std::regex_replace(sNodes, std::regex{*missingNode}, "Other$&") : sNodes) + DOCUMENT_END;
}

/**
 * @brief Get the memory of a camera that has just been switched on.
 * @return Bytes of all registers
 */
static std::vector<uint8_t> MakeMemory()
{
    std::vector<uint8_t> memory(REGISTERS.size() * REGISTERS_PER_SETTING * REGISTER_SIZE);
    for (size_t i = 0; i < REGISTERS.size(); ++i)
    {
        const Register& description = REGISTERS.at(i);
        for (size_t position = 0; position < description.valuesAtStart.size(); ++position)
        {
            const double value = description.valuesAtStart.at(position);
            const uint64_t bits = description.bFloat ? std::bit_cast<uint64_t>(value) : static_cast<uint64_t>(value);
            std::memcpy(&memory.at((i * REGISTERS_PER_SETTING + position) * REGISTER_SIZE), &bits, REGISTER_SIZE);
        }
    }
    return memory;
}

/**
 * @brief Read a whole number from the memory of a camera.
 * @param memory Bytes of all registers
 * @param sName Name of the register, which must be one of `REGISTERS`
 * @param position Position of the selector, for a register that holds several values
 * @return Number that the register holds now
 */
static uint64_t ReadRegister(const std::vector<uint8_t>& memory, std::string_view sName, size_t position = 0)
{
    const auto index = static_cast<size_t>(std::ranges::find(REGISTERS, sName, &Register::pszName) - REGISTERS.begin());
    uint64_t value = 0;
    std::memcpy(&value, &memory.at((index * REGISTERS_PER_SETTING + position) * REGISTER_SIZE), REGISTER_SIZE);
    return value;
}

static uint32_t ToNumber(const std::string& sAddress)
{
    return ntohl(inet_addr(sAddress.c_str()));
}

static std::string ToText(uint32_t address)
{
    return inet_ntoa(in_addr{.s_addr = htonl(address)});
}

static std::map<std::string, std::string> ReadSettings(const GenApi::CNodeMapRef& nodeMap)
{
    std::map<std::string, std::string> settings;
    GenApi::NodeList_t nodes;
    nodeMap._GetNodes(nodes);
    for (GenApi::INode* pNode : nodes)
    {
        const GenApi::CValuePtr pValue{pNode};
        if (GenApi::IsReadable(pValue))
        {
            settings[pNode->GetName().c_str()] = pValue->ToString().c_str();
        }
    }
    return settings;
}

KnownCamera GetKnownCamera()
{
    const auto& [sSerialNumber, assigned] = *CAMERA_MAP.begin();
    return {sSerialNumber, assigned.first, assigned.second, ToText(ToNumber(assigned.first) ^ 1U)};
}

std::vector<OwnAddress> GetOwnAddresses()
{
    ifaddrs* pFirst = nullptr;
    if (getifaddrs(&pFirst) != 0)
    {
        throw std::runtime_error("the addresses of this computer cannot be read");
    }

    const std::unique_ptr<ifaddrs, decltype(&freeifaddrs)> pEntries{pFirst, &freeifaddrs};
    std::map<std::string, uint32_t> speeds;
    std::vector<OwnAddress> addresses;
    // The entry with the speed of an adapter comes before those with its addresses.
    for (const ifaddrs* pEntry = pFirst; pEntry != nullptr; pEntry = pEntry->ifa_next)
    {
        if (pEntry->ifa_addr != nullptr && pEntry->ifa_addr->sa_family == AF_LINK)
        {
            speeds[pEntry->ifa_name] = static_cast<const if_data*>(pEntry->ifa_data)->ifi_baudrate;
        }
        if (pEntry->ifa_addr != nullptr && pEntry->ifa_addr->sa_family == AF_INET)
        {
            addresses.push_back({.sAddress = inet_ntoa(reinterpret_cast<const sockaddr_in*>(pEntry->ifa_addr)->sin_addr), .bitsPerSecond = speeds.at(pEntry->ifa_name)});
        }
    }
    return addresses;
}

void PrintTo(const SentCommand& command, std::ostream* pStream)
{
    *pStream << std::format("{} ({:.0f} us, {} retries)", command.sName, command.timeout, command.retryCount);
}

std::vector<uint8_t> GetPixels(const StApi::IStImage& image)
{
    const auto* pFirst = static_cast<const uint8_t*>(image.GetImageBuffer());
    return {pFirst, pFirst + image.GetImageLinePitch() * image.GetImageHeight()};
}

// Threads of the code under test that are in a function of the system or of a network interface.
static std::atomic<int> g_iPortUsers{0};
// A function of the SDK may run code of the test, which may call the SDK again.
static thread_local int g_iPortCallsOfThread = 0;

CPortCall::CPortCall()
{
    if (g_iPortCallsOfThread++ == 0 && g_iPortUsers++ > 0)
    {
        ADD_FAILURE() << "Two threads used the system or its network interfaces at the same time.";
    }
}

CPortCall::~CPortCall()
{
    if (--g_iPortCallsOfThread == 0)
    {
        --g_iPortUsers;
    }
}

/**
 * @brief Way to the registers of the camera, which GenApi uses to read and write its settings.
 */
class CFakeCamera::CRegisterPort final : public GenApi::IPort
{
public:
    /**
     * @param memory Registers, which must outlive the port
     * @param onAccess Runs before each access, such as code that throws
     */
    CRegisterPort(std::vector<uint8_t>& memory, std::function<void()> onAccess)
        : m_memory(memory),
          m_onAccess(std::move(onAccess))
    {
    }

    GenApi::EAccessMode GetAccessMode() const override
    {
        return GenApi::RW;
    }

    void Read(void* pBuffer, int64_t address, int64_t length) override
    {
        m_onAccess();
        std::memcpy(pBuffer, &m_memory.at(static_cast<size_t>(address)), static_cast<size_t>(length));
    }

    void Write(const void* pBuffer, int64_t address, int64_t length) override
    {
        m_onAccess();
        std::memcpy(&m_memory.at(static_cast<size_t>(address)), pBuffer, static_cast<size_t>(length));
    }

private:
    std::vector<uint8_t>& m_memory;
    std::function<void()> m_onAccess;
};

CFakeCamera::CFakeCamera(const std::string& sSerialNumber, const std::string& sHostAddress, const std::optional<std::string>& missingNode)
    : m_pImage(StApi::CreateIStImageBuffer())
{
    m_interfaceNodes._LoadXMLFromString((std::string{DOCUMENT_START} + INTERFACE_NODES + DOCUMENT_END).c_str());
    SwitchOn(missingNode);
    m_connectionNodes._LoadXMLFromString((std::string{DOCUMENT_START} + CONNECTION_NODES + DOCUMENT_END).c_str());
    GenApi::CIntegerPtr{GetNode(GEV_INTERFACE_SUBNET_IP_ADDRESS)}->SetValue(ToNumber(sHostAddress));

    ON_CALL(m_deviceInfo, GetSerialNumber).WillByDefault(Return(sSerialNumber.c_str()));
    ON_CALL(m_deviceInfo, GetDisplayName).WillByDefault(Return("Fake camera"));
    ON_CALL(m_deviceInfo, GetModel).WillByDefault(Return("Fake model"));
    ON_CALL(m_deviceInfo, GetAccessStatus).WillByDefault([this] { return m_bConnected ? STGENTL_NAMESPACE::DEVICE_ACCESS_STATUS_OPEN_READWRITE : m_accessStatus.load(); });
    ON_CALL(m_interfaceInfo, GetDisplayName).WillByDefault(Return(std::format("Port of {}", sSerialNumber).c_str()));
    ON_CALL(m_interfaceInfo, GetID).WillByDefault(Return(std::format("[Port of {}]", sSerialNumber).c_str()));
    ConnectInterfaceMocks();
    ConnectDeviceMocks();
    ConnectStreamMocks();
    ConnectBufferMocks();

    ShowSelectedCamera();
    SetOnWrite(DEVICE_SELECTOR, [this] {
        const CPortCall call = UseInterface();
        ShowSelectedCamera();
    });
    SetOnWrite(GEV_DEVICE_FORCE_IP, [this] { GetSelectedCamera().m_forcedAddress = GenApi::CIntegerPtr{GetNode(GEV_DEVICE_FORCE_IP_ADDRESS)}->GetValue(); });
    SetOnWrite("PtpDataSetLatch", [this] { LatchClock(); });
    SetOnWrite("ActionCommand", [this] {
        const CPortCall call = UseInterface();
        SendSignal();
    });
}

CFakeCamera::~CFakeCamera()
{
    for (const GenApi::CallbackHandleType callback : m_writeCallbacks)
    {
        GenApi::Deregister(callback);
    }
    DestroyCallback();
}

StApi::IStInterface* CFakeCamera::GetInterface() noexcept
{
    return &m_interface;
}

void CFakeCamera::SetInterfaceListed(bool bListed) noexcept
{
    m_bInterfaceListed = bListed;
}

void CFakeCamera::SetPluggedIn(bool bPluggedIn) noexcept
{
    m_bPluggedIn = bPluggedIn;
}

void CFakeCamera::AddNeighbor(CFakeCamera& neighbor)
{
    m_neighbors.emplace_back(neighbor);
    const int64_t ownAddress = GenApi::CIntegerPtr{GetNode(CAMERA_IP_ADDRESS)}->GetValue();
    GenApi::CIntegerPtr{neighbor.GetNode(CAMERA_IP_ADDRESS)}->SetValue(ownAddress + static_cast<int64_t>(m_neighbors.size()));
}

void CFakeCamera::UpdateList() noexcept
{
    m_bListed = m_bPluggedIn.load();
    for (CFakeCamera& neighbor : m_neighbors)
    {
        neighbor.m_bListed = neighbor.m_bPluggedIn.load();
    }
}

void CFakeCamera::SetAccessStatus(STGENTL_NAMESPACE::DEVICE_ACCESS_STATUS status) noexcept
{
    m_accessStatus = status;
}

void CFakeCamera::SetOnSearch(std::function<void()> onSearch)
{
    m_onSearch = std::move(onSearch);
}

void CFakeCamera::SetOnRead(std::function<void()> onRead)
{
    m_onRead = std::move(onRead);
}

void CFakeCamera::SetOnImageRead(std::function<void()> onImageRead)
{
    m_onImageRead = std::move(onImageRead);
}

void CFakeCamera::SetOnWrite(const std::string& sName, std::function<void()> onWrite)
{
    const std::function<void(GenApi::INode*)> onNode = [onWrite = std::move(onWrite)](GenApi::INode*) { onWrite(); };
    m_writeCallbacks.push_back(GenApi::Register(GetNode(sName), onNode));
}

bool CFakeCamera::IsConnected() const noexcept
{
    return m_bConnected;
}

bool CFakeCamera::IsNetworkInUse() const noexcept
{
    return m_bConnected || std::ranges::any_of(m_neighbors, &CFakeCamera::IsConnected);
}

int CFakeCamera::GetConnectionCount() const noexcept
{
    return m_iConnectionCount;
}

int CFakeCamera::GetStartCount() const noexcept
{
    return m_iStartCount;
}

const std::vector<SentCommand>& CFakeCamera::GetSentCommands() const noexcept
{
    return m_sentCommands;
}

bool CFakeCamera::IsReceiving() const noexcept
{
    return m_bReceiving;
}

void CFakeCamera::RefuseToStart(const std::string& sCause)
{
    ON_CALL(m_device, AcquisitionStart).WillByDefault([sCause] { throw RUNTIME_EXCEPTION(sCause); });
}

void CFakeCamera::RefuseToStop(const std::string& sCause)
{
    ON_CALL(m_device, AcquisitionStop).WillByDefault([sCause] { throw RUNTIME_EXCEPTION(sCause); });
}

void CFakeCamera::FailToStopReceivingOnce(const std::string& sCause)
{
    m_sStopReceivingFailure = sCause;
}

void CFakeCamera::LockSetting(const std::string& sName)
{
    GetNode(sName)->ImposeAccessMode(GenApi::RO);
}

void CFakeCamera::ChangeSetting(const std::string& sName, const std::string& sValue)
{
    // The computer may have written settings since the last call.
    m_ownNodes._InvalidateNodes();
    const GenApi::CValuePtr pSetting{m_ownNodes._GetNode(sName.c_str())};
    pSetting->FromString(sValue.c_str());
}

void CFakeCamera::SetClock(const std::string& sStatus, uint64_t clockID)
{
    const GenApi::CEnumerationPtr pStatus{m_ownNodes._GetNode("PtpStatus")};
    ChangeSetting("PtpStatusRegister", std::to_string(GenApi::CEnumEntryPtr{pStatus->GetEntryByName(sStatus.c_str())}->GetValue()));
    ChangeSetting("PtpClockRegister", std::to_string(clockID));
}

void CFakeCamera::StopAnswering(int iAnswersLeft) noexcept
{
    m_answersLeft = iAnswersLeft;
}

std::chrono::duration<double> CFakeCamera::GetTimeWaited() const noexcept
{
    return m_timeWaited;
}

std::string CFakeCamera::GetSetting(const std::string& sName) const
{
    return GenApi::CValuePtr{GetNode(sName)}->ToString().c_str();
}

std::map<std::string, std::string> CFakeCamera::GetSettings() const
{
    std::map<std::string, std::string> settings = ReadSettings(m_interfaceNodes);
    settings.merge(GetCameraSettings());
    return settings;
}

std::map<std::string, std::string> CFakeCamera::GetCameraSettings() const
{
    return ReadSettings(m_cameraNodes);
}

bool CFakeCamera::IsExecuted(const std::string& sName) const
{
    return GenApi::CIntegerPtr{GetNode(sName + "Done")}->GetValue() != 0;
}

void CFakeCamera::DeliverImage(uint64_t frameID, StApi::EStPixelFormatNamingConvention_t pixelFormat)
{
    m_pImage->CreateBuffer(IMAGE_WIDTH, IMAGE_HEIGHT, pixelFormat);
    FillImage(static_cast<uint8_t>(frameID));
    AnnounceImage(frameID);
}

void CFakeCamera::DeliverPixels(const std::vector<uint8_t>& pixels, StApi::EStPixelFormatNamingConvention_t pixelFormat)
{
    m_pImage->CreateBuffer(IMAGE_WIDTH, IMAGE_HEIGHT, pixelFormat);
    if (pixels.size() != m_pImage->GetBufferSize())
    {
        throw std::invalid_argument("the bytes do not fill the image");
    }
    std::ranges::copy(pixels, static_cast<uint8_t*>(m_pImage->GetBufferPtr()));
    AnnounceImage(1);
}

void CFakeCamera::DeliverEmptyBuffer()
{
    ON_CALL(m_bufferInfo, IsImagePresent).WillByDefault(Return(false));
    AnnounceBuffer();
}

void CFakeCamera::DeliverUnreadableImage(const std::string& sCause)
{
    ON_CALL(m_bufferInfo, IsImagePresent).WillByDefault(Return(true));
    ON_CALL(m_buffer, GetIStImage).WillByDefault([sCause]() -> StApi::IStImage* { throw RUNTIME_EXCEPTION(sCause); });
    AnnounceBuffer();
}

int CFakeCamera::GetBuffersInUse() const noexcept
{
    return m_iBuffersInUse;
}

GenApi::CNodePtr CFakeCamera::GetNode(const std::string& sName) const
{
    for (const GenApi::CNodeMapRef* pNodes : {&m_interfaceNodes, &m_cameraNodes, &m_connectionNodes})
    {
        if (GenApi::INode* pNode = pNodes->_GetNode(sName.c_str()))
        {
            return pNode;
        }
    }
    throw std::invalid_argument("the fake camera has no node named " + sName);
}

void CFakeCamera::SwitchOn(const std::optional<std::string>& missingNode)
{
    m_registers = MakeMemory();
    m_pComputerAccess = std::make_unique<CRegisterPort>(m_registers, [this] { Answer(); });
    m_pOwnAccess = std::make_unique<CRegisterPort>(m_registers, [] {});

    const std::string sDocument = GetCameraDocument(missingNode);
    m_cameraNodes._LoadXMLFromString(sDocument.c_str());
    m_cameraNodes._Connect(m_pComputerAccess.get());
    m_ownNodes._LoadXMLFromString(sDocument.c_str());
    m_ownNodes._Connect(m_pOwnAccess.get());
}

void CFakeCamera::LatchClock()
{
    m_ownNodes._InvalidateNodes();
    // GenApi also calls this when the computer only forgets what it has read.
    if (GenApi::CIntegerPtr{m_ownNodes._GetNode("PtpDataSetLatchDone")}->GetValue() == 0)
    {
        return;
    }

    for (const std::string sName : {"PtpStatusRegister", "PtpClockRegister"})
    {
        const GenApi::CValuePtr pNow{m_ownNodes._GetNode(sName.c_str())};
        ChangeSetting("Latched" + sName, pNow->ToString().c_str());
    }
    ChangeSetting("PtpDataSetLatchDone", "0");
}

void CFakeCamera::SendSignal()
{
    const auto read = [this](const char* pszName) { return static_cast<uint64_t>(GenApi::CIntegerPtr{m_interfaceNodes._GetNode(pszName)}->GetValue()); };
    const uint64_t deviceKey = read("ActionDeviceKey");
    const uint64_t groupKey = read("ActionGroupKey");
    const uint64_t groupMask = read("ActionGroupMask");
    TakeSignal(deviceKey, groupKey, groupMask);
    for (CFakeCamera& neighbor : m_neighbors)
    {
        neighbor.TakeSignal(deviceKey, groupKey, groupMask);
    }
}

void CFakeCamera::TakeSignal(uint64_t deviceKey, uint64_t groupKey, uint64_t groupMask)
{
    const bool bMeant = ReadRegister(m_registers, "ActionDeviceKeyRegister") == deviceKey && ReadRegister(m_registers, "ActionGroupKeyRegister") == groupKey && (ReadRegister(m_registers, "ActionGroupMaskRegister") & groupMask) != 0;
    const bool bWaiting = m_bCapturing && ReadRegister(m_registers, "TriggerModeRegister", FRAME_START_VALUE) == TRIGGER_ON_VALUE && ReadRegister(m_registers, "TriggerSourceRegister", FRAME_START_VALUE) == ACTION_SOURCE_VALUE;
    if (bMeant && bWaiting)
    {
        DeliverImage(++m_signaledImages, StApi::StPFNC_Mono8);
    }
}

void CFakeCamera::Answer()
{
    if (!m_answersLeft)
    {
        return;
    }
    if (*m_answersLeft > 0)
    {
        --*m_answersLeft;
        return;
    }
    const std::chrono::duration<double, std::micro> timeout{GenApi::CFloatPtr{GetNode(LINK_COMMAND_TIMEOUT)}->GetValue()};
    m_timeWaited += timeout * (1 + GenApi::CIntegerPtr{GetNode(LINK_COMMAND_RETRY_COUNT)}->GetValue());
    throw StApi::CStGenTLErrorException(STGENTL_NAMESPACE::GC_ERR_IO, "GCReadPort", "The camera does not answer.", __FILE__, __LINE__, "GenTLErrorException");
}

CPortCall CFakeCamera::UseInterface() const
{
    EXPECT_TRUE(m_bInterfaceListed) << "The code under test used a network interface that the system does not list any more.";
    return {};
}

void CFakeCamera::ConnectInterfaceMocks()
{
    ON_CALL(m_interfacePort, GetINodeMap).WillByDefault(Return(m_interfaceNodes._Ptr));
    ON_CALL(m_interface, GetIStPort).WillByDefault([this] {
        const CPortCall call = UseInterface();
        return &m_interfacePort;
    });
    ON_CALL(m_interface, GetIStInterfaceInfo).WillByDefault([this] {
        const CPortCall call = UseInterface();
        return &m_interfaceInfo;
    });
    ON_CALL(m_interface, GetDeviceCount).WillByDefault([this] {
        const CPortCall call = UseInterface();
        return m_bListed ? static_cast<uint32_t>(1 + std::ranges::count_if(m_neighbors, [](const CFakeCamera& neighbor) { return neighbor.m_bListed.load(); })) : 0U;
    });
    ON_CALL(m_interface, GetIStDeviceInfo).WillByDefault([this](size_t index) {
        const CPortCall call = UseInterface();
        return GetCamera(index).ReadInfo();
    });
    ON_CALL(m_interface, CreateIStDevice(An<size_t>(), _)).WillByDefault([this](size_t index, STGENTL_NAMESPACE::DEVICE_ACCESS_FLAGS) {
        const CPortCall call = UseInterface();
        return GetCamera(index).Connect();
    });
    ON_CALL(m_interface, UpdateDeviceList).WillByDefault([this] {
        const CPortCall call = UseInterface();
        Search();
        return true;
    });
}

void CFakeCamera::ConnectDeviceMocks()
{
    ON_CALL(m_cameraPort, GetINodeMap).WillByDefault(Return(m_cameraNodes._Ptr));
    ON_CALL(m_connectionPort, GetINodeMap).WillByDefault(Return(m_connectionNodes._Ptr));
    ON_CALL(m_device, GetIStDeviceInfo).WillByDefault(Return(&m_deviceInfo));
    ON_CALL(m_device, GetRemoteIStPort).WillByDefault(Return(&m_cameraPort));
    ON_CALL(m_device, GetLocalIStPort).WillByDefault(Return(&m_connectionPort));
    ON_CALL(m_device, CreateIStDataStream).WillByDefault(Return(&m_dataStream));
    ON_CALL(m_device, AcquisitionStart).WillByDefault([this] {
        Answer();
        ++m_iStartCount;
        m_bCapturing = true;
        m_signaledImages = 0;
        RecordCommand("AcquisitionStart");
    });
    ON_CALL(m_device, AcquisitionStop).WillByDefault([this] {
        Answer();
        m_bCapturing = false;
        RecordCommand("AcquisitionStop");
    });
    ON_CALL(m_device, Release).WillByDefault([this] {
        RecordCommand("Release");
        m_bConnected = false;
    });
}

void CFakeCamera::ConnectStreamMocks()
{
    ON_CALL(m_dataStream, RegisterCallback).WillByDefault([this](StApi::IStCallback* pCallback) {
        m_pCallback = pCallback;
        return pCallback;
    });
    ON_CALL(m_dataStream, Release).WillByDefault([this] { DestroyCallback(); });
    ON_CALL(m_dataStream, StartAcquisition).WillByDefault([this] {
        if (m_bReceiving)
        {
            throw RUNTIME_EXCEPTION("The stream has already been started.");
        }
        m_bReceiving = true;
    });
    ON_CALL(m_dataStream, StopAcquisition).WillByDefault([this] {
        if (!m_bReceiving)
        {
            throw RUNTIME_EXCEPTION("The stream has not been started.");
        }
        if (!m_sStopReceivingFailure.empty())
        {
            throw RUNTIME_EXCEPTION(std::exchange(m_sStopReceivingFailure, {}));
        }
        m_bReceiving = false;
    });
}

void CFakeCamera::ConnectBufferMocks()
{
    ON_CALL(m_dataStream, RetrieveBuffer).WillByDefault([this] {
        ++m_iBuffersInUse;
        return &m_buffer;
    });
    ON_CALL(m_buffer, Release).WillByDefault([this] {
        --m_iBuffersInUse;
        // The SDK writes later frames into a buffer that it gets back.
        FillImage(UINT8_MAX);
    });
    ON_CALL(m_buffer, GetIStStreamBufferInfo).WillByDefault(Return(&m_bufferInfo));
    ON_CALL(m_buffer, GetIStImage).WillByDefault([this] {
        if (m_onImageRead)
        {
            m_onImageRead();
        }
        return m_pImage->GetIStImage();
    });
}

void CFakeCamera::Search()
{
    if (m_onSearch)
    {
        m_onSearch();
    }
    UpdateList();

    // The network interface has no addresses of a camera that it does not find.
    for (const char* pszAddress : {GEV_DEVICE_IP_ADDRESS, GEV_DEVICE_FORCE_IP_ADDRESS})
    {
        GetNode(pszAddress)->ImposeAccessMode(m_bPluggedIn ? GenApi::RW : GenApi::NA);
    }
    if (m_bPluggedIn)
    {
        TakeOverForcedAddress();
        std::ranges::for_each(m_neighbors, &CFakeCamera::TakeOverForcedAddress);
        ShowSelectedCamera();
    }
}

CFakeCamera& CFakeCamera::GetCamera(size_t index)
{
    size_t position = 0;
    for (CFakeCamera& neighbor : m_neighbors)
    {
        if (neighbor.m_bListed && ++position == index)
        {
            return neighbor;
        }
    }
    // This camera answers at every position that no neighbor has.
    return *this;
}

CFakeCamera& CFakeCamera::GetSelectedCamera()
{
    return GetCamera(static_cast<size_t>(GenApi::CIntegerPtr{GetNode(DEVICE_SELECTOR)}->GetValue()));
}

void CFakeCamera::ShowSelectedCamera()
{
    const int64_t address = GenApi::CIntegerPtr{GetSelectedCamera().GetNode(CAMERA_IP_ADDRESS)}->GetValue();
    for (const char* pszAddress : {GEV_DEVICE_IP_ADDRESS, GEV_DEVICE_FORCE_IP_ADDRESS})
    {
        const GenApi::CIntegerPtr pAddress{GetNode(pszAddress)};
        if (GenApi::IsWritable(pAddress))
        {
            pAddress->SetValue(address);
        }
    }
}

void CFakeCamera::TakeOverForcedAddress()
{
    if (m_bPluggedIn && m_forcedAddress)
    {
        GenApi::CIntegerPtr{GetNode(CAMERA_IP_ADDRESS)}->SetValue(*m_forcedAddress);
        m_forcedAddress.reset();
    }
}

const StApi::IStDeviceInfo* CFakeCamera::ReadInfo()
{
    if (m_onRead)
    {
        m_onRead();
    }
    return &m_deviceInfo;
}

StApi::IStDeviceReleasable* CFakeCamera::Connect()
{
    if (m_bConnected)
    {
        throw RUNTIME_EXCEPTION("The camera accepts only one connection at a time.");
    }
    m_bConnected = true;
    ++m_iConnectionCount;
    return &m_device;
}

void CFakeCamera::RecordCommand(const std::string& sName)
{
    m_sentCommands.push_back({.sName = sName, .timeout = GenApi::CFloatPtr{GetNode(LINK_COMMAND_TIMEOUT)}->GetValue(), .retryCount = GenApi::CIntegerPtr{GetNode(LINK_COMMAND_RETRY_COUNT)}->GetValue()});
}

void CFakeCamera::DestroyCallback()
{
    if (m_pCallback != nullptr)
    {
        m_pCallback->Destroy();
        m_pCallback = nullptr;
    }
}

void CFakeCamera::FillImage(uint8_t value)
{
    std::memset(m_pImage->GetBufferPtr(), value, m_pImage->GetBufferSize());
}

void CFakeCamera::AnnounceImage(uint64_t frameID)
{
    ON_CALL(m_bufferInfo, IsImagePresent).WillByDefault(Return(true));
    ON_CALL(m_bufferInfo, GetFrameID).WillByDefault(Return(frameID));
    ON_CALL(m_bufferInfo, GetTimestampNS).WillByDefault(Return(frameID * FRAME_INTERVAL_NS));
    AnnounceBuffer();
}

void CFakeCamera::AnnounceBuffer()
{
    testing::NiceMock<CMockNewBufferEvent> event;
    ON_CALL(event, GetCallbackType).WillByDefault(Return(StApi::StCallbackType_GenTLEvent_DataStreamNewBuffer));
    ON_CALL(event, GetIStDataStream).WillByDefault(Return(&m_dataStream));
    (*m_pCallback)(&event);
}
