#include "FullDisk.h"

#include <csignal>

CFullDisk::CFullDisk(size_t room)
    : m_fnOldHandler{std::signal(SIGXFSZ, SIG_IGN)} // The signal would end the process before the write could fail.
{
    getrlimit(RLIMIT_FSIZE, &m_oldLimit);
    rlimit limit = m_oldLimit;
    limit.rlim_cur = room;
    setrlimit(RLIMIT_FSIZE, &limit);
}

CFullDisk::~CFullDisk()
{
    setrlimit(RLIMIT_FSIZE, &m_oldLimit);
    std::signal(SIGXFSZ, m_fnOldHandler);
}
