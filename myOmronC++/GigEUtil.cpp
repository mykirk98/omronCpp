#include "GigEUtil.h"

static void LogAddress(CLogger& logger, GenApi::INodeMap* pNodeMap, const std::string& sOwner, const char* pszAddressNode, const char* pszMaskNode)
{
    const GenApi::CIntegerPtr pAddress(pNodeMap->GetNode(pszAddressNode));
    logger.Log(sOwner + " IP Address : " + std::string(pAddress->ToString()));
    const GenApi::CIntegerPtr pMask(pNodeMap->GetNode(pszMaskNode));
    logger.Log(sOwner + " Subnet Mask : " + std::string(pMask->ToString()) + "\n");
}

static uint32_t ReadAddress(GenApi::INodeMap* pNodeMap, const char* pszNode)
{
    const GenApi::CIntegerPtr pAddress(pNodeMap->GetNode(pszNode));
    return static_cast<uint32_t>(pAddress->GetValue());
}

static void WriteAddress(GenApi::INodeMap* pNodeMap, const char* pszNode, uint32_t address)
{
    const GenApi::CIntegerPtr pAddress(pNodeMap->GetNode(pszNode));
    pAddress->SetValue(address);
}

static bool IsReachable(uint32_t deviceAddress, uint32_t hostAddress, uint32_t subnetMask)
{
    return (deviceAddress & subnetMask) == (hostAddress & subnetMask) && deviceAddress != hostAddress;
}

void CGigEUtil::UpdateDeviceIPAddress(IStInterface* pInterface, uint32_t deviceIndex, std::string& sUserDefinedName, std::shared_ptr<CLogger> pLogger)
{
    const GenApi::CNodeMapPtr pINodeMap(pInterface->GetIStPort()->GetINodeMap());
    const std::string sSerialNumber = pInterface->GetIStDeviceInfo(deviceIndex)->GetSerialNumber().c_str();
    LogAddress(*pLogger, pINodeMap, "Interface", GEV_INTERFACE_SUBNET_IP_ADDRESS, GEV_INTERFACE_SUBNET_MASK);

    // The device nodes show the camera that is selected here.
    const GenApi::CIntegerPtr pDeviceSelector(pINodeMap->GetNode(DEVICE_SELECTOR));
    pDeviceSelector->SetValue(deviceIndex);
    LogAddress(*pLogger, pINodeMap, "Old Device", GEV_DEVICE_IP_ADDRESS, GEV_DEVICE_SUBNET_MASK);

    std::string sAssignedAddress;
    if (const auto it = CAMERA_MAP.find(sSerialNumber); it != CAMERA_MAP.end())
    {
        sAssignedAddress = it->second.first;
        sUserDefinedName = it->second.second;
    }
    else
    {
        pLogger->Log("Unknown serial number : " + sSerialNumber);
    }

    const uint32_t newAddress = ntohl(inet_addr(sAssignedAddress.c_str()));
    const uint32_t subnetMask = ReadAddress(pINodeMap, GEV_INTERFACE_SUBNET_MASK);
    if (!IsReachable(newAddress, ReadAddress(pINodeMap, GEV_INTERFACE_SUBNET_IP_ADDRESS), subnetMask))
    {
        pLogger->Log("New IP address is not valid for camera : " + sUserDefinedName);
        return;
    }

    WriteAddress(pINodeMap, GEV_DEVICE_FORCE_IP_ADDRESS, newAddress);
    WriteAddress(pINodeMap, GEV_DEVICE_FORCE_SUBNET_MASK, subnetMask);
    LogAddress(*pLogger, pINodeMap, "New Device", GEV_DEVICE_FORCE_IP_ADDRESS, GEV_DEVICE_FORCE_SUBNET_MASK);
    // The camera takes the new address over only when this command runs.
    const GenApi::CCommandPtr pForceIP(pINodeMap->GetNode(GEV_DEVICE_FORCE_IP));
    pForceIP->Execute();
}

void CGigEUtil::UpdateHeartbeatTimeout(GenApi::INodeMap* pINodeMap, GenICam::gcstring heartBeatTimeOut)
{
    std::string sUnit;

    GenApi::CValuePtr pDeviceLinkHeartbeatTimeout(pINodeMap->GetNode(DEVICE_LINK_HEARTBEAT_TIMEOUT));
    std::cout.precision(12);

    if (pDeviceLinkHeartbeatTimeout.IsValid())
    {
        sUnit = "[us]";
    }
    else
    {
        pDeviceLinkHeartbeatTimeout = pINodeMap->GetNode(GEV_HEARTBEAT_TIMEOUT);
        if (pDeviceLinkHeartbeatTimeout.IsValid())
        {
            sUnit = "[ms]";
        }
        else
        {
            std::cout << "Unable to get the current heartbeat value" << std::endl;
        }
    }

    // Waiting to enter a new HeartbeatTimeout setting.
    // The heartbeat interval is fixed at device open, so a smaller timeout may expire.
    // Set STGENTL_GIGE_HEARTBEAT before opening the device, or re-open it after the change.

    std::cout << "Current Heartbeat Timeout" << sUnit << "=" << pDeviceLinkHeartbeatTimeout->ToString() << std::endl;

    // Update the camera HeartbeatTimeout settings.
    pDeviceLinkHeartbeatTimeout->FromString(heartBeatTimeOut);
    std::cout << "New Heartbeat Timeout" << sUnit << "=" << pDeviceLinkHeartbeatTimeout->ToString() << std::endl;
}

IStDeviceReleasable* CGigEUtil::CreateIStDeviceByIPAddress(IStInterface* pIStInterface, const int64_t deviceIPAddress)
{
    pIStInterface->UpdateDeviceList();

    GenApi::CNodeMapPtr pINodeMap(pIStInterface->GetIStPort()->GetINodeMap());

    GenApi::CIntegerPtr pIIntegerDeviceSelector(pINodeMap->GetNode("DeviceSelector"));
    const int64_t maxIndex = pIIntegerDeviceSelector->GetMax();

    GenApi::CIntegerPtr pIntegerGevDeviceIPAddress(pINodeMap->GetNode("GevDeviceIPAddress"));
    for (int64_t i = 0; i <= maxIndex; ++i)
    {
        pIIntegerDeviceSelector->SetValue(i);
        if (GenApi::IsAvailable(pIntegerGevDeviceIPAddress))
        {
            if (pIntegerGevDeviceIPAddress->GetValue() == deviceIPAddress)
            {
                IStDeviceReleasable* pIStDeviceRelesable(pIStInterface->CreateIStDevice(static_cast<size_t>(i)));
                return (pIStDeviceRelesable);
            }
        }
    }
    return (NULL);
}