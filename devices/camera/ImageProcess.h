#pragma once
#include <StApi_IP.h>
#include <StApi_TL.h>
#include <opencv2/opencv.hpp>

using namespace StApi;
using namespace cv;

struct StApiRaw
{
    static constexpr const char* EXTENSION = ".StApiRaw";
    static constexpr EStStillImageFileFormat_t FILE_FORMAT = StStillImageFileFormat_StApiRaw;
};
struct BMP
{
    static constexpr const char* EXTENSION = ".bmp";
    static constexpr EStStillImageFileFormat_t FILE_FORMAT = StStillImageFileFormat_Bitmap;
};
struct TIFF
{
    static constexpr const char* EXTENSION = ".tif";
    static constexpr EStStillImageFileFormat_t FILE_FORMAT = StStillImageFileFormat_TIFF;
};
struct PNG
{
    static constexpr const char* EXTENSION = ".png";
    static constexpr EStStillImageFileFormat_t FILE_FORMAT = StStillImageFileFormat_PNG;
};
struct JPEG
{
    static constexpr const char* EXTENSION = ".jpg";
    static constexpr EStStillImageFileFormat_t FILE_FORMAT = StStillImageFileFormat_JPEG;
};
struct CSV
{
    static constexpr const char* EXTENSION = ".csv";
    static constexpr EStStillImageFileFormat_t FILE_FORMAT = StStillImageFileFormat_CSV;
};

class CImageProcess
{
public:
    /*	@brief Print the frame information of the image
    @param pStreamBuffer : Stream buffer containing the image data
    @param sCameraName : Name of the camera
    @return : One line with the number, size, first byte and time stamp of the frame
    @throws GenICam::GenericException : The SDK cannot read the frame */
    static std::string PrintFrameInfo(const CIStStreamBufferPtr& pStreamBuffer, std::string sCameraName);
    /*	@brief Set the save path for the image
    @param sBaseDir : Base directory where images will be saved
    @param sCameraName : Name of the camera
    @param sSerialNumber : Serial number of the camera
    @param frameID : Frame ID of the image to be saved
    @return : Returns the full path where the image will be saved */
    static GenICam::gcstring SetSavePath(const std::string& sBaseDir, const std::string& sCameraName, const std::string& sSerialNumber, const uint64_t frameID);
    /*	@brief Convert pixel format of the image to the buffer
    @param pSrcImage : Source image pointer to be converted
    @param bMono : Flag indicating if the image is monochrome
    @param pDstBuffer : buffer to store the converted image
    @throws GenICam::GenericException : The SDK cannot convert the image	*/
    static void ConvertPixelFormat(IStImage* pSrcImage, bool bMono, CIStImageBufferPtr& pDstBuffer);

    /* @brief Save the image in the specified format
    @param pImageBuffer : Image buffer containing the image data
    @param dstDir : Destination directory where the image will be saved
    @throws GenICam::GenericException : The file cannot be written */
    template <typename FORMAT>
    static void SaveImage(CIStImageBufferPtr& pImageBuffer, GenICam::gcstring& dstDir)
    {
        dstDir.append(FORMAT::EXTENSION);

        CIStStillImageFilerPtr pStillImageFiler(CreateIStFiler(StFilerType_StillImage));
        pStillImageFiler->Save(pImageBuffer->GetIStImage(), FORMAT::FILE_FORMAT, dstDir);
    }
    /* @brief Convert IStImage to cv::Mat
    @param pImage : Pointer to the IStImage to be converted
    @return cv::Mat object containing the image data */
    static Mat ConvertToMat(IStImage* pImage);

protected:
private:
};
