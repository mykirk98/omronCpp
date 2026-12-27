#include "ScarceMemory.h"

#include <functional>
#include <numeric>

CScarceMemory::CScarceMemory(size_t largestSize)
    : m_largestSize{largestSize}
{
    cv::Mat::setDefaultAllocator(this);
}

CScarceMemory::~CScarceMemory()
{
    cv::Mat::setDefaultAllocator(cv::Mat::getStdAllocator());
}

// OpenCV decides how many parameters there are.
// NOLINTNEXTLINE(readability-function-size)
cv::UMatData* CScarceMemory::allocate(int iDimensions, const int* pSizes, int iType, void* pData, size_t* pStep, cv::AccessFlag flags, cv::UMatUsageFlags usageFlags) const
{
    const size_t size = std::accumulate(pSizes, pSizes + iDimensions, static_cast<size_t>(CV_ELEM_SIZE(iType)), std::multiplies<>{});
    if (size > m_largestSize)
    {
        // As OpenCV itself does.
        throw cv::Exception{cv::Error::StsNoMem, "Failed to allocate", "allocate", __FILE__, __LINE__};
    }

    return cv::Mat::getStdAllocator()->allocate(iDimensions, pSizes, iType, pData, pStep, flags, usageFlags);
}

bool CScarceMemory::allocate(cv::UMatData* pData, cv::AccessFlag flags, cv::UMatUsageFlags usageFlags) const
{
    return cv::Mat::getStdAllocator()->allocate(pData, flags, usageFlags);
}

void CScarceMemory::deallocate(cv::UMatData* pData) const
{
    cv::Mat::getStdAllocator()->deallocate(pData);
}
