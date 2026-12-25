#pragma once

#include "ILightController.h"
#include "LightFactory.h"
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

/* @brief Management class for light controllers */
class LightManager
{
public:
    /* @brief Controller specification struct */
    struct ControllerSpec
    {
        std::string id;               // Controller identifier
        std::string model;            // Model name (the name registered in LightFactory)
        std::string port;             // Serial port name (e.g. "COM3", "/dev/ttyUSB0")
        unsigned long baud = 19200;   // Baud rate (default: 19200)
        bool lowercaseOption = false; // Model option (e.g. the lowercase option of LCP100DC)
    };

public:
    /* @brief Constructor */
    explicit LightManager();
    /* @brief Destructor */
    ~LightManager();

    /* @brief Add a controller
    @param spec Controller specification struct */
    bool addController(const ControllerSpec& spec);
    /* @brief Remove a controller
    @param id Controller identifier */
    void removeController(const std::string& id);

    /* @brief Open a controller
    @param id Controller identifier */
    bool open(const std::string& id);

    /* @brief Close a controller
    @param id Controller identifier */
    void close(const std::string& id);
    /* @brief Open all controllers */
    void openAll();
    /* @brief Close all controllers */
    void closeAll();

    /* @brief Set the brightness
    @param id Controller identifier
    @param channel Channel
    @param value Brightness value */
    bool setBrightness(const std::string& id, char channel, int value);
    /* @brief Trigger the light
    @param id Controller identifier
    @param channel Channel
    @param ms Wait time in milliseconds */
    bool trigger(const std::string& id, char channel, double ms);

private:
    /* @brief Look up a controller
    @param id Controller identifier */
    std::shared_ptr<ILightController> get(const std::string& id);

private:
    /* @brief Controller map (identifier -> controller) */
    std::unordered_map<std::string, std::shared_ptr<ILightController>> controller_map_;
    /* @brief Controller configuration map (identifier -> specification) */
    std::unordered_map<std::string, ControllerSpec> controller_spec_map_;
    /* @brief Mutex that guards concurrent access */
    std::mutex mutex_;
};
