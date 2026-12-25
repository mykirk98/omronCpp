#include "LightFactory.h"

CLightFactory& CLightFactory::GetInstance()
{
    static CLightFactory singletonInstance; // Meyers Singleton, thread-safe in C++11+
    return singletonInstance;
}

bool CLightFactory::RegisterModel(const std::string& sName, Creator creator)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    // Look for a model that is already registered
    std::unordered_map<std::string, Creator>::iterator it = m_creatorsMap.find(sName);

    // Return false if the model is already registered
    if (it != m_creatorsMap.end())
    {
        return false;
    }

    // Register the model, transferring its ownership
    m_creatorsMap[sName] = std::move(creator);
    return true;
}

bool CLightFactory::UnregisterModel(const std::string& sName)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    // Find the registered model
    std::unordered_map<std::string, Creator>::iterator it = m_creatorsMap.find(sName);

    // Return false if the model is not registered
    if (it == m_creatorsMap.end())
    {
        return false;
    }
    // Remove the model
    m_creatorsMap.erase(it);
    return true;
}

std::shared_ptr<ILightController> CLightFactory::Create(const std::string& sName, bool bLowercaseOption) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    // Find the registered model
    std::unordered_map<std::string, Creator>::const_iterator it = m_creatorsMap.find(sName);

    // Return nullptr if the model is not registered
    if (it == m_creatorsMap.end())
    {
        return nullptr; // model is not registered
    }
    // Call the model's creator
    return it->second(bLowercaseOption);
}

std::vector<std::string> CLightFactory::GetRegisteredModels() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<std::string> models;

    // Reserve the size in advance
    models.reserve(m_creatorsMap.size());
    // Copy the list of keys
    for (std::unordered_map<std::string, Creator>::const_iterator it = m_creatorsMap.begin(); it != m_creatorsMap.end(); ++it)
    {
        models.push_back(it->first);
    }

    return models;
}
