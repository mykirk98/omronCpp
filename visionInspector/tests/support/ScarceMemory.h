#pragma once

#include <cstddef>

#include <opencv2/core.hpp>

/**
 * @brief Leaves OpenCV too little memory for large images and maps while this object lives.
 */
class CScarceMemory final : public cv::MatAllocator
{
public:
    /**
     * @param largestSize Number of bytes that an image or a map may still have.
     */
    explicit CScarceMemory(size_t largestSize);

    ~CScarceMemory() override;

    CScarceMemory(const CScarceMemory&) = delete;
    CScarceMemory& operator=(const CScarceMemory&) = delete;
    CScarceMemory(CScarceMemory&&) = delete;
    CScarceMemory& operator=(CScarceMemory&&) = delete;

    cv::UMatData* allocate(int iDimensions, const int* pSizes, int iType, void* pData, size_t* pStep, cv::AccessFlag flags, cv::UMatUsageFlags usageFlags) const override;
    bool allocate(cv::UMatData* pData, cv::AccessFlag flags, cv::UMatUsageFlags usageFlags) const override;
    void deallocate(cv::UMatData* pData) const override;

private:
    size_t m_largestSize;
};
