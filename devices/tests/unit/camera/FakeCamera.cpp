#include "FakeCamera.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <optional>
#include <regex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <arpa/inet.h>
#include <gmock/gmock.h>

#include "config.h"

using testing::_;
using testing::An;
using testing::Return;

static constexpr size_t IMAGE_WIDTH = 8;
static constexpr size_t IMAGE_HEIGHT = 4;

static constexpr const char* DOCUMENT_START = R"(<?xml version="1.0" encoding="utf-8"?>
<RegisterDescription ModelName="Fake" VendorName="Fake" StandardNameSpace="None"
    SchemaMajorVersion="1" SchemaMinorVersion="1" SchemaSubMinorVersion="0"
    MajorVersion="1" MinorVersion="0" SubMinorVersion="0"
    ProductGuid="11111111-1111-1111-1111-111111111111" VersionGuid="22222222-2222-2222-2222-222222222222"
    xmlns="http://www.genicam.org/GenApi/Version_1_1"
    xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance"
    xsi:schemaLocation="http://www.genicam.org/GenApi/Version_1_1 http://www.genicam.org/GenApi/GenApiSchema_Version_1_1.xsd">)";

static constexpr const char* DOCUMENT_END = "</RegisterDescription>";

// A command writes 1 into the node named after it with `Done` at the end.
static constexpr const char* INTERFACE_NODES = R"(
  <Category Name="Root"/>
  <Integer Name="GevInterfaceSubnetIPAddress"><Value>0</Value><Representation>IPV4Address</Representation></Integer>
  <Integer Name="GevInterfaceSubnetMask"><Value>0xFFFFFF00</Value><Representation>IPV4Address</Representation></Integer>
  <Integer Name="DeviceSelector"><Value>0</Value><Min>0</Min><Max>3</Max></Integer>
  <Integer Name="GevDeviceIPAddress"><Value>0xA9FE0101</Value><Representation>IPV4Address</Representation></Integer>
  <Integer Name="GevDeviceSubnetMask"><Value>0xFFFF0000</Value><Representation>IPV4Address</Representation></Integer>
  <Integer Name="GevDeviceForceIPAddress"><Value>0</Value><Representation>IPV4Address</Representation></Integer>
  <Integer Name="GevDeviceForceSubnetMask"><Value>0</Value><Representation>IPV4Address</Representation></Integer>
  <Command Name="GevDeviceForceIP"><pValue>GevDeviceForceIPDone</pValue><CommandValue>1</CommandValue></Command>
  <Integer Name="GevDeviceForceIPDone"><Value>0</Value></Integer>)";

// Only settings below `Root` that are streamable can be saved in a file.
static constexpr const char* CAMERA_NODES = R"(
  <Category Name="Root"><pFeature>TriggerMode</pFeature></Category>
  <Enumeration Name="TriggerSelector">
    <EnumEntry Name="ExposureStart"><Value>0</Value></EnumEntry>
    <EnumEntry Name="FrameStart"><Value>1</Value></EnumEntry>
    <Value>0</Value>
  </Enumeration>
  <Enumeration Name="TriggerMode">
    <Streamable>Yes</Streamable>
    <EnumEntry Name="Off"><Value>0</Value></EnumEntry>
    <EnumEntry Name="On"><Value>1</Value></EnumEntry>
    <Value>0</Value>
  </Enumeration>
  <Enumeration Name="TriggerSource">
    <EnumEntry Name="Line0"><Value>0</Value></EnumEntry>
    <EnumEntry Name="Software"><Value>1</Value></EnumEntry>
    <Value>0</Value>
  </Enumeration>
  <Integer Name="GevHeartbeatTimeout"><Value>3000</Value></Integer>
  <Command Name="TriggerSoftware"><pValue>TriggerSoftwareDone</pValue><CommandValue>1</CommandValue></Command>
  <Integer Name="TriggerSoftwareDone"><Value>0</Value></Integer>)";

static std::string GetCameraDocument(const std::optional<std::string>& missingNode)
{
    // Renamed instead of cut out, because the category of the saved settings refers to nodes by name.
    const std::string sNodes = missingNode.has_value() ? std::regex_replace(CAMERA_NODES, std::regex{*missingNode}, "Other$&") : CAMERA_NODES;
    return DOCUMENT_START + sNodes + DOCUMENT_END;
}

