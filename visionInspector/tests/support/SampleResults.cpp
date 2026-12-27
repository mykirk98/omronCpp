#include "SampleResults.h"

cv::Size GetSize(size_t index)
{
    return {static_cast<int>(index) + 1, 1};
}

CInspectionResult WithoutReference(size_t index)
{
    return CInspectionResult::NotJudged(NotJudgedReason::NoReference, GetSize(index));
}

CInspectionResult WithOtherSize(size_t index)
{
    return CInspectionResult::NotJudged(NotJudgedReason::SizeDiffers, GetSize(index));
}
