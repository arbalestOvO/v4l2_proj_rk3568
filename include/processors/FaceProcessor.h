//
// Created by root on 11/27/25.
//

#ifndef RK3568_APP_FACEPROCESSOR_H
#define RK3568_APP_FACEPROCESSOR_H

#include "IImageProcessor.h"
#include <QString>
#include <QMutex>
#include "rknn_api.h"
#include "yolov10.h"

constexpr std::string_view RKNN_PATH("/usr/models/demo.rknn");

class FaceProcessor : public IImageProcessor {
public:
    FaceProcessor();
    ~FaceProcessor() override;
    void process(cv::Mat& frame) override;

private:
    int initRKNN(const char* model_path);
    unsigned char* load_model(const char* filename, int* model_size);
    void releaseRKNN();

    // RKNN 资源 (RAII 管理)
    rknn_context m_rknnCtx = 0;
    unsigned char* m_modelData = nullptr;
    bool m_valid = false;

    // 模型参数
    rknn_input_output_num m_io_num;
    rknn_tensor_attr* m_input_attrs = nullptr;
    rknn_tensor_attr* m_output_attrs = nullptr;
    int m_frameCounter = 0;
    const int DETECT_INTERVAL = 3; // 每 3 帧检测一次 (可调整 2-5)

    // 缓存上一帧的检测结果
    object_detect_result_list m_lastResults;
    QMutex m_resultMutex; // 保护结果数据的读写 (虽然是单线程调 process，但为了规范)
    const int MODEL_WIDTH = 640;
    const int MODEL_HEIGHT = 640;
};



#endif //RK3568_APP_FACEPROCESSOR_H
