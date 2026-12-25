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
        std::string id;               // Controller identifier
        std::string model;            // Model name (the name registered in CLightFactory)
        std::string port;             // Serial port name (e.g. "COM3", "/dev/ttyUSB0")
        unsigned long baud = 19200;   // Baud rate (default: 19200)
        bool lowercaseOption = false; // Model option (e.g. the lowercase option of LCP100DC)
    };

public:
    /* @brief Constructor */
    explicit CLightManager();
    /* @brief Destructor */
    ~CLightManager();

    /* @brief Add a controller
    @param spec Controller specification struct */
    bool AddController(const ControllerSpec& spec);
    /* @brief Remove a controller
    @param id Controller identifier */
    void RemoveController(const std::string& id);

    /* @brief Open a controller
    @param id Controller identifier */
    bool Open(const std::string& id);

    /* @brief Close a controller
    @param id Controller identifier */
    void Close(const std::string& id);
    /* @brief Open all controllers */
    void OpenAll();
    /* @brief Close all controllers */
    void CloseAll();

    /* @brief Set the brightness
    @param id Controller identifier
    @param channel Channel
    @param value Brightness value */
    bool SetBrightness(const std::string& id, char channel, int value);
    /* @brief Trigger the light
    @param id Controller identifier
    @param channel Channel
    @param ms Wait time in milliseconds */
    bool Trigger(const std::string& id, char channel, double ms);

private:
    /* @brief Look up a controller
    @param id Controller identifier */
    std::shared_ptr<ILightController> GetController(const std::string& id);

private:
    /* @brief Controller map (identifier -> controller) */
    std::unordered_map<std::string, std::shared_ptr<ILightController>> m_controllerMap;
    /* @brief Controller configuration map (identifier -> specification) */
    std::unordered_map<std::string, ControllerSpec> m_controllerSpecMap;
    /* @brief Mutex that guards concurrent access */
    std::mutex m_mutex;
};
