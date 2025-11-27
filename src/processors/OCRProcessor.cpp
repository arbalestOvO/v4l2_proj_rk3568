//
// Created by root on 11/27/25.
//

#include "processors/OCRProcessor.h"
#include <QDebug>
#include <cmath>
#include <algorithm>
#include "opencv2/opencv.hpp"

// 确保包含定义了 rknn_quad_t 和 ppocr_det_result 的头文件
#include "ppocr_det.h"
#include "ppocr_rec.h"

constexpr std::string_view DET_MODEL_PATH = "/usr/models/demo_ocr_det.rknn";
constexpr std::string_view REC_MODEL_PATH = "/usr/models/demo_ocr_rec.rknn";
#define THRESHOLD 0.3
#define BOX_THRESHOLD 0.6
#define USE_DILATION false
#define DB_SCORE_MODE "slow"
#define DB_BOX_TYPE "poly"
#define DB_UNCLIP_RATIO 1.5

// ==========================================
// 静态辅助函数：内存映射
// ==========================================
static void mapMat(const cv::Mat& src, image_buffer_t* dst) {
    if (src.empty()) return;

    dst->width = src.cols;
    dst->height = src.rows;
    dst->width_stride = (int)src.step[0];
    dst->height_stride = src.rows;
    dst->virt_addr = src.data;
    dst->size = (int)(src.step[0] * src.rows);
    dst->fd = -1;

    int type = src.type();
    if (type == CV_8UC1) {
        dst->format = IMAGE_FORMAT_GRAY8;
    } else if (type == CV_8UC3) {
        dst->format = IMAGE_FORMAT_RGB888;
    } else if (type == CV_8UC4) {
        dst->format = IMAGE_FORMAT_RGBA8888;
    } else {
        dst->format = (image_format_t)-1;
    }
}

// ==========================================
// 静态辅助函数：透视变换抠图
// ==========================================
static cv::Mat get_rotate_crop_image(const cv::Mat& src, const rknn_quad_t& box) {
    std::vector<cv::Point2f> points;
    // 使用 rknn_quad_t 的成员
    points.emplace_back(box.left_top.x, box.left_top.y);
    points.emplace_back(box.right_top.x, box.right_top.y);
    points.emplace_back(box.right_bottom.x, box.right_bottom.y);
    points.emplace_back(box.left_bottom.x, box.left_bottom.y);

    // 1. 计算裁剪区域的宽和高
    float width1 = sqrtf(powf(points[1].x - points[0].x, 2) + powf(points[1].y - points[0].y, 2));
    float width2 = sqrtf(powf(points[2].x - points[3].x, 2) + powf(points[2].y - points[3].y, 2));
    int max_width = std::max((int)width1, (int)width2);

    float height1 = sqrtf(powf(points[3].x - points[0].x, 2) + powf(points[3].y - points[0].y, 2));
    float height2 = sqrtf(powf(points[2].x - points[1].x, 2) + powf(points[2].y - points[1].y, 2));
    int max_height = std::max((int)height1, (int)height2);

    // 2. 目标矩形坐标
    std::vector<cv::Point2f> dst_pts;
    dst_pts.emplace_back(0, 0);
    dst_pts.emplace_back(max_width, 0);
    dst_pts.emplace_back(max_width, max_height);
    dst_pts.emplace_back(0, max_height);

    // 3. 获取透视变换矩阵并执行变换
    cv::Mat M = cv::getPerspectiveTransform(points, dst_pts);
    cv::Mat crop_img;
    cv::warpPerspective(src, crop_img, M, cv::Size(max_width, max_height));

    // 4. 初步处理：如果抠出来的是个长条（高远大于宽），先转 90 度
    // 这一步保留，因为它能解决大部分常见的竖排文字问题
    if (float(crop_img.rows) >= float(crop_img.cols) * 1.5) {
        cv::rotate(crop_img, crop_img, cv::ROTATE_90_CLOCKWISE);
    }

    return crop_img;
}

// ==========================================
// 类实现
// ==========================================

OCRProcessor::OCRProcessor() {
    int ret = init_ppocr_det_model(DET_MODEL_PATH.data(), &m_rknn_det_ctx);
    if (ret != 0) qDebug() << "Init DET failed";

    ret = init_ppocr_rec_model(REC_MODEL_PATH.data(), &m_rknn_rec_ctx);
    if (ret != 0) qDebug() << "Init REC failed";

    is_initialized = true;
}

