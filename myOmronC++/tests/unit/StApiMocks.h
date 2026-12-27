#pragma once

#include <cstddef>
#include <cstdint>

#include <StApi_TL.h>
#include <gmock/gmock.h>

/**
 * @brief Mock of a port, through which the SDK hands out a node map.
 */
class CMockPort : public StApi::IStPort
{
public:
    MOCK_METHOD(uint32_t, GetPortURLCount, (), (const, override));
    MOCK_METHOD(uint32_t, GetPortURLIndex, (), (const, override));
    MOCK_METHOD(void, SetPortURLIndex, (uint32_t), (override));
    MOCK_METHOD(const StApi::IStPortURLInfo*, GetIStPortURLInfo, (), (const, override));
    MOCK_METHOD(GenApi::INodeMap*, GetINodeMap, (), (override));
    MOCK_METHOD(const StApi::IStPortInfo*, GetIStPortInfo, (), (const, override));
    MOCK_METHOD(GenICam::gcstring, GetXMLFileName, (), (override));
    MOCK_METHOD(void, SaveXMLFile, (const GenICam::gcstring&), (override));
};

/**
 * @brief Mock of the information a camera reports about itself.
 */
class CMockDeviceInfo : public StApi::IStDeviceInfo
{
public:
    MOCK_METHOD(GenICam::gcstring, GetID, (), (const, override));
    MOCK_METHOD(GenICam::gcstring, GetVendor, (), (const, override));
    MOCK_METHOD(GenICam::gcstring, GetModel, (), (const, override));
    MOCK_METHOD(GenICam::gcstring, GetTLType, (), (const, override));
    MOCK_METHOD(GenICam::gcstring, GetDisplayName, (), (const, override));
    MOCK_METHOD(STGENTL_NAMESPACE::DEVICE_ACCESS_STATUS, GetAccessStatus, (), (const, override));
    MOCK_METHOD(GenICam::gcstring, GetUserDefinedName, (), (const, override));
    MOCK_METHOD(GenICam::gcstring, GetSerialNumber, (), (const, override));
    MOCK_METHOD(GenICam::gcstring, GetVersion, (), (const, override));
    MOCK_METHOD(uint64_t, GetTimestampFrequency, (), (const, override));
};

/**
 * @brief Mock of the information a network interface reports about itself.
 */
class CMockInterfaceInfo : public StApi::IStInterfaceInfo
{
public:
    MOCK_METHOD(GenICam::gcstring, GetID, (), (const, override));
    MOCK_METHOD(GenICam::gcstring, GetDisplayName, (), (const, override));
    MOCK_METHOD(GenICam::gcstring, GetTLType, (), (const, override));
};

/**
 * @brief Mock of the system, through which the SDK lists the network interfaces.
 */
class CMockSystem : public StApi::IStSystemReleasable
{
public:
    MOCK_METHOD(void, Release, (), (override));
    MOCK_METHOD(StApi::StApiCallbackHandle_t, RegisterCallback, (StApi::IStCallback*), (override));
    MOCK_METHOD(void, DeregisterCallback, (StApi::StApiCallbackHandle_t), (override));
    MOCK_METHOD(void, StartEventAcquisitionThread, (), (override));
    MOCK_METHOD(void, StopEventAcquisitionThread, (), (override));
    MOCK_METHOD(StApi::EStSystemVendor_t, GetStSystemVendor, (), (const, override));
    MOCK_METHOD(StApi::IStPort*, GetIStPort, (), (override));
    MOCK_METHOD(const StApi::IStSystemInfo*, GetIStSystemInfo, (), (const, override));
    MOCK_METHOD(bool, UpdateInterfaceList, (), (override));
    MOCK_METHOD(uint32_t, GetInterfaceCount, (), (const, override));
    MOCK_METHOD(StApi::IStInterface*, GetIStInterface, (size_t), (override));
    MOCK_METHOD(StApi::IStDeviceReleasable*, CreateFirstIStDevice, (STGENTL_NAMESPACE::DEVICE_ACCESS_FLAGS), (override));
};

/**
 * @brief Mock of the network interface that cameras are connected to.
 */
