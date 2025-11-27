//
// Created by root on 11/27/25.
//

#include "processors/FaceProcessor.h"
#include "im2d_version.h"
#include "im2d_buffer.h"
#include "im2d_single.h"
#include "im2d_type.h"
#include "image_utils.h"
#include "yolov10.h"

#include <QDebug>

FaceProcessor::FaceProcessor()
{
    if (initRKNN(RKNN_PATH.data()) == 0) {
        m_valid = true;
    } else {
        qWarning() << "FaceProcessor: Failed to init RKNN from" << RKNN_PATH.data();
    }
}

FaceProcessor::~FaceProcessor()
{
    releaseRKNN();
    qDebug() << "FaceProcessor: NPU Resources released";
}

void FaceProcessor::process(cv::Mat& frame) {
    if (!m_valid) return;

    // --- 1. 跳帧逻辑 (可选，即使有RGA，跳帧也能进一步省电) ---
    bool needDetect = (m_frameCounter++ % DETECT_INTERVAL == 0);

    if (needDetect) {
        // ================== RGA 预处理 ==================

        int img_w = frame.cols;
        int img_h = frame.rows;
        int target_w = MODEL_WIDTH;
        int target_h = MODEL_HEIGHT;

        // 计算 Letterbox 参数
        float scale = std::min((float)target_w / img_w, (float)target_h / img_h);
        int new_w = (int)(img_w * scale);
        int new_h = (int)(img_h * scale);
        int pad_w = (target_w - new_w) / 2;
        int pad_h = (target_h - new_h) / 2;

        letterbox_t letter_box;
        letter_box.x_pad = pad_w;
        letter_box.y_pad = pad_h;
        letter_box.scale = scale;

        // 创建全黑的目标 Buffer (RGB)
        // 注意：这里我们直接用 cv::Mat 分配内存，RGA 可以通过 virtual address 访问
        cv::Mat input_img(target_h, target_w, CV_8UC3, cv::Scalar(0, 0, 0));

        // 定义 RGA 源 (OpenCV BGR 数据)
        rga_buffer_t src = wrapbuffer_virtualaddr(
            (void*)frame.data,
            img_w,
            img_h,
            RK_FORMAT_BGR_888 // 源格式是 BGR
        );

        // 定义 RGA 目标 (RKNN RGB 数据)
        // 【关键技巧】利用指针偏移直接指向 Letterbox 的中间区域
        // dst_ptr 指向 input_img 数据区的 (pad_w, pad_h) 位置
        void* dst_ptr = input_img.data + (pad_h * target_w * 3) + (pad_w * 3);

        rga_buffer_t dst = wrapbuffer_virtualaddr(
            dst_ptr,
            new_w,
            new_h,
            RK_FORMAT_RGB_888, // 目标格式转为 RGB (RKNN需要)
            target_w,          // 这里的 stride 必须设为整张大图的宽度，否则图像会错位
            target_h
        );

        // 执行 RGA 缩放 + 格式转换
        // 这一步替代了 cv::resize 和 cv::cvtColor，速度极快
        int ret = imresize(src, dst);
        if (ret != IM_STATUS_SUCCESS) {
            qWarning() << "RGA imresize failed, ret=" << ret;
            // 如果 RGA 失败，可以在这里回退到 OpenCV 软解 (略)
            return;
        }

        // ================== RKNN 推理 ==================

        // 2. Set Inputs
        rknn_input inputs[1];
        memset(inputs, 0, sizeof(inputs));
        inputs[0].index = 0;
        inputs[0].type = RKNN_TENSOR_UINT8;
        inputs[0].size = input_img.cols * input_img.rows * input_img.channels();
        inputs[0].fmt = RKNN_TENSOR_NHWC;
        inputs[0].buf = input_img.data;

        if (rknn_inputs_set(m_rknnCtx, m_io_num.n_input, inputs) < 0) return;

        // 3. Run
        if (rknn_run(m_rknnCtx, nullptr) < 0) return;

        // 4. Get Outputs
        rknn_output* outputs = (rknn_output*)malloc(sizeof(rknn_output) * m_io_num.n_output);
        memset(outputs, 0, sizeof(rknn_output) * m_io_num.n_output);
        for (int i = 0; i < m_io_num.n_output; i++) {
            outputs[i].want_float = 0; // INT8
        }

        if (rknn_outputs_get(m_rknnCtx, m_io_num.n_output, outputs, NULL) < 0) {
            free(outputs);
            return;
        }

        // 5. Post Process
        rknn_app_context_t app_ctx;
        memset(&app_ctx, 0, sizeof(rknn_app_context_t));
        app_ctx.rknn_ctx = m_rknnCtx;
        app_ctx.io_num = m_io_num;
        app_ctx.input_attrs = m_input_attrs;
        app_ctx.output_attrs = m_output_attrs;
        app_ctx.model_width = MODEL_WIDTH;
        app_ctx.model_height = MODEL_HEIGHT;
        app_ctx.model_channel = 3;
        app_ctx.is_quant = true;

        object_detect_result_list current_results;
        post_process(&app_ctx, (void*)outputs, &letter_box, 0.45, 0.45, &current_results);

        {
            QMutexLocker locker(&m_resultMutex);
            m_lastResults = current_results;
        }

        rknn_outputs_release(m_rknnCtx, m_io_num.n_output, outputs);
        free(outputs);
    }

    // --- 绘制结果 ---
    QMutexLocker locker(&m_resultMutex);
    for (int i = 0; i < m_lastResults.count; i++) {
        object_detect_result *det = &(m_lastResults.results[i]);

        cv::rectangle(frame, cv::Rect(det->box.left, det->box.top,
                                      det->box.right - det->box.left,
                                      det->box.bottom - det->box.top),
                      cv::Scalar(0, 255, 0), 2);

        char text[256];
        sprintf(text, "%s %.2f", coco_cls_to_name(det->cls_id), det->prop);

        int y = det->box.top - 5;
        if (y < 10) y = det->box.top + 20;

        cv::putText(frame, text, cv::Point(det->box.left, y),
                    cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(0, 255, 0), 2);
    }
}

