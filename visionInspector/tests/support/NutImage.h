#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include <opencv2/core.hpp>

/** @brief Distance from the center of a synthetic nut to the tips of its wings, in pixels at a scale of 1. */
constexpr double NUT_OUTER_RADIUS = 305.0;

/** @brief What lies on the dark background of a synthetic image. */
enum class NutSubject
{
    Nut,         ///< Normal nut, which looks the same after every quarter turn
    VariantNut,  ///< Normal nut of another shape: the wing at the lower right is shorter
    OtherObject, ///< Plain bar
    Nothing      ///< Empty background
};

/** @brief A black line drawn over a nut. Its ends are points of the nut. */
struct NutLine
{
    cv::Point2d start;  ///< One end
    cv::Point2d end;    ///< The other end
    double width = 0.0; ///< Width of the line, in pixels at a scale of 1
};

/** @brief A round spot on a nut. Its center is a point of the nut. */
struct NutSpot
{
    cv::Point2d center;  ///< Middle of the spot
    double radius = 0.0; ///< Radius, in pixels at a scale of 1
};

/**
 * @brief How a synthetic image of a metal nut looks. A point of the nut is given from the center of the nut,
 * to the right and down, on a nut that is not turned and has a scale of 1.
 */
struct NutImage
{
    cv::Size size{700, 700};              ///< Width and height of the image
    cv::Point2d center{349.5, 349.5};     ///< Center of the nut in the image; whole numbers are the middles of pixels
    double angle = 0.0;                   ///< Turn of the nut, clockwise, in degrees
    double scale = 1.0;                   ///< Size of the nut in the image; 1 makes the outer radius `NUT_OUTER_RADIUS`
    NutSubject subject = NutSubject::Nut; ///< What lies in the image
    double noise = 2.0;                   ///< Standard deviation of the noise, in gray levels
    std::uint64_t noiseSeed = 1;          ///< Images that differ only in the seed differ only in the noise
    std::optional<NutLine> blackLine;     ///< Line drawn over the nut
    double bentWingAngle = 0.0;           ///< How far the wing at the lower right is bent sideways, in degrees
    std::vector<NutSpot> stains;          ///< Spots darker than the nut, still brighter than the background
    std::vector<NutSpot> discolorations;  ///< Spots with less green, about as bright as the nut
};

/**
 * @brief Draw a synthetic image of a metal nut. The same settings always give the same image.
 * @param nut How the image looks.
 * @return Image of 8 bits with 3 channels, in the order blue, green, red.
 */
[[nodiscard]] cv::Mat DrawNutImage(const NutImage& nut);

/**
 * @brief Find where a point of the nut is in the image.
 * @param nut How the image looks.
 * @param point Point of the nut.
 * @return Position in the image, in pixels.
 */
[[nodiscard]] cv::Point2d FindInImage(const NutImage& nut, cv::Point2d point);