class CMockInterface : public StApi::IStInterface
{
public:
    MOCK_METHOD(StApi::StApiCallbackHandle_t, RegisterCallback, (StApi::IStCallback*), (override));
    MOCK_METHOD(void, DeregisterCallback, (StApi::StApiCallbackHandle_t), (override));
    MOCK_METHOD(void, StartEventAcquisitionThread, (), (override));
    MOCK_METHOD(void, StopEventAcquisitionThread, (), (override));
    MOCK_METHOD(StApi::IStSystem*, GetIStSystem, (), (override));
    MOCK_METHOD(StApi::IStPort*, GetIStPort, (), (override));
    MOCK_METHOD(const StApi::IStInterfaceInfo*, GetIStInterfaceInfo, (), (const, override));
    MOCK_METHOD(bool, UpdateDeviceList, (), (override));
    MOCK_METHOD(uint64_t, GetUpdateDeviceListTimeout, (), (const, override));
    MOCK_METHOD(void, SetUpdateDeviceListTimeout, (uint64_t), (override));
    MOCK_METHOD(uint32_t, GetDeviceCount, (), (const, override));
    MOCK_METHOD(const StApi::IStDeviceInfo*, GetIStDeviceInfo, (size_t), (const, override));
    MOCK_METHOD(bool, IsDeviceAvailable, (size_t, STGENTL_NAMESPACE::DEVICE_ACCESS_FLAGS), (override));
    MOCK_METHOD(StApi::IStDeviceReleasable*, CreateIStDevice, (size_t, STGENTL_NAMESPACE::DEVICE_ACCESS_FLAGS), (override));
    MOCK_METHOD(StApi::IStDeviceReleasable*, CreateIStDevice, (const GenICam::gcstring&, STGENTL_NAMESPACE::DEVICE_ACCESS_FLAGS), (override));
    MOCK_METHOD(StApi::IStDeviceReleasable*, CreateFirstIStDevice, (STGENTL_NAMESPACE::DEVICE_ACCESS_FLAGS), (override));
    MOCK_METHOD(StApi::EStInterfaceType_t, GetStInterfaceType, (), (const, override));
};

/**
 * @brief Mock of a connected camera.
 */
class CMockDevice : public StApi::IStDeviceReleasable
{
public:
    MOCK_METHOD(void, Release, (), (override));
    MOCK_METHOD(StApi::StApiCallbackHandle_t, RegisterCallback, (StApi::IStCallback*), (override));
    MOCK_METHOD(void, DeregisterCallback, (StApi::StApiCallbackHandle_t), (override));
    MOCK_METHOD(void, StartEventAcquisitionThread, (), (override));
    MOCK_METHOD(void, StopEventAcquisitionThread, (), (override));
    MOCK_METHOD(StApi::IStInterface*, GetIStInterface, (), (override));
    MOCK_METHOD(StApi::IStPort*, GetLocalIStPort, (), (override));
    MOCK_METHOD(const StApi::IStDeviceInfo*, GetIStDeviceInfo, (), (const, override));
    MOCK_METHOD(StApi::IStPort*, GetRemoteIStPort, (), (override));
    MOCK_METHOD(uint32_t, GetDataStreamCount, (), (const, override));
    MOCK_METHOD(StApi::IStDataStreamReleasable*, CreateIStDataStream, (size_t, StApi::IStAllocator*), (override));
    MOCK_METHOD(void, AcquisitionStart, (), (override));
    MOCK_METHOD(void, AcquisitionStop, (), (override));
    MOCK_METHOD(bool, IsDeviceLost, (), (override));
};

/**
 * @brief Mock of the stream that delivers a camera's images.
 */
class CMockDataStream : public StApi::IStDataStreamReleasable
{
public:
    MOCK_METHOD(void, Release, (), (override));
    MOCK_METHOD(StApi::StApiCallbackHandle_t, RegisterCallback, (StApi::IStCallback*), (override));
    MOCK_METHOD(void, DeregisterCallback, (StApi::StApiCallbackHandle_t), (override));
    MOCK_METHOD(void, StartEventAcquisitionThread, (), (override));
    MOCK_METHOD(void, StopEventAcquisitionThread, (), (override));
    MOCK_METHOD(StApi::IStDevice*, GetIStDevice, (), (override));
    MOCK_METHOD(StApi::IStPort*, GetIStPort, (), (override));
    MOCK_METHOD(const StApi::IStDataStreamInfo*, GetIStDataStreamInfo, (), (const, override));
    MOCK_METHOD(size_t, GetStreamBufferCount, (), (const, override));
    MOCK_METHOD(void, SetStreamBufferCount, (size_t), (override));
    MOCK_METHOD(StApi::IStStreamBufferReleasable*, RetrieveBuffer, (uint32_t, StApi::EStTimeoutHandling_t), (override));
    MOCK_METHOD(void, StartAcquisition, (uint64_t, STGENTL_NAMESPACE::ACQ_START_FLAGS), (override));
    MOCK_METHOD(void, StopAcquisition, (STGENTL_NAMESPACE::ACQ_STOP_FLAGS), (override));
    MOCK_METHOD(bool, IsGrabbing, (), (override));
    MOCK_METHOD(double, GetCurrentFPS, (), (const, override));
    MOCK_METHOD(double, GetCurrentBPS, (), (const, override));
};

