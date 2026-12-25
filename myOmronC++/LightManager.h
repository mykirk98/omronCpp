#pragma once

#include "ILightController.h"
#include "LightFactory.h"
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

/* @brief Management class for light controllers */
class CLightManager
{
public:
    /* @brief Controller specification struct */
    struct ControllerSpec
    {
        std::string sId;               // Controller identifier
        std::string sModel;            // Model name (the name registered in CLightFactory)
        std::string sPort;             // Serial port name (e.g. "COM3", "/dev/ttyUSB0")
        unsigned long ulBaud = 19200;  // Baud rate (default: 19200)
        bool bLowercaseOption = false; // Model option (e.g. the lowercase option of LCP100DC)
    };

public:
    /* @brief Constructor */
    explicit CLightManager();
    /* @brief Destructor */
    ~CLightManager();

    CLightManager(const CLightManager&) = delete;
    CLightManager& operator=(const CLightManager&) = delete;
    CLightManager(CLightManager&&) = delete;
    CLightManager& operator=(CLightManager&&) = delete;

    /* @brief Add a controller
    @param spec Controller specification struct */
    bool AddController(const ControllerSpec& spec);
    /* @brief Remove a controller
    @param sId Controller identifier */
    void RemoveController(const std::string& sId);

    /* @brief Open a controller
    @param sId Controller identifier */
    bool Open(const std::string& sId);

    /* @brief Close a controller
    @param sId Controller identifier */
    void Close(const std::string& sId);
    /* @brief Open all controllers */
    void OpenAll();
    /* @brief Close all controllers */
    void CloseAll();

    /* @brief Set the brightness
    @param sId Controller identifier
    @param cChannel Channel
    @param iValue Brightness value */
    bool SetBrightness(const std::string& sId, char cChannel, int iValue);
    /* @brief Trigger the light
    @param sId Controller identifier
    @param cChannel Channel
    @param ms Wait time in milliseconds */
    bool Trigger(const std::string& sId, char cChannel, double ms);

private:
    /* @brief Look up a controller
    @param sId Controller identifier */
    std::shared_ptr<ILightController> GetController(const std::string& sId);

private:
    /* @brief Controller map (identifier -> controller) */
    std::unordered_map<std::string, std::shared_ptr<ILightController>> m_controllerMap;
    /* @brief Controller configuration map (identifier -> specification) */
    std::unordered_map<std::string, ControllerSpec> m_controllerSpecMap;
    /* @brief Mutex that guards concurrent access */
    std::mutex m_mutex;
};
