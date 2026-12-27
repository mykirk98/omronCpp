#pragma once

/**
 * @brief Where the images to inspect come from. Each mode has its own list and its own reference.
 */
enum class Mode
{
    Dataset, ///< A folder of image files
    Live     ///< A camera
};
