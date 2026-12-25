#include "ImageProcess.h"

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
        // Change frameID to string
        std::string sFrameID = std::to_string(frameID);

#ifdef _WIN32
        std::string sFilePath = sBaseDir + sCameraName + "\\" + sSerialNumber + "-" + sFrameID;
#else
        std::string sFilePath = sBaseDir + sCameraName + "/" + sSerialNumber + "-" + sFrameID;
#endif

        return GenICam::gcstring(sFilePath.c_str());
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

Mat CImageProcess::ConvertToMat(IStImage* pImage)
{
    {
        // Check the pixelformat of the input image
        const EStPixelFormatNamingConvention_t pixelFormat = pImage->GetImagePixelFormat();
        const IStPixelFormatInfo* const pPixelFormatInfo = GetIStPixelFormatInfo(pixelFormat);
        if (pPixelFormatInfo->IsMono() || pPixelFormatInfo->IsBayer())
        {
            // Check the size of the image
            const int iWidth = static_cast<int>(pImage->GetImageWidth());
            const int iHeight = static_cast<int>(pImage->GetImageHeight());
            int iType = CV_8UC1;
            if (pPixelFormatInfo->GetEachComponentTotalBitCount() > 8)
            {
                iType = CV_16UC1;
            }

            Mat mat(iHeight, iWidth, iType);
            const size_t bufferSize = mat.rows * mat.cols * mat.elemSize() * mat.channels();
            memcpy(mat.ptr(), pImage->GetImageBuffer(), bufferSize);

            // Convert the pixelformat if needed
            if (pPixelFormatInfo->IsBayer())
            {
                int iCode = 0;
                switch (pPixelFormatInfo->GetPixelColorFilter())
                {
                case (StPixelColorFilter_BayerRG):
                    iCode = COLOR_BayerRG2RGB;
                    break;
                case (StPixelColorFilter_BayerGR):
                    iCode = COLOR_BayerGR2RGB;
                    break;
                case (StPixelColorFilter_BayerGB):
                    iCode = COLOR_BayerGB2RGB;
                    break;
                case (StPixelColorFilter_BayerBG):
                    iCode = COLOR_BayerBG2RGB;
                    break;
                }
                if (iCode != 0)
                {
                    cvtColor(mat, mat, iCode);
                }
            }
            return mat;
        }
        return Mat();
    }
}