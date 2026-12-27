#include "MapCompare.h"

bool AreSame(const cv::Mat& left, const cv::Mat& right)
{
    return left.size() == right.size() && left.type() == right.type() && cv::norm(left, right, cv::NORM_INF) == 0.0;
}

cv::Mat GetChannel(const cv::Mat& map, int iChannel)
{
    cv::Mat channel;
    cv::extractChannel(map, channel, iChannel);
    return channel;
}
