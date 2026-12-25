#include "GigEUtil.h"

void CGigEUtil::UpdateDeviceIPAddress(IStInterface* pInterface, uint32_t deviceIndex, std::string& sUserDefinedName, std::shared_ptr<CLogger> pLogger)
{
    GenApi::CNodeMapPtr pINodeMap(pInterface->GetIStPort()->GetINodeMap());
    std::string sSerialNumber = pInterface->GetIStDeviceInfo(deviceIndex)->GetSerialNumber().c_str();

    // Display the IP address of the host side.
    GenApi::CIntegerPtr pGevInterfaceSubnetIPAddress(pINodeMap->GetNode(GEV_INTERFACE_SUBNET_IP_ADDRESS));
    pLogger->Log("Interface IP Address : " + std::string(pGevInterfaceSubnetIPAddress->ToString()));

    // Display the subnet mask of the host side.
    GenApi::CIntegerPtr pGevInterfaceSubnetMask(pINodeMap->GetNode(GEV_INTERFACE_SUBNET_MASK));
    pLogger->Log("Interface Subnet Mask : " + std::string(pGevInterfaceSubnetMask->ToString()) + "\n");

    // Select the first camera.
    GenApi::CIntegerPtr pDeviceSelector(pINodeMap->GetNode(DEVICE_SELECTOR));
    pDeviceSelector->SetValue(deviceIndex);

    // Display the current IP address of the camera.
    GenApi::CIntegerPtr pGevDeviceIPAddress(pINodeMap->GetNode(GEV_DEVICE_IP_ADDRESS));
    pLogger->Log("Old Device IP Address : " + std::string(pGevDeviceIPAddress->ToString()));

    // Display the current subnet mask of the camera.
    GenApi::CIntegerPtr pGevDeviceSubnetMask(pINodeMap->GetNode(GEV_DEVICE_SUBNET_MASK));
    pLogger->Log("Old Device Subnet Mask : " + std::string(pGevDeviceSubnetMask->ToString()) + "\n");

    std::string sInput;

    std::unordered_map<std::string, std::pair<std::string, std::string>>::const_iterator it = CAMERA_MAP.find(sSerialNumber.c_str());
    if (it != CAMERA_MAP.end())
    {
        sInput = it->second.first;
        sUserDefinedName = it->second.second;
    }
    else
    {
        pLogger->Log("Unknown serial number : " + std::string(sSerialNumber));
    }

    // Convert the new IP address string to a 32-bit number.
#ifdef _WIN32
    uint32_t newDeviceIPAddress;
    if (!inet_pton(AF_INET, sInput.c_str(), &newDeviceIPAddress))
    {
        newDeviceIPAddress = 0;
    }
    else
    {
        newDeviceIPAddress = ntohl(newDeviceIPAddress);
    }
#else
    // On POSIX systems (Linux and others), use inet_addr() + ntohl()
    uint32_t newDeviceIPAddress = ntohl(inet_addr(sInput.c_str()));
#endif

    // Get the subnet mask of the host side.
    const uint32_t subnetMask = static_cast<uint32_t>(pGevInterfaceSubnetMask->GetValue());

    // Get the IP address of the host side.
    const uint32_t interfaceIPAddress = static_cast<uint32_t>(pGevInterfaceSubnetIPAddress->GetValue());

    // The camera must be on the host's subnet and must not share the host's IP address.
    if (((interfaceIPAddress & subnetMask) == (newDeviceIPAddress & subnetMask)) && (interfaceIPAddress != newDeviceIPAddress))
    {
        // Set the camera's new IP address; the camera is not updated yet.
        GenApi::CIntegerPtr pGevDeviceForceIPAddress(pINodeMap->GetNode(GEV_DEVICE_FORCE_IP_ADDRESS));
        pGevDeviceForceIPAddress->SetValue(newDeviceIPAddress);
        pLogger->Log("New Device IP Address : " + std::string(pGevDeviceForceIPAddress->ToString()));

        // Set the camera's new subnet mask; the camera is not updated yet.
        GenApi::CIntegerPtr pGevDeviceForceSubnetMask(pINodeMap->GetNode(GEV_DEVICE_FORCE_SUBNET_MASK));
        pGevDeviceForceSubnetMask->SetValue(subnetMask);
        pLogger->Log("New Device Subnet Mask : " + std::string(pGevDeviceForceSubnetMask->ToString()) + "\n");

        // Update the camera settings.
        GenApi::CCommandPtr pGevDeviceForceIP(pINodeMap->GetNode(GEV_DEVICE_FORCE_IP));
        pGevDeviceForceIP->Execute();
    }
    else
    {
        pLogger->Log("New IP address is not valid for camera : " + sUserDefinedName);
    }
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