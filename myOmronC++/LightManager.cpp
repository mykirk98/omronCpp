#include "LightManager.h"

LightManager::LightManager()
{
}
LightManager::~LightManager()
{
    closeAll();
}

bool LightManager::addController(const ControllerSpec& spec)
{
    std::lock_guard<std::mutex> lock(mutex_);
    // Check for a duplicate controller ID
    if (controller_map_.count(spec.id))
    {
        std::cerr << "[LightManager] Controller already exists: " << spec.id << std::endl;
        return false;
    }

    // Create the controller through the factory
    std::shared_ptr<ILightController> controller = LightFactory::instance().create(spec.model, spec.lowercaseOption);
    if (!controller)
    {
        std::cerr << "[LightManager] Unknown model: " << spec.model << std::endl;
        return false;
    }
    // Add it to the controller map and the configuration map
    controller_map_[spec.id] = controller;
    controller_spec_map_[spec.id] = spec;
    return true;
}

void LightManager::removeController(const std::string& id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    // Close the controller if it is open, then remove it from the map
    std::unordered_map<std::string, std::shared_ptr<ILightController>>::iterator it = controller_map_.find(id);
    if (it != controller_map_.end())
    {
        it->second->close();
        controller_map_.erase(it);
    }
    // Remove it from the configuration map
    controller_spec_map_.erase(id);
}

bool LightManager::open(const std::string& id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    // Fail if the controller does not exist
    std::unordered_map<std::string, std::shared_ptr<ILightController>>::iterator it = controller_map_.find(id);
    if (it == controller_map_.end())
    {
        return false;
    }
    // Fail if the configuration does not exist
    std::unordered_map<std::string, ControllerSpec>::iterator specIt = controller_spec_map_.find(id);
    if (specIt == controller_spec_map_.end())
    {
        return false;
    }
    // Open the controller's serial port
    return it->second->open(specIt->second.port, specIt->second.baud);
}

void LightManager::close(const std::string& id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    // Close the controller's serial port
    std::unordered_map<std::string, std::shared_ptr<ILightController>>::iterator it = controller_map_.find(id);
    if (it != controller_map_.end())
    {
        it->second->close();
    }
}

void LightManager::openAll()
{
    std::lock_guard<std::mutex> lock(mutex_);
    // Open the serial ports of all controllers
    for (std::unordered_map<std::string, std::shared_ptr<ILightController>>::iterator it = controller_map_.begin(); it != controller_map_.end(); ++it)
    {
        const ControllerSpec& spec = controller_spec_map_[it->first];
        it->second->open(spec.port, spec.baud);
    }
}

void LightManager::closeAll()
{
    std::lock_guard<std::mutex> lock(mutex_);
    // Close the serial ports of all controllers
    for (std::unordered_map<std::string, std::shared_ptr<ILightController>>::iterator it = controller_map_.begin(); it != controller_map_.end(); ++it)
    {
        it->second->close();
    }
}

bool LightManager::setBrightness(const std::string& id, char channel, int value)
{
    std::shared_ptr<ILightController> controller = get(id);
    // Fail if the controller does not exist
    if (!controller)
    {
        return false;
    }
    // Set the brightness
    return controller->setBrightness(channel, value);
}

bool LightManager::trigger(const std::string& id, char channel, double ms)
{
    std::shared_ptr<ILightController> controller = get(id);
    // Fail if the controller does not exist
    if (!controller)
    {
        return false;
    }
    return controller->trigger_ms(channel, ms);
}

std::shared_ptr<ILightController> LightManager::get(const std::string& id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    // Return nullptr if the controller does not exist
    std::unordered_map<std::string, std::shared_ptr<ILightController>>::iterator it = controller_map_.find(id);
    if (it == controller_map_.end())
    {
        return nullptr;
    }
    // Return the controller
    return it->second;
}

/*
#include "LightManager.h"
#include "LCP100DCAdapter.h"
#include "LCP24100SSAdapter.h"

int main()
{
    LightManager mgr;

    // Register the models (usually done during program initialization)
    LightFactory::instance().registerModel("LCP100DC",
        [](bool lowercase) { return std::make_shared<LCP100DCAdapter>(lowercase); });
    LightFactory::instance().registerModel("LCP24100SS",
        [](bool) { return std::make_shared<LCP24100SSAdapter>(); });

    // Add the controllers
    mgr.addController({ "light1", "LCP100DC", "COM5", 19200, true });
    mgr.addController({ "light2", "LCP24100SS", "COM3", 19200 });

    // Open
    mgr.openAll();

    // Control
    mgr.setBrightness("light1", '1', 80);
    mgr.trigger("light2", '1', 5.0);
    mgr.trigger("light1", '1', 20.0);

    // Close
    mgr.closeAll();
}
*/