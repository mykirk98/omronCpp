#include "SampleReference.h"

#include <string>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

// The part is a ring. Lengths are in cells of the map.
static constexpr int OUTER_RADIUS = 152;
static constexpr int HOLE_RADIUS = 48;
static constexpr int OTHER_OUTER_RADIUS = 140;

static cv::Mat DrawDisc(int iRadius)
{
    cv::Mat disc = cv::Mat::zeros(MAP_SIZE, MAP_SIZE, CV_8UC1);
    cv::circle(disc, {MAP_SIZE / 2, MAP_SIZE / 2}, iRadius, cv::Scalar{255}, cv::FILLED);
    return disc;
}

static cv::Mat DrawRing(int iOuterRadius)
{
    return DrawDisc(iOuterRadius) - DrawDisc(HOLE_RADIUS);
}

/** @brief Make a map with bright cells on the part and dark ones elsewhere. */
static cv::Mat MakeLightness(const cv::Mat& part)
{
    cv::Mat lightness{part.size(), CV_32FC1, cv::Scalar{8.0}};
    lightness.setTo(60.0, part);
    return lightness;
}

/** @brief Make values that differ from cell to cell, so that a test notices when cells are lost, moved or rounded. */
static cv::Mat MakeUnevenMap(double lowest, double highest)
{
    cv::RNG random{1};
    cv::Mat map(MAP_SIZE, MAP_SIZE, CV_32FC3);
    random.fill(map, cv::RNG::UNIFORM, cv::Scalar::all(lowest), cv::Scalar::all(highest));
    return map;
}

ReferenceData MakeSampleReferenceData(const std::string& sName)
{
    const cv::Mat ring = DrawRing(OUTER_RADIUS);
    cv::Mat mean = MakeUnevenMap(-0.05, 0.05);
    cv::insertChannel(MakeLightness(ring), mean, 0);

    return ReferenceData{
        .sName = sName,
        .createdAt = {.iYear = 2026, .iMonth = 12, .iDay = 27, .iHour = 12, .iMinute = 40, .iSecond = 5, .iUtcOffsetMinutes = 540},
        .iImageCount = 220,
        .iImageWidth = 700,
        .iImageHeight = 700,
        .iLevel = 67,
        .scale = 0.99,
        .iSymmetry = 4,
        .solid = DrawDisc(OUTER_RADIUS),
        .open = ring,
        .mean = mean,
        .spread = MakeUnevenMap(0.0, 0.5),
        .limits = {4.15, 2.41, 4.0},
        .otherShapes = {MakeLightness(DrawRing(OTHER_OUTER_RADIUS))}};
}

CReference MakeSampleReference(const std::string& sName)
{
    return CReference::Create(MakeSampleReferenceData(sName)).value();
}