OCRProcessor::~OCRProcessor(){
    if (is_initialized) {
        release_ppocr_det_model(&m_rknn_det_ctx);
        release_ppocr_rec_model(&m_rknn_rec_ctx);
    }
}

void OCRProcessor::process(cv::Mat& frame)
{
    processDet(frame);
}

// 辅助函数：识别单个小图 (修改为4方向轮询)
std::string OCRProcessor::recognizeSingleBox(cv::Mat& crop_img)
{
    if (crop_img.empty()) return "";

    // 定义结果结构
    struct RecResult {
        std::string text;
        float score;
        std::string direction; // 用于调试日志
    };

    // Lambda: 执行单次推理
    auto run_inference = [&](const cv::Mat& input, const std::string& dir_name) -> RecResult {
        image_buffer_t src_image;
        mapMat(input, &src_image);
        ppocr_rec_result results;
        int ret = inference_ppocr_rec_model(&m_rknn_rec_ctx, &src_image, &results);
        if (ret == 0) {
            return {std::string(results.str), results.score, dir_name};
        }
        return {"", 0.0f, dir_name};
    };

    // 定义要尝试的旋转操作
    // -1 代表不旋转 (0度)
    struct RotOp {
        int code;
        std::string name;
    };
    std::vector<RotOp> rotations = {
        {-1, "0°"},
        {cv::ROTATE_90_CLOCKWISE, "90°"},
        {cv::ROTATE_180, "180°"},
        {cv::ROTATE_90_COUNTERCLOCKWISE, "270°"}
    };

    RecResult best_res = {"", -1.0f, "None"};

    // 循环尝试 4 个方向
    for (const auto& rot : rotations) {
        cv::Mat input_img;
        if (rot.code == -1) {
            input_img = crop_img;
        } else {
            cv::rotate(crop_img, input_img, rot.code);
        }

        RecResult res = run_inference(input_img, rot.name);

        // 更新最佳结果
        if (res.score > best_res.score) {
            best_res = res;
        }

        // 优化：如果某个方向置信度极高（>0.95），通常无需再试其他方向，直接返回
        if (best_res.score > 0.95) {
            break;
        }
    }

    // 最终阈值过滤
    if (best_res.score > 0.5) {
        QString qText = QString::fromUtf8(best_res.text.c_str());
        qDebug() << "Rec(" << QString::fromStdString(best_res.direction) << "):"
                 << qText << "Score:" << best_res.score;
        return best_res.text;
    }

    return "";
}

void OCRProcessor::processDet(cv::Mat& frame)
{
    image_buffer_t src_image {};
    mapMat(frame, &src_image);

    ppocr_det_result results;
    ppocr_det_postprocess_params params;
    params.threshold = THRESHOLD;
    params.box_threshold = BOX_THRESHOLD;
    params.use_dilate = USE_DILATION;
    params.db_score_mode = DB_SCORE_MODE;
    params.db_box_type = DB_BOX_TYPE;
    params.db_unclip_ratio = DB_UNCLIP_RATIO;

    auto ret = inference_ppocr_det_model(&m_rknn_det_ctx, &src_image, &params, &results);
    if (ret != 0) {
        qDebug() << "inference_ppocr_det_model fail! ret=" << ret;
        return;
    }

    for (int i = 0; i < results.count; i++)
    {
        // 1. 抠图
        cv::Mat text_crop = get_rotate_crop_image(frame, results.box[i]);

        // 2. 识别 (内部会自动尝试 0/90/180/270 度)
        std::string text_result = recognizeSingleBox(text_crop);

        // 3. 绘制
        std::vector<cv::Point> points;
        points.emplace_back(results.box[i].left_top.x,     results.box[i].left_top.y);
        points.emplace_back(results.box[i].right_top.x,    results.box[i].right_top.y);
        points.emplace_back(results.box[i].right_bottom.x, results.box[i].right_bottom.y);
        points.emplace_back(results.box[i].left_bottom.x,  results.box[i].left_bottom.y);

        std::vector<std::vector<cv::Point>> contours;
        contours.push_back(points);

        cv::Scalar color(0, 255, 0);
        cv::polylines(frame, contours, true, color, 2);

        if (!text_result.empty()) {
            cv::putText(frame, text_result, points[0], cv::FONT_HERSHEY_SIMPLEX, 0.8, cv::Scalar(0, 0, 255), 2);
        }
    }
}