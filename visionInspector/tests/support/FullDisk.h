#pragma once

#include <cstddef>

#include <sys/resource.h>

/**
 * @brief Lets this process write only so many bytes to a file while this object lives, as if the disk were full.
 */
class CFullDisk final
{
public:
    /**
     * @param room Bytes that a file can still take.
     */
    explicit CFullDisk(size_t room);

    ~CFullDisk();

    CFullDisk(const CFullDisk&) = delete;
    CFullDisk& operator=(const CFullDisk&) = delete;
    CFullDisk(CFullDisk&&) = delete;
    CFullDisk& operator=(CFullDisk&&) = delete;

private:
    void (*m_fnOldHandler)(int);
    rlimit m_oldLimit{};
};