int FaceProcessor::initRKNN(const char* model_path)
{
    int ret = 0, model_len = 0;
    m_modelData = load_model(model_path, &model_len);
    if (!m_modelData) return -1;

    ret = rknn_init(&m_rknnCtx, m_modelData, model_len, 0, nullptr);
    if (ret < 0) {
        qDebug() << "FaceProcessor: rknn init failed";
        return -1;
    }
    rknn_query(m_rknnCtx, RKNN_QUERY_IN_OUT_NUM, &m_io_num, sizeof(m_io_num));

    // 分配并查询输入属性
    m_input_attrs = static_cast<rknn_tensor_attr*>(malloc(sizeof(rknn_tensor_attr) * m_io_num.n_input));
    memset(m_input_attrs, 0, sizeof(rknn_tensor_attr) * m_io_num.n_input);
    for (int i = 0; i < m_io_num.n_input; i++) {
        m_input_attrs[i].index = i;
        rknn_query(m_rknnCtx, RKNN_QUERY_INPUT_ATTR, &(m_input_attrs[i]), sizeof(rknn_tensor_attr));
    }

    // 分配并查询输出属性
    m_output_attrs = static_cast<rknn_tensor_attr*>(malloc(sizeof(rknn_tensor_attr) * m_io_num.n_output));
    memset(m_output_attrs, 0, sizeof(rknn_tensor_attr) * m_io_num.n_output);
    for (int i = 0; i < m_io_num.n_output; i++) {
        m_output_attrs[i].index = i;
        rknn_query(m_rknnCtx, RKNN_QUERY_OUTPUT_ATTR, &(m_output_attrs[i]), sizeof(rknn_tensor_attr));
    }
    return 0;
}

unsigned char* FaceProcessor::load_model(const char* filename, int* model_size)
{
    FILE* fp = fopen(filename, "rb");
    if (fp == nullptr) return nullptr;
    fseek(fp, 0, SEEK_END);
    const int size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    auto* data = static_cast<unsigned char*>(malloc(size));
    fread(data, 1, size, fp);
    fclose(fp);
    *model_size = size;
    return data;
}

void FaceProcessor::releaseRKNN()
{
    if (m_rknnCtx) {
        rknn_destroy(m_rknnCtx);
        m_rknnCtx = 0;
    }
    if (m_modelData) { free(m_modelData); m_modelData = nullptr; }
    if (m_input_attrs) { free(m_input_attrs); m_input_attrs = nullptr; }
    if (m_output_attrs) { free(m_output_attrs); m_output_attrs = nullptr; }
}