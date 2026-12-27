#include "GigEManager.h"

CGigEManager::CGigEManager(std::string sRootDir)
    : m_sRootDir(sRootDir),
      m_running(false)
{
    m_pLogger = std::make_shared<CLogger>();
    m_pFrameQueue = std::make_shared<CThreadSafeQueue<FrameData>>();
    m_pImageSaverThreadPool = std::make_shared<CImageSaverThreadPool>(5, m_sRootDir, m_pFrameQueue, m_pLogger);
}

CGigEManager::~CGigEManager()
{
    StopAll();
}

bool CGigEManager::Initialize()
{
    try
    {
        DisconnectAll();
        m_pLogger->Start();

        m_pSystem = CreateIStSystem(StSystemVendor_Default, StInterfaceType_GigEVision);
        for (uint32_t ifaceIdx = 0; ifaceIdx < m_pSystem->GetInterfaceCount(); ++ifaceIdx)
        {
            IStInterface* pInterface = m_pSystem->GetIStInterface(ifaceIdx);
            m_pLogger->Log("Interface " + std::to_string(ifaceIdx) + "(" + std::string(pInterface->GetIStInterfaceInfo()->GetDisplayName()) + ")" + " initialized, " + std::to_string(pInterface->GetDeviceCount()) + " devices detected.");
            m_pLogger->Log("---------------------------------------------------------------------------------------");
            for (uint32_t deviceIdx = 0; deviceIdx < pInterface->GetDeviceCount(); ++deviceIdx)
            {
                std::shared_ptr<CGigECamera> pCamera = std::make_shared<CGigECamera>(m_sRootDir, m_pLogger);
                if (pCamera->Initialize(pInterface, deviceIdx))
                {
                    const std::string& sCameraName = pCamera->GetUserDefinedName(); // TODO: check how sCameraName is determined at this point
                    pCamera->SetFrameQueue(m_pFrameQueue);
                    m_cameras.push_back(pCamera);
                    m_cameraMap[sCameraName] = pCamera;
                }
                else
                {
                    m_pLogger->Log("[GigEManager] Failed to initialize camera " + std::to_string(deviceIdx));
                }
                m_pLogger->Log("---------------------------------------------------------------------------------------");
            }
        }
        m_pLogger->Log("[GigEManager] Total " + std::to_string(m_cameras.size()) + " cameras initialized.");
        return !m_cameras.empty();
    }
    catch (const GenICam::GenericException& e)
    {
        m_pLogger->Log("[GigEManager] Initialization error: " + std::string(e.GetDescription()));
        return false;
    }
}

void CGigEManager::StartAll()
{
    if (m_running.exchange(true))
    {
        return;
    }

    m_pLogger->Start();
    m_pImageSaverThreadPool->Start();
    for (std::shared_ptr<CGigECamera>& pCamera : m_cameras)
    {
        try
        {
            pCamera->StartAcquisition();
            m_threads.emplace_back(&CGigEManager::CameraLoop, this, pCamera);
        }
        catch (const std::exception& e)
        {
            m_pLogger->Log("[GigEManager] Worker failed to start: " + std::string(e.what()));
        }
    }
    m_pLogger->Log("[GigEManager] All cameras started successfully.");
}

void CGigEManager::StopAll()
{
    if (!m_running.exchange(false))
    {
        return;
    }

    for (std::thread& thread : m_threads)
    {
        if (thread.joinable())
        {
            thread.join();
        }
    }
    for (std::shared_ptr<CGigECamera>& pCamera : m_cameras)
    {
        pCamera->StopAcquisition();
    }
    m_pImageSaverThreadPool->Stop();
    m_pLogger->Log("[GigEManager] All cameras stopped successfully.");
    m_pLogger->Stop();
    m_threads.clear();
}

void CGigEManager::DisconnectAll()
{
    StopAll();
    // A camera must not outlive its system.
    m_cameraMap.clear();
    m_cameras.clear();
    m_pSystem.Reset();
}

void CGigEManager::TriggerSingle(int iIndex)
{
    if (iIndex >= 0 && iIndex < static_cast<int>(m_cameras.size()))
    {
        m_cameras[iIndex]->ExecuteTrigger();
    }
    else
    {
        m_pLogger->Log("[GigEManager] Invalid worker index: " + std::to_string(iIndex));
    }
}

void CGigEManager::TriggerSingle(const std::string& sCameraName)
{
    std::map<std::string, std::shared_ptr<CGigECamera>>::iterator it = m_cameraMap.find(sCameraName);
    if (it != m_cameraMap.end())
    {
        it->second->ExecuteTrigger();
    }
    else
    {
        m_pLogger->Log("[GigEManager] Camera not found: " + sCameraName);
    }
}

void CGigEManager::CameraLoop(std::shared_ptr<CGigECamera> pCamera)
{
    while (m_running)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        // Here you can add any additional logic for the camera loop if needed;
        // e.g., checking camera status, temperature, heartbeat, etc.
    }
}

// Example usage: main.cpp
