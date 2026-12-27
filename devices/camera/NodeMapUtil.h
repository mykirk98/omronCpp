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
    /* @brief Save the current state of the node map to a file
    @param pDevice : Pointer to the device whose node map is to be saved
    @param sDstDir : File that the node map will be saved in
    @throws GenICam::GenericException : The settings cannot be read or the file cannot be written */
    static void Save(const CIStDevicePtr& pDevice, const std::string& sDstDir);
    /* @brief Load the node map from a file
    @param pDevice : Pointer to the device whose node map is to be loaded
    @param sSrcDir : File that the node map will be loaded from
    @throws GenICam::GenericException : The file cannot be read, or the camera rejects some of the settings */
    static void Load(const CIStDevicePtr& pDevice, const std::string& sSrcDir);
    /* @brief Set the value of a node in the node map
    @param pInodeMap : Pointer to the node map
    @param pszEnumerationName : Name of the enumeration node
    @param pszValueName : Name of the value to be set
    @throws GenICam::GenericException : The node or the value does not exist, or the node cannot be written */
    static void SetEnumeration(GenApi::INodeMap* pInodeMap, const char* pszEnumerationName, const char* pszValueName);
    /* @brief Set the trigger mode for the camera
    @param pINodeMap : Pointer to the node map
    @param pszTriggerSelector : Selector for the trigger type (e.g., FrameStart)
    @param pszTriggerMode : Mode of the trigger (e.g., On, Off)
    @param pszTriggerSource : Source of the trigger (e.g., Software, Action0, Line0)
    @throws GenICam::GenericException : One of the settings does not exist or cannot be written; the ones before it stay changed */
    static void SetTriggerMode(GenApi::CNodeMapPtr& pINodeMap, const char* pszTriggerSelector, const char* pszTriggerMode, const char* pszTriggerSource);

protected:
private:
};
