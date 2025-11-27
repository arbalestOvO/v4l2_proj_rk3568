//
// Created by root on 11/27/25.
//

#ifndef RK3568_APP_OCRPROCESSOR_H
#define RK3568_APP_OCRPROCESSOR_H
#include "IImageProcessor.h"

class OCRProcessor : public IImageProcessor {
public:
    void process(cv::Mat& frame) override;
};



#endif //RK3568_APP_OCRPROCESSOR_H
