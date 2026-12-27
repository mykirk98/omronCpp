#include "GigEManager.h"

#include <ctime>
#include <expected>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <system_error>
#include <utility>

#include <spdlog/logger.h>

#include "CameraFailure.h"

static std::string GetLocalTime()
{
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    std::ostringstream text;
    text << std::put_time(&local, "%Y-%m-%d_%H-%M-%S");
    return text.str();
}

static void LogMissingFolder(spdlog::logger& logger, const std::filesystem::path& folder, const std::error_code& error)
{
    logger.error("[GigEManager] Failed to create folder {}: {}", folder.string(), error.message());
}

static std::filesystem::path CreateCaptureFolder(const std::filesystem::path& rootDir, spdlog::logger& logger)
{
    const std::string sTime = GetLocalTime();
    std::filesystem::path folder = rootDir / sTime;

    std::error_code error;
    std::filesystem::create_directories(rootDir, error);
    if (error)
    {
        LogMissingFolder(logger, rootDir, error);
        return folder;
    }

    for (int iNumber = 2; !std::filesystem::create_directory(folder, error) && !error; ++iNumber)
    {
        folder = rootDir / (sTime + "-" + std::to_string(iNumber));
    }
    if (error)
    {
        LogMissingFolder(logger, folder, error);
    }
    return folder;
}

CGigEManager::CGigEManager(std::string sRootDir, std::shared_ptr<spdlog::logger> pLogger)
    : m_sRootDir(sRootDir),
      m_running(false),
      m_pLogger(std::move(pLogger))
{
    m_pFrameQueue = std::make_shared<CThreadSafeQueue<FrameData>>();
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

        m_pSystem = CreateIStSystem(StSystemVendor_Default, StInterfaceType_GigEVision);
        for (uint32_t ifaceIdx = 0; ifaceIdx < m_pSystem->GetInterfaceCount(); ++ifaceIdx)
        {
            IStInterface* pInterface = m_pSystem->GetIStInterface(ifaceIdx);
            m_pLogger->info("Interface {}({}) initialized, {} devices detected.", ifaceIdx, pInterface->GetIStInterfaceInfo()->GetDisplayName().c_str(), pInterface->GetDeviceCount());
            for (uint32_t deviceIdx = 0; deviceIdx < pInterface->GetDeviceCount(); ++deviceIdx)
            {
                std::shared_ptr<CGigECamera> pCamera = std::make_shared<CGigECamera>(m_sRootDir, m_pLogger);
                if (const std::expected<void, CameraFailure> connected = pCamera->Initialize(pInterface, deviceIdx))
                {
                    const std::string& sCameraName = pCamera->GetUserDefinedName(); // TODO: check how sCameraName is determined at this point
                    pCamera->SetFrameQueue(m_pFrameQueue);
                    m_cameras.push_back(pCamera);
                    m_cameraMap[sCameraName] = pCamera;
                }
                else
                {
                    m_pLogger->error("[GigEManager] Failed to initialize camera \"{}\" (interface {}, device {}): {}", pCamera->GetUserDefinedName(), ifaceIdx, deviceIdx, connected.error().sCause);
                }
            }
        }
        m_pLogger->info("[GigEManager] Total {} cameras initialized.", m_cameras.size());
        return !m_cameras.empty();
    }
    catch (const GenICam::GenericException& e)
    {
        m_pLogger->error("[GigEManager] Initialization error: {}", e.GetDescription());
        return false;
    }
}

void CGigEManager::StartAll()
{
    if (m_running.exchange(true))
    {
        return;
    }

    StartImageSaver();
    bool bAllStarted = true;
    for (std::shared_ptr<CGigECamera>& pCamera : m_cameras)
    {
        try
        {
            if (const std::expected<void, std::string> started = pCamera->StartAcquisition(); !started)
            {
                m_pLogger->error("[GigEManager] Failed to start camera \"{}\" ({}): {}", pCamera->GetUserDefinedName(), pCamera->GetSerialNumber(), started.error());
                bAllStarted = false;
                continue;
            }
            m_threads.emplace_back(&CGigEManager::CameraLoop, this, pCamera);
        }
        catch (const std::exception& e)
        {
            m_pLogger->error("[GigEManager] Worker failed to start: {}", e.what());
            bAllStarted = false;
        }
    }
    if (bAllStarted)
    {
        m_pLogger->info("[GigEManager] All cameras started successfully.");
    }
}

void CGigEManager::StartImageSaver()
{
    // Images that a camera delivered although it was stopped belong to the capture before this one.
    if (!m_pFrameQueue->IsEmpty())
    {
        m_pImageSaverThreadPool->Start();
        m_pImageSaverThreadPool->Stop();
    }

    const std::filesystem::path folder = CreateCaptureFolder(m_sRootDir, *m_pLogger);
    m_pImageSaverThreadPool = std::make_shared<CImageSaverThreadPool>(5, folder.string(), m_pFrameQueue, m_pLogger);
    m_pImageSaverThreadPool->Start();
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
    m_pLogger->info("[GigEManager] Capture ended.");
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
        m_pLogger->warn("[GigEManager] Invalid worker index: {}", iIndex);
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
        m_pLogger->warn("[GigEManager] Camera not found: {}", sCameraName);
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
