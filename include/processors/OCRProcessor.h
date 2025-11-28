//
// Created by root on 11/27/25.
//

#ifndef RK3568_APP_OCRPROCESSOR_H
#define RK3568_APP_OCRPROCESSOR_H
#include "IImageProcessor.h"
#include "common.h"
#include "ppocr_rec.h"
#include "ppocr_det.h"

class OCRProcessor : public IImageProcessor {
public:
    OCRProcessor();
    OCRProcessor(float boxThresh, float thresh, const std::string& mode) : m_box_threshold(boxThresh),
        m_threshold(thresh), m_score_mode(mode) {
        initInner();
    }
    ~OCRProcessor() override;
    void process(cv::Mat& frame) override;
private:
    void initInner();
    void processDet(cv::Mat& frame);
    std::string recognizeSingleBox(cv::Mat&crop_img);
    rknn_app_context_t m_rknn_det_ctx; // 上下文作为成员变量保存
    rknn_app_context_t_rec m_rknn_rec_ctx;
    bool is_initialized = false;
    float m_box_threshold = 0.6f;
    float m_threshold = 0.3f;
    std::string m_score_mode = "fast";
};



#endif //RK3568_APP_OCRPROCESSOR_H
