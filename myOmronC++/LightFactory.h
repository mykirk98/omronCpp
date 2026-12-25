#pragma once

#include "ILightController.h"
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

/* @brief Factory class for light controllers */
class CLightFactory
{
public:
    /* @brief Function object that remembers how to create a given model
    @param bLowercaseOption Option for models such as LCP100DC (most models can ignore it) */
    using Creator = std::function<std::shared_ptr<ILightController>(bool /*bLowercaseOption*/)>;

    /* @brief Return the singleton instance */
    static CLightFactory& GetInstance();

    /* @brief Register a model
    @param sName Model key to register (e.g. "LCP100DC", "LCP24100SS", ...)
    @param creator Adapter creator */
    bool RegisterModel(const std::string& sName, Creator creator);
    /* @brief Unregister a model
    @param sName Registered model key */
    bool UnregisterModel(const std::string& sName);

    /* @brief Create an adapter
    @param sName Registered model key
    @param bLowercaseOption Option for models such as LCP100DC (most models can ignore it) */
    std::shared_ptr<ILightController> Create(const std::string& sName, bool bLowercaseOption = false) const;

    /* @brief Return the list of registered model keys */
    std::vector<std::string> GetRegisteredModels() const;

private:
    /* @brief Singleton constructor */
    CLightFactory() = default;
    /* @brief Singleton destructor */
    ~CLightFactory() = default;

    CLightFactory(const CLightFactory&) = delete;
    CLightFactory& operator=(const CLightFactory&) = delete;
    CLightFactory(CLightFactory&&) = delete;
    CLightFactory& operator=(CLightFactory&&) = delete;

private:
    /* @brief Mutex that guards concurrent access */
    mutable std::mutex m_mutex;
    /* @brief Map of model creators */
    std::unordered_map<std::string, Creator> m_creatorsMap;
};
