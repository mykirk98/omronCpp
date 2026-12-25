#include "LightManager.h"

CLightManager::CLightManager()
{
}
CLightManager::~CLightManager()
{
    CloseAll();
}

bool CLightManager::AddController(const ControllerSpec& spec)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    // Check for a duplicate controller ID
    if (m_controllerMap.count(spec.sId))
    {
        std::cerr << "[LightManager] Controller already exists: " << spec.sId << std::endl;
        return false;
    }

    // Create the controller through the factory
    std::shared_ptr<ILightController> pController = CLightFactory::GetInstance().Create(spec.sModel, spec.bLowercaseOption);
    if (!pController)
    {
        std::cerr << "[LightManager] Unknown model: " << spec.sModel << std::endl;
        return false;
    }
    // Add it to the controller map and the configuration map
    m_controllerMap[spec.sId] = pController;
    m_controllerSpecMap[spec.sId] = spec;
    return true;
}

void CLightManager::RemoveController(const std::string& sId)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    // Close the controller if it is open, then remove it from the map
    std::unordered_map<std::string, std::shared_ptr<ILightController>>::iterator it = m_controllerMap.find(sId);
    if (it != m_controllerMap.end())
    {
        it->second->Close();
        m_controllerMap.erase(it);
    }
    // Remove it from the configuration map
    m_controllerSpecMap.erase(sId);
}

bool CLightManager::Open(const std::string& sId)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    // Fail if the controller does not exist
    std::unordered_map<std::string, std::shared_ptr<ILightController>>::iterator it = m_controllerMap.find(sId);
    if (it == m_controllerMap.end())
    {
        return false;
    }
    // Fail if the configuration does not exist
    std::unordered_map<std::string, ControllerSpec>::iterator specIt = m_controllerSpecMap.find(sId);
    if (specIt == m_controllerSpecMap.end())
    {
        return false;
    }
    // Open the controller's serial port
    return it->second->Open(specIt->second.sPort, specIt->second.ulBaud);
}

void CLightManager::Close(const std::string& sId)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    // Close the controller's serial port
    std::unordered_map<std::string, std::shared_ptr<ILightController>>::iterator it = m_controllerMap.find(sId);
    if (it != m_controllerMap.end())
    {
        it->second->Close();
    }
}

void CLightManager::OpenAll()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    // Open the serial ports of all controllers
    for (std::unordered_map<std::string, std::shared_ptr<ILightController>>::iterator it = m_controllerMap.begin(); it != m_controllerMap.end(); ++it)
    {
        const ControllerSpec& spec = m_controllerSpecMap[it->first];
        it->second->Open(spec.sPort, spec.ulBaud);
    }
}

void CLightManager::CloseAll()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    // Close the serial ports of all controllers
    for (std::unordered_map<std::string, std::shared_ptr<ILightController>>::iterator it = m_controllerMap.begin(); it != m_controllerMap.end(); ++it)
    {
        it->second->Close();
    }
}

bool CLightManager::SetBrightness(const std::string& sId, char cChannel, int iValue)
{
    std::shared_ptr<ILightController> pController = GetController(sId);
    // Fail if the controller does not exist
    if (!pController)
    {
        return false;
    }
    // Set the brightness
    return pController->SetBrightness(cChannel, iValue);
}

bool CLightManager::Trigger(const std::string& sId, char cChannel, double ms)
{
    std::shared_ptr<ILightController> pController = GetController(sId);
    // Fail if the controller does not exist
    if (!pController)
    {
        return false;
    }
    return pController->TriggerMs(cChannel, ms);
}

std::shared_ptr<ILightController> CLightManager::GetController(const std::string& sId)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    // Return nullptr if the controller does not exist
    std::unordered_map<std::string, std::shared_ptr<ILightController>>::iterator it = m_controllerMap.find(sId);
    if (it == m_controllerMap.end())
    {
        return nullptr;
    }
    // Return the controller
    return it->second;
}

// Example usage of CLightManager class
/*
    // Register the models (usually done during program initialization)
    CLightFactory::GetInstance().RegisterModel("LCP100DC",
        [](bool bLowercase) { return std::make_shared<CLCP100DCAdapter>(bLowercase); });
    CLightFactory::GetInstance().RegisterModel("LCP24100SS",
        [](bool) { return std::make_shared<CLCP24100SSAdapter>(); });

    CLightManager mgr;
    mgr.AddController({ "light1", "LCP100DC", "/dev/ttyUSB0", 19200, true });
    mgr.AddController({ "light2", "LCP24100SS", "/dev/ttyUSB1", 19200 });
    mgr.OpenAll();
    mgr.SetBrightness("light1", '1', 80);
    mgr.Trigger("light2", '1', 5.0);
    mgr.Trigger("light1", '1', 20.0);
    mgr.CloseAll();
*/
