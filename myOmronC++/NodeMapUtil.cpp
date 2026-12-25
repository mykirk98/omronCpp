#include "NodeMapUtil.h"

void CNodeMapUtil::DisplayNodes(CNodePtr pINode)
{
    try
    {
        if (IsImplemented(pINode))
        {
            // Display the name and interface type.
            std::cout << GetInterfaceName(pINode) << " : " << pINode->GetName() << std::endl;
            // Get the interface type.
            EInterfaceType interfaceType = pINode->GetPrincipalInterfaceType();
            if (interfaceType == intfICategory)
            {
                // For a Category node, display every feature that belongs to it.
                CCategoryPtr pCategory(pINode);
                FeatureList_t features;
                pCategory->GetFeatures(features);
                for (FeatureList_t::iterator itr = features.begin(); itr != features.end(); ++itr)
                {
                    DisplayNodes(*itr);
                }
            }
            else if (interfaceType == intfIEnumeration)
            {
                // In the case of Enumeration type, display all of the entries.
                CEnumerationPtr pEnumeration(pINode);
                NodeList_t nodeList;
                pEnumeration->GetEntries(nodeList);
                for (NodeList_t::iterator itr = nodeList.begin(); itr != nodeList.end(); ++itr)
                {
                    DisplayNodes(*itr);
                }
            }
        }
    }
    catch (const GenICam::GenericException& e)
    {
        std::cerr << "Displaying node failed: " << e.GetDescription() << std::endl;
    }
}

void CNodeMapUtil::Save(const CIStDevicePtr& pDevice, const std::string& sDstDir)
{
    try
    {
        GenICam::gcstring filePath = GenICam::gcstring(sDstDir.c_str());
        // Use INodeMap object to access current settings of the camera.
        CNodeMapPtr pNodeMap(pDevice->GetRemoteIStPort()->GetINodeMap());
        // Create a FeatureBag object for acquiring/saving camera settings.
        CIStFeatureBagPtr pFeatureBag(CreateIStFeatureBag());
        // Acquire and save all current settings from INodeMap object to FeatureBag.
        pFeatureBag->StoreNodeMapToBag(pNodeMap);

        // Display all settings.
        std::wcout << std::endl
                   << L"Saving " << filePath.c_str() << L"... ";
        pFeatureBag->SaveToFile(filePath);
        std::cout << "done" << std::endl;
    }
    catch (const GenICam::GenericException& e)
    {
        std::cerr << "Saving configuration failed: " << e.GetDescription() << std::endl;
    }
}

void CNodeMapUtil::Load(const CIStDevicePtr& pDevice, const std::string& sSrcDir)
{
    try
    {
        GenICam::gcstring filePath = GenICam::gcstring(sSrcDir.c_str());
        // Use INodeMap object to access current settings of the camera.
        CNodeMapPtr pNodeMap(pDevice->GetRemoteIStPort()->GetINodeMap());
        // Create a FeatureBag object for loading settings from file.
        CIStFeatureBagPtr pFeatureBag(CreateIStFeatureBag());
        // Load the settings from file to the FeatureBag.
        pFeatureBag->StoreFileToBag(filePath);

        // Load the settings from the FeatureBag to the camera
        std::wcout << std::endl
                   << L"Loading " << filePath.c_str() << L"... ";
        pFeatureBag->Load(pNodeMap);
        std::cout << "done" << std::endl;
    }
    catch (const GenICam::GenericException& e)
    {
        std::cerr << "Loading configuration failed: " << e.GetDescription() << std::endl;
    }
}

void CNodeMapUtil::SetEnumeration(GenApi::INodeMap* pInodeMap, const char* pszEnumerationName, const char* pszValueName)
{
    try
    {
        // Get the IEnumeration interface pointer for the specified enumeration name.
        GenApi::CEnumerationPtr pIEnumeration(pInodeMap->GetNode(pszEnumerationName));

        // Get the IEnumEntry interface pointer for the specified value name.
        GenApi::CEnumEntryPtr pIEnumEntry(pIEnumeration->GetEntryByName(pszValueName));

        // Get the integer value of that entry through IEnumEntry.
        // Update the settings using the IEnumeration interface pointer.
        pIEnumeration->SetIntValue(pIEnumEntry->GetValue());
    }
    catch (const GenICam::GenericException& e)
    {
        std::cerr << "[GigECamera] Setting enumeration failed: " << e.GetDescription() << std::endl;
    }
}

void CNodeMapUtil::SetTriggerMode(GenApi::CNodeMapPtr& pINodeMap, const char* pszTriggerSelector, const char* pszTriggerMode, const char* pszTriggerSource)
{
    try
    {
        // Set the TriggerSelector to FrameStart.
        SetEnumeration(pINodeMap, TRIGGER_SELECTOR, pszTriggerSelector);
        // Set the TriggerMode to On.
        SetEnumeration(pINodeMap, TRIGGER_MODE, pszTriggerMode);
        // Set the TriggerSource to Software.
        SetEnumeration(pINodeMap, TRIGGER_SOURCE, pszTriggerSource);
    }
    catch (const GenICam::GenericException& e)
    {
        std::cerr << "[GigECamera] Setting trigger mode failed: " << e.GetDescription() << std::endl;
    }
}