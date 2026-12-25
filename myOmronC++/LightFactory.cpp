#include "LightFactory.h"
// #include <algorithm>

LightFactory& LightFactory::instance()
{
    static LightFactory singleton_instance; // Meyers Singleton, thread-safe in C++11+
    return singleton_instance;
}

bool LightFactory::registerModel(const std::string& name, Creator creator)
{
    std::lock_guard<std::mutex> lock(mutex_);
    // Look for a model that is already registered
    std::unordered_map<std::string, Creator>::iterator it = creators_map_.find(name);

    // Return false if the model is already registered
    if (it != creators_map_.end())
    {
        return false;
    }

    // Register the model, transferring its ownership
    creators_map_[name] = std::move(creator);
    return true;
}

bool LightFactory::unregisterModel(const std::string& name)
{
    std::lock_guard<std::mutex> lock(mutex_);
    // Find the registered model
    std::unordered_map<std::string, Creator>::iterator it = creators_map_.find(name);

    // Return false if the model is not registered
    if (it == creators_map_.end())
    {
        return false;
    }
    // Remove the model
    creators_map_.erase(it);
    return true;
}

std::shared_ptr<ILightController> LightFactory::create(const std::string& name, bool lowercaseOption) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    // Find the registered model
    std::unordered_map<std::string, Creator>::const_iterator it = creators_map_.find(name);

    // Return nullptr if the model is not registered
    if (it == creators_map_.end())
    {
        return nullptr; // model is not registered
    }
    // Call the model's creator
    return it->second(lowercaseOption);
}

std::vector<std::string> LightFactory::registeredModels() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> models;

    // Reserve the size in advance
    models.reserve(creators_map_.size());
    // Copy the list of keys
    for (std::unordered_map<std::string, Creator>::const_iterator it = creators_map_.begin(); it != creators_map_.end(); ++it)
    {
        models.push_back(it->first);
    }

    return models;
}