static uint32_t ToNumber(const std::string& sAddress)
{
    return ntohl(inet_addr(sAddress.c_str()));
}

static std::string ToText(uint32_t address)
{
    return inet_ntoa(in_addr{.s_addr = htonl(address)});
}

KnownCamera GetKnownCamera()
{
    const auto& [sSerialNumber, assigned] = *CAMERA_MAP.begin();
    return {sSerialNumber, assigned.first, assigned.second, ToText(ToNumber(assigned.first) ^ 1U)};
}

std::vector<uint8_t> GetPixels(const StApi::IStImage& image)
{
    const auto* pFirst = static_cast<const uint8_t*>(image.GetImageBuffer());
    return {pFirst, pFirst + image.GetImageLinePitch() * image.GetImageHeight()};
}

CFakeCamera::CFakeCamera(const std::string& sSerialNumber, const std::string& sHostAddress, const std::optional<std::string>& missingNode)
    : m_pImage(StApi::CreateIStImageBuffer())
{
    m_interfaceNodes._LoadXMLFromString((std::string{DOCUMENT_START} + INTERFACE_NODES + DOCUMENT_END).c_str());
    m_cameraNodes._LoadXMLFromString(GetCameraDocument(missingNode).c_str());
    GenApi::CIntegerPtr{GetNode(GEV_INTERFACE_SUBNET_IP_ADDRESS)}->SetValue(ToNumber(sHostAddress));

    ON_CALL(m_deviceInfo, GetSerialNumber).WillByDefault(Return(sSerialNumber.c_str()));
    ON_CALL(m_deviceInfo, GetDisplayName).WillByDefault(Return("Fake camera"));
    ON_CALL(m_deviceInfo, GetModel).WillByDefault(Return("Fake model"));
    ConnectMocks();
}

CFakeCamera::~CFakeCamera()
{
    DestroyCallback();
}

StApi::IStInterface* CFakeCamera::GetInterface() noexcept
{
    return &m_interface;
}

void CFakeCamera::SetPluggedIn(bool bPluggedIn) noexcept
{
    m_bPluggedIn = bPluggedIn;
}

void CFakeCamera::AddNeighbor(CFakeCamera& neighbor)
{
    m_neighbors.emplace_back(neighbor);
}

void CFakeCamera::SetOnSearch(std::function<void()> onSearch)
{
    m_onSearch = std::move(onSearch);
}

void CFakeCamera::SetOnRead(std::function<void()> onRead)
{
    m_onRead = std::move(onRead);
}

bool CFakeCamera::IsConnected() const noexcept
{
    return m_bConnected;
}

int CFakeCamera::GetConnectionCount() const noexcept
{
    return m_iConnectionCount;
}

