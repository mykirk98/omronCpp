#pragma once

#include <chrono>
#include <cstdint>
#include <cstring> // memset, memcpy etc.
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <unordered_map>

#include <StApi_TL.h>
#include <arpa/inet.h>  // inet_addr, inet_ntoa, htons, etc.
#include <netinet/in.h> // sockaddr_in
#include <spdlog/fwd.h>
#include <sys/socket.h> // socket, bind, etc.
#include <unistd.h>     // close()

#include "config.h"

using namespace StApi;

class CGigEUtil
{
public:
    /**
     * @brief Give a camera the IP address that `CAMERA_MAP` assigns to it, unless this computer could not reach it there.
     * @param pInterface Network interface that found the camera
     * @param deviceIndex Position of the camera in the list of the interface
     * @param sUserDefinedName Receives the name from `CAMERA_MAP`, or stays as it is for a camera that is not listed
     * @param pLogger Logger for the old and the new address, never null
     * @throws GenICam::GenericException If the addresses cannot be read or changed
     */
    static void UpdateDeviceIPAddress(IStInterface* pInterface, uint32_t deviceIndex, std::string& sUserDefinedName, std::shared_ptr<spdlog::logger> pLogger);

    /**
     * @brief Change how long a camera keeps a connection open without a sign of life from the computer.
     * @param pINodeMap Settings of the camera
     * @param heartBeatTimeOut Time in microseconds for a camera with `DeviceLinkHeartbeatTimeout`, in milliseconds for one with `GevHeartbeatTimeout`
     * @throws GenICam::GenericException If the camera has neither setting or rejects the time
     */
    static void UpdateHeartbeatTimeout(GenApi::INodeMap* pINodeMap, GenICam::gcstring heartBeatTimeOut);

    static IStDeviceReleasable* CreateIStDeviceByIPAddress(IStInterface* pIStInterface, const int64_t deviceIPAddress);

    /**
     * @brief Wait for a moment unless a stop is requested before.
     * @param end Moment to wait for
     * @param stopToken Ends the wait early
     * @return Whether the moment came without a stop
     */
    static bool WaitUntil(std::chrono::steady_clock::time_point end, const std::stop_token& stopToken);

    /**
     * @brief Wait for a moment unless a stop is requested before, and let other threads use what a lock guards meanwhile.
     * @param lock Lock that this thread holds before and afterwards, but not during the wait
     * @param end Moment to wait for
     * @param stopToken Ends the wait early
     * @return Whether the moment came without a stop
     */
    static bool WaitUntil(std::unique_lock<std::mutex>& lock, std::chrono::steady_clock::time_point end, const std::stop_token& stopToken);

protected:
private:
};