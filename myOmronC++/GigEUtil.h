#pragma once

#include "Logger.h"
#include "config.h"
#include <StApi_TL.h>
#include <unordered_map>

#include <arpa/inet.h>  // inet_addr, inet_ntoa, htons, etc.
#include <cstring>      // memset, memcpy etc.
#include <netinet/in.h> // sockaddr_in
#include <sys/socket.h> // socket, bind, etc.
#include <unistd.h>     // close()

using namespace StApi;

class CGigEUtil
{
public:
    static void UpdateDeviceIPAddress(IStInterface* pInterface, uint32_t deviceIndex, std::string& sUserDefinedName, std::shared_ptr<CLogger> pLogger);

    static void UpdateHeartbeatTimeout(GenApi::INodeMap* pINodeMap, GenICam::gcstring heartBeatTimeOut);

    static IStDeviceReleasable* CreateIStDeviceByIPAddress(IStInterface* pIStInterface, const int64_t deviceIPAddress);

protected:
private:
};