//
// Created by root on 11/27/25.
//

#include "processors/OCRProcessor.h"
void OCRProcessor::process(cv::Mat& frame)
{
    cv::Mat gray;
    cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);
    cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);
    // OTSU 自适应阈值二值化
    cv::threshold(gray, gray, 0, 255, cv::THRESH_BINARY | cv::THRESH_OTSU);
    // 转回 BGR 以便统一显示
    cv::cvtColor(gray, frame, cv::COLOR_GRAY2BGR);

    cv::putText(frame, "OCR Mode (Binary)", cv::Point(20, 40),
                cv::FONT_HERSHEY_SIMPLEX, 1, cv::Scalar(0, 0, 255), 2);
}