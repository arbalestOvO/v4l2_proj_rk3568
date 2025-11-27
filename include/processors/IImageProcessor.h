//
// Created by root on 11/27/25.
//

#ifndef RK3568_APP_IIMAGEPROCESSOR_H
#define RK3568_APP_IIMAGEPROCESSOR_H

#include <opencv2/opencv.hpp>

class IImageProcessor {
public:
    virtual ~IImageProcessor() = default;
    // 统一的处理接口：输入 BGR 格式的 Mat
    virtual void process(cv::Mat& frame) = 0;
};

#endif //RK3568_APP_IIMAGEPROCESSOR_H
