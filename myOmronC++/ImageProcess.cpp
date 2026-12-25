#include "ImageProcess.h"

#include <filesystem>
#include <optional>
#include <string>

std::string CImageProcess::PrintFrameInfo(const CIStStreamBufferPtr& pStreamBuffer, std::string sUserDefinedName)
{
    try
    {
        std::string sInfo = "[" + sUserDefinedName + "] " +
                            "Block ID: " + std::to_string(pStreamBuffer->GetIStStreamBufferInfo()->GetFrameID()) +
                            "\tSize: " + std::to_string(pStreamBuffer->GetIStImage()->GetImageWidth()) + " x " + std::to_string(pStreamBuffer->GetIStImage()->GetImageHeight()) +
                            "\tFirst byte: " + std::to_string(static_cast<uint32_t>(*reinterpret_cast<uint8_t*>(pStreamBuffer->GetIStImage()->GetImageBuffer()))) +
                            "\ttime stamp: " + std::to_string(pStreamBuffer->GetIStStreamBufferInfo()->GetTimestamp());

        return sInfo;
    }
    catch (const GenICam::GenericException& e)
    {
        std::cerr << "[GigECamera] Printing frame info error: " << e.GetDescription() << std::endl;
    }
    return std::string();
}

GenICam::gcstring CImageProcess::SetSavePath(const std::string& sBaseDir, const std::string& sCameraName, const std::string& sSerialNumber, const uint64_t frameID)
{
    try
    {
        const std::filesystem::path filePath = std::filesystem::path{sBaseDir} / sCameraName / (sSerialNumber + "-" + std::to_string(frameID));

        return GenICam::gcstring(filePath.string().c_str());
    }
    catch (const GenICam::GenericException& e)
    {
        std::cerr << "[ImageSaverThreadPool] Setting save path error: " << e.GetDescription() << std::endl;
    }
    return GenICam::gcstring();
}

void CImageProcess::ConvertPixelFormat(IStImage* pSrcImage, bool bMono, CIStImageBufferPtr& pDstBuffer)
{
    try
    {
        // Create a data converter object for pixel format conversion.
        CIStPixelFormatConverterPtr pPixelFormatConverter(CreateIStConverter(StConverterType_PixelFormat));
        if (bMono)
        {
            pPixelFormatConverter->SetDestinationPixelFormat(StPFNC_Mono8);
        }
        else
        {
            pPixelFormatConverter->SetDestinationPixelFormat(StPFNC_BGR8);
        }
        // Convert the pixel format of the source image to the destination buffer.
        pPixelFormatConverter->Convert(pSrcImage, pDstBuffer);
    }
    catch (const GenICam::GenericException& e)
    {
        std::cerr << "[ImageSaverThreadPool] Converting pixel format error: " << e.GetDescription() << std::endl;
    }
}

static std::optional<int> GetBayerConversionCode(EStPixelColorFilter_t filter)
{
    switch (filter)
    {
    case StPixelColorFilter_BayerRG:
        return COLOR_BayerRG2RGB;
    case StPixelColorFilter_BayerGR:
        return COLOR_BayerGR2RGB;
    case StPixelColorFilter_BayerGB:
        return COLOR_BayerGB2RGB;
    case StPixelColorFilter_BayerBG:
        return COLOR_BayerBG2RGB;
    default:
        return std::nullopt;
    }
}

Mat CImageProcess::ConvertToMat(IStImage* pImage)
{
    const IStPixelFormatInfo* const pPixelFormatInfo = GetIStPixelFormatInfo(pImage->GetImagePixelFormat());
    if (!pPixelFormatInfo->IsMono() && !pPixelFormatInfo->IsBayer())
    {
        return Mat();
    }

    const int iType = pPixelFormatInfo->GetEachComponentTotalBitCount() > 8 ? CV_16UC1 : CV_8UC1;
    Mat mat(static_cast<int>(pImage->GetImageHeight()), static_cast<int>(pImage->GetImageWidth()), iType);
    memcpy(mat.ptr(), pImage->GetImageBuffer(), mat.total() * mat.elemSize());

    if (pPixelFormatInfo->IsBayer())
    {
        if (const std::optional<int> conversionCode = GetBayerConversionCode(pPixelFormatInfo->GetPixelColorFilter()))
        {
            cvtColor(mat, mat, *conversionCode);
        }
    }
    return mat;
}
