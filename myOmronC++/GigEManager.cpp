#include "GigEManager.h"

CGigEManager::CGigEManager(std::string rootDir)
    : m_strRootDir(rootDir),
      m_running(false)
{
    m_logger = std::make_shared<CLogger>();
    m_pFrameQueue = std::make_shared<CThreadSafeQueue<FrameData>>();
    m_pCVMatQueue = std::make_shared<CThreadSafeQueue<cv::Mat>>();
    m_pImageSaverThreadPool = std::make_shared<CImageSaverThreadPool>(5, m_strRootDir, m_pFrameQueue, m_logger);
}

CGigEManager::~CGigEManager()
{
    StopAll();
}

bool CGigEManager::Initialize()
{
    try
    {
        m_logger->Start();
        m_pImageSaverThreadPool->Start();

        m_pSystem = CreateIStSystem(StSystemVendor_Default, StInterfaceType_GigEVision);
        for (uint32_t ifaceIdx = 0; ifaceIdx < m_pSystem->GetInterfaceCount(); ++ifaceIdx)
        {
            IStInterface* pInterface = m_pSystem->GetIStInterface(ifaceIdx);
            m_logger->Log("Interface " + std::to_string(ifaceIdx) + "(" + std::string(pInterface->GetIStInterfaceInfo()->GetDisplayName()) + ")" + " initialized, " + std::to_string(pInterface->GetDeviceCount()) + " devices detected.");
            m_logger->Log("---------------------------------------------------------------------------------------");
            for (uint32_t deviceIdx = 0; deviceIdx < pInterface->GetDeviceCount(); ++deviceIdx)
            {
                std::shared_ptr<CGigECamera> camera = std::make_shared<CGigECamera>(m_strRootDir, m_logger);
                if (camera->Initialize(pInterface, deviceIdx))
                {
                    const std::string& cameraName = camera->GetUserDefinedName(); // TODO: check how cameraName is determined at this point
                    camera->SetFrameQueue(m_pFrameQueue);
                    // TODO: set up the OpenCV Mat queue
                    camera->SetCVMatQueue(m_pCVMatQueue);
                    m_cameras.push_back(camera);
                    m_cameraMap[cameraName] = camera;
                }
                else
                {
                    m_logger->Log("[GigEManager] Failed to initialize camera " + std::to_string(deviceIdx));
                }
                m_logger->Log("---------------------------------------------------------------------------------------");
            }
        }
        m_logger->Log("[GigEManager] Total " + std::to_string(m_cameras.size()) + " cameras initialized.");
        return !m_cameras.empty();
    }
    catch (const GenICam::GenericException& e)
    {
        m_logger->Log("[GigEManager] Initialization error: " + std::string(e.GetDescription()));
        return false;
    }
}

void CGigEManager::StartAll()
{
    m_running = true;
    for (std::shared_ptr<CGigECamera>& camera : m_cameras)
    {
        try
        {
            camera->StartAcquisition();
            m_threads.emplace_back(&CGigEManager::CameraLoop, this, camera);
        }
        catch (const std::exception& e)
        {
            m_logger->Log("[GigEManager] Worker failed to start: " + std::string(e.what()));
        }
    }
    m_logger->Log("[GigEManager] All cameras started successfully.");
}

void CGigEManager::StopAll()
{
    m_running = false;
    for (std::thread& thread : m_threads)
    {
        if (thread.joinable())
        {
            thread.join();
        }
    }
    for (std::shared_ptr<CGigECamera>& camera : m_cameras)
    {
        camera->StopAcquisition();
    }
    m_pImageSaverThreadPool->Stop();
    m_logger->Log("[GigEManager] All cameras stopped successfully.");
    m_logger->Stop();
    m_threads.clear();
}

void CGigEManager::TriggerSingle(int index)
{
    if (index >= 0 && index < static_cast<int>(m_cameras.size()))
    {
        m_cameras[index]->ExecuteTrigger();
    }
    else
    {
        m_logger->Log("[GigEManager] Invalid worker index: " + std::to_string(index));
    }
}

void CGigEManager::TriggerSingle(const std::string& cameraName)
{
    std::map<std::string, std::shared_ptr<CGigECamera>>::iterator it = m_cameraMap.find(cameraName);
    if (it != m_cameraMap.end())
    {
        it->second->ExecuteTrigger();
    }
    else
    {
        m_logger->Log("[GigEManager] Camera not found: " + cameraName);
    }
}

void CGigEManager::CameraLoop(std::shared_ptr<CGigECamera> camera)
{
    while (m_running)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        // Here you can add any additional logic for the camera loop if needed;
        // e.g., checking camera status, temperature, heartbeat, etc.
    }
}

// Example usage: main.cpp
