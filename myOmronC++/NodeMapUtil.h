#pragma once
#include "config.h"

#include <StApi_TL.h>
#ifdef ENABLED_ST_GUI
#include <StApi_GUI.h>
#endif // ENABLED_ST_GUI

using namespace StApi;
using namespace GenApi;

class CNodeMapUtil
{
public:
    /* @brief Display all nodes in the node map
    @param pINode : Pointer to the node map */
    static void DisplayNodes(GenApi::CNodePtr pINode);
    /* @brief Save the current state of the node map to a directory
    @param pDevice : Pointer to the device whose node map is to be saved
    @param sDstDir : Directory where the node map will be saved */
    static void Save(const CIStDevicePtr& pDevice, const std::string& sDstDir);
    /* @brief Load the node map from a directory
    @param pDevice : Pointer to the device whose node map is to be loaded
    @param sSrcDir : Directory from which the node map will be loaded */
    static void Load(const CIStDevicePtr& pDevice, const std::string& sSrcDir);
    /* @brief Set the value of a node in the node map
    @param pInodeMap : Pointer to the node map
    @param pszEnumerationName : Name of the enumeration node
    @param pszValueName : Name of the value to be set */
    static void SetEnumeration(GenApi::INodeMap* pInodeMap, const char* pszEnumerationName, const char* pszValueName);
    /* @brief Set the trigger mode for the camera
    @param pINodeMap : Pointer to the node map
    @param pszTriggerSelector : Selector for the trigger type (e.g., FrameStart)
    @param pszTriggerMode : Mode of the trigger (e.g., On, Off)
    @param pszTriggerSource : Source of the trigger (e.g., Software, Action0, Line0) */
    static void SetTriggerMode(GenApi::CNodeMapPtr& pINodeMap, const char* pszTriggerSelector, const char* pszTriggerMode, const char* pszTriggerSource);

protected:
private:
};