int CFakeCamera::GetStartCount() const noexcept
{
    return m_iStartCount;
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

std::string CFakeCamera::GetSetting(const std::string& sName) const
{
    return GenApi::CValuePtr{GetNode(sName)}->ToString().c_str();
}

std::map<std::string, std::string> CFakeCamera::GetSettings() const
{
    std::map<std::string, std::string> settings;
    for (const GenApi::CNodeMapRef* pNodes : {&m_interfaceNodes, &m_cameraNodes})
    {
        GenApi::NodeList_t nodes;
        pNodes->_GetNodes(nodes);
        for (GenApi::INode* pNode : nodes)
        {
            const GenApi::CValuePtr pValue{pNode};
            if (GenApi::IsReadable(pValue))
            {
                settings[pNode->GetName().c_str()] = pValue->ToString().c_str();
            }
        }
    }
    return settings;
}

bool CFakeCamera::IsExecuted(const std::string& sName) const
{
    return GenApi::CIntegerPtr{GetNode(sName + "Done")}->GetValue() != 0;
}

void CFakeCamera::DeliverImage(uint64_t frameID, StApi::EStPixelFormatNamingConvention_t pixelFormat)
{
    m_pImage->CreateBuffer(IMAGE_WIDTH, IMAGE_HEIGHT, pixelFormat);
    FillImage(static_cast<uint8_t>(frameID));
    ON_CALL(m_bufferInfo, IsImagePresent).WillByDefault(Return(true));
    ON_CALL(m_bufferInfo, GetFrameID).WillByDefault(Return(frameID));
    AnnounceBuffer();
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
    for (const GenApi::CNodeMapRef* pNodes : {&m_interfaceNodes, &m_cameraNodes})
    {
        if (GenApi::INode* pNode = pNodes->_GetNode(sName.c_str()))
        {
            return pNode;
        }
    }
    throw std::invalid_argument("the fake camera has no node named " + sName);
}

void CFakeCamera::ConnectMocks()
{
    ON_CALL(m_interfacePort, GetINodeMap).WillByDefault(Return(m_interfaceNodes._Ptr));
    ON_CALL(m_cameraPort, GetINodeMap).WillByDefault(Return(m_cameraNodes._Ptr));

    ON_CALL(m_interface, GetIStPort).WillByDefault(Return(&m_interfacePort));
    ON_CALL(m_interface, GetIStInterfaceInfo).WillByDefault(Return(&m_interfaceInfo));
    ON_CALL(m_interface, GetDeviceCount).WillByDefault([this] { return m_bPluggedIn ? static_cast<uint32_t>(1 + m_neighbors.size()) : 0U; });
    ON_CALL(m_interface, GetIStDeviceInfo).WillByDefault([this](size_t index) { return ReadInfo(index); });
    ON_CALL(m_interface, CreateIStDevice(An<size_t>(), _)).WillByDefault([this] {
        if (m_bConnected)
        {
            throw RUNTIME_EXCEPTION("The camera accepts only one connection at a time.");
        }
        m_bConnected = true;
        ++m_iConnectionCount;
        return &m_device;
    });
    ON_CALL(m_interface, UpdateDeviceList).WillByDefault([this] {
        Search();
        return true;
    });

    ON_CALL(m_device, GetIStDeviceInfo).WillByDefault(Return(&m_deviceInfo));
    ON_CALL(m_device, GetRemoteIStPort).WillByDefault(Return(&m_cameraPort));
    ON_CALL(m_device, CreateIStDataStream).WillByDefault(Return(&m_dataStream));
    ON_CALL(m_device, AcquisitionStart).WillByDefault([this] { ++m_iStartCount; });
    ON_CALL(m_device, Release).WillByDefault([this] { m_bConnected = false; });

    ConnectStreamMocks();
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
    ON_CALL(m_buffer, GetIStImage).WillByDefault([this] { return m_pImage->GetIStImage(); });
}

void CFakeCamera::Search()
{
    if (m_onSearch)
    {
        m_onSearch();
    }

    // The network interface has no addresses of a camera that it does not find.
    for (const char* pszAddress : {GEV_DEVICE_IP_ADDRESS, GEV_DEVICE_FORCE_IP_ADDRESS})
    {
        GetNode(pszAddress)->ImposeAccessMode(m_bPluggedIn ? GenApi::RW : GenApi::NA);
    }
    if (m_bPluggedIn && IsExecuted(GEV_DEVICE_FORCE_IP))
    {
        const int64_t forced = GenApi::CIntegerPtr{GetNode(GEV_DEVICE_FORCE_IP_ADDRESS)}->GetValue();
        GenApi::CIntegerPtr{GetNode(GEV_DEVICE_IP_ADDRESS)}->SetValue(forced);
    }
}

const StApi::IStDeviceInfo* CFakeCamera::ReadInfo(size_t index) const
{
    // This camera answers at every position that no neighbor has.
    const CFakeCamera& camera = index >= 1 && index <= m_neighbors.size() ? m_neighbors[index - 1].get() : *this;
    if (camera.m_onRead)
    {
        camera.m_onRead();
    }
    return &camera.m_deviceInfo;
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

void CFakeCamera::AnnounceBuffer()
{
    testing::NiceMock<CMockNewBufferEvent> event;
    ON_CALL(event, GetCallbackType).WillByDefault(Return(StApi::StCallbackType_GenTLEvent_DataStreamNewBuffer));
    ON_CALL(event, GetIStDataStream).WillByDefault(Return(&m_dataStream));
    (*m_pCallback)(&event);
}
