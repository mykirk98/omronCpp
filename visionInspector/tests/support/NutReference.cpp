#include "NutReference.h"

#include <cmath>
#include <cstddef>
#include <vector>

#include <opencv2/core.hpp>

#include "LocalTime.h"
#include "NutImage.h"
#include "Reference.h"
#include "ReferenceBuilder.h"

static constexpr int IMAGE_SIZE = 700;
static constexpr double NUT_SCALE = 0.9;
static constexpr double REFERENCE_NOISE = 4.0;
static constexpr LocalTime CREATED_AT{.iYear = 2026, .iMonth = 12, .iDay = 28, .iHour = 9, .iMinute = 30, .iUtcOffsetMinutes = 540};

/** @brief Draw the normal images, one of them with the other shape. */
static std::vector<cv::Mat> DrawNormalImages(int iMagnification)
{
    std::vector<NutImage> nuts = DescribeNormalNuts(iMagnification);
    nuts.front().subject = NutSubject::VariantNut;
    std::vector<cv::Mat> images;
    for (const NutImage& nut : nuts)
    {
        images.push_back(DrawNutImage(nut));
    }
    return images;
}

NutImage DescribeNut(int iMagnification)
{
    const int iSize = iMagnification * IMAGE_SIZE;
    const double middle = (iSize - 1) / 2.0;
    return {.size = {iSize, iSize}, .center = {middle, middle}, .scale = iMagnification * NUT_SCALE};
}

NutImage DescribeNutOfOtherShape()
{
    NutImage nut = DescribeNut();
    nut.subject = NutSubject::VariantNut;
    return nut;
}

std::vector<NutImage> DescribeNormalNuts(int iMagnification)
{
    std::vector<NutImage> nuts;
    for (size_t index = 0; index < CReferenceBuilder::MINIMUM_IMAGES; ++index)
    {
        const double number = static_cast<double>(index);
        NutImage nut = DescribeNut(iMagnification);
        nut.center += 20.0 * iMagnification * cv::Point2d{std::cos(number), std::sin(number)};
        nut.angle = 37.0 * number;
        nut.noise = REFERENCE_NOISE;
        nut.noiseSeed = 1000 + index;
        nuts.push_back(nut);
    }
    return nuts;
}

CReference MakeNutReference(int iMagnification)
{
    const std::vector<cv::Mat> images = DrawNormalImages(iMagnification);
    CReferenceBuilder builder;
    for (size_t index = 0; index < images.size(); ++index)
    {
        // All images have the same size, so none is refused.
        (void)builder.Survey(index, images[index]);
    }
    const std::vector<size_t> found = builder.FindParts({}).value();
    for (const size_t index : found)
    {
        builder.Add(index, images[index]);
    }
    return builder.Finish("nut", CREATED_AT, {}).value();
}
