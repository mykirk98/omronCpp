#pragma once

#include "ILightController.h"
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

/* @brief Factory class for light controllers */
class LightFactory
{
public:
    /* @brief Function object that remembers how to create a given model
    @param lowercaseOption Option for models such as LCP100DC (most models can ignore it) */
    using Creator = std::function<std::shared_ptr<ILightController>(bool /*lowercaseOption*/)>;

    /* @brief Return the singleton instance */
    static LightFactory& instance();

    /* @brief Register a model
    @param name Model key to register (e.g. "LCP100DC", "LCP24100SS", ...)
    @param creator Adapter creator */
    bool registerModel(const std::string& name, Creator creator);
    /* @brief Unregister a model
    @param name Registered model key */
    bool unregisterModel(const std::string& name);

    /* @brief Create an adapter
    @param name Registered model key
    @param lowercaseOption Option for models such as LCP100DC (most models can ignore it) */
    std::shared_ptr<ILightController> create(const std::string& name, bool lowercaseOption = false) const;

    /* @brief Return the list of registered model keys */
    std::vector<std::string> registeredModels() const;

private:
    /* @brief Singleton constructor */
    LightFactory() = default;
    /* @brief Singleton destructor */
    ~LightFactory() = default;

    /* @brief Deleted copy constructor */
    LightFactory(const LightFactory&) = delete;
    /* @brief Deleted copy assignment operator */
    LightFactory& operator=(const LightFactory&) = delete;

private:
    /* @brief Mutex that guards concurrent access */
    mutable std::mutex mutex_;
    /* @brief Map of model creators */
    std::unordered_map<std::string, Creator> creators_map_;
};

//// Optional: static registration helper (easy registration through a global or static object)
// class LightFactoryRegistrar
//{
// public:
//     LightFactoryRegistrar(const std::string& name, LightFactory::Creator creator)
//     {
//         LightFactory::instance().registerModel(name, std::move(creator));
//     }
// };