/**
 * @brief Mock of the details about one received buffer.
 */
class CMockStreamBufferInfo : public StApi::IStStreamBufferInfo
{
public:
    MOCK_METHOD(void*, GetBaseAddress, (), (const, override));
    MOCK_METHOD(size_t, GetBufferSize, (), (const, override));
    MOCK_METHOD(void*, GetUserPtr, (), (const, override));
    MOCK_METHOD(uint64_t, GetTimestamp, (), (const, override));
    MOCK_METHOD(bool8_t, IsNewData, (), (const, override));
    MOCK_METHOD(bool8_t, IsQueued, (), (const, override));
    MOCK_METHOD(bool8_t, IsAcquiring, (), (const, override));
    MOCK_METHOD(bool8_t, IsIncomplete, (), (const, override));
    MOCK_METHOD(GenICam::gcstring, GetTLType, (), (const, override));
    MOCK_METHOD(size_t, GetSizeFilled, (), (const, override));
    MOCK_METHOD(size_t, GetWidth, (), (const, override));
    MOCK_METHOD(size_t, GetHeight, (), (const, override));
    MOCK_METHOD(size_t, GetXOffset, (), (const, override));
    MOCK_METHOD(size_t, GetYOffset, (), (const, override));
    MOCK_METHOD(size_t, GetXPadding, (), (const, override));
    MOCK_METHOD(size_t, GetYPadding, (), (const, override));
    MOCK_METHOD(uint64_t, GetFrameID, (), (const, override));
    MOCK_METHOD(bool8_t, IsImagePresent, (), (const, override));
    MOCK_METHOD(size_t, GetImageOffset, (), (const, override));
    MOCK_METHOD(size_t, GetPayloadType, (), (const, override));
    MOCK_METHOD(uint64_t, GetPixelFormat, (), (const, override));
    MOCK_METHOD(uint64_t, GetPixelFormatNameSpace, (), (const, override));
    MOCK_METHOD(size_t, GetDeliverdImageHeight, (), (const, override));
    MOCK_METHOD(size_t, GetDeliverdChunkPayloadSize, (), (const, override));
    MOCK_METHOD(uint64_t, GetChunkLayoutID, (), (const, override));
    MOCK_METHOD(GenICam::gcstring, GetFileName, (), (const, override));
    MOCK_METHOD(int32_t, GetPixelEndianness, (), (const, override));
    MOCK_METHOD(size_t, GetDataSize, (), (const, override));
    MOCK_METHOD(uint64_t, GetTimestampNS, (), (const, override));
    MOCK_METHOD(bool8_t, IsDataLargerThanBuffer, (), (const, override));
    MOCK_METHOD(bool8_t, HasChunkData, (), (const, override));
};

/**
 * @brief Mock of a received buffer, which goes back to the SDK when it is released.
 */
class CMockStreamBuffer : public StApi::IStStreamBufferReleasable
{
public:
    MOCK_METHOD(void, Release, (), (override));
    MOCK_METHOD(StApi::StApiCallbackHandle_t, RegisterCallback, (StApi::IStCallback*), (override));
    MOCK_METHOD(void, DeregisterCallback, (StApi::StApiCallbackHandle_t), (override));
    MOCK_METHOD(void, StartEventAcquisitionThread, (), (override));
    MOCK_METHOD(void, StopEventAcquisitionThread, (), (override));
    MOCK_METHOD(StApi::IStDataStream*, GetIStDataStream, (), (const, override));
    MOCK_METHOD(StApi::IStPort*, GetIStPort, (), (override));
    MOCK_METHOD(const StApi::IStStreamBufferInfo*, GetIStStreamBufferInfo, (), (const, override));
    MOCK_METHOD(StApi::IStImage*, GetIStImage, (), (override));
    MOCK_METHOD(GenApi::INodeMap*, GetChunkINodeMap, (), (override));
};

/**
 * @brief Mock of the event that announces a new buffer.
 */
class CMockNewBufferEvent : public StApi::IStCallbackParamGenTLEventNewBuffer
{
public:
    MOCK_METHOD(StApi::EStCallbackType_t, GetCallbackType, (), (const, override));
    MOCK_METHOD(StApi::IStDataStream*, GetIStDataStream, (), (const, override));
};
