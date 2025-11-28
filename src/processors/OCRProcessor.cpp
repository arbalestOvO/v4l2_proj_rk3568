//
// Created by root on 11/27/25.
//

#include "processors/OCRProcessor.h"
#include <QDebug>
#include <QPainter> // 新增：用于绘制中文
#include <QImage>   // 新增：用于包装 Mat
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

    // 4. 竖排文字标准化
    if (float(crop_img.rows) >= float(crop_img.cols) * 1.5) {
        cv::rotate(crop_img, crop_img, cv::ROTATE_90_CLOCKWISE);
    }

    return crop_img;
}

// ==========================================
// 静态辅助函数：利用 Qt 在 cv::Mat 上绘制中文
// ==========================================
static void drawChineseText(cv::Mat& image, const std::string& text, const cv::Point& pos, const cv::Scalar& color) {
    if (text.empty()) return;
    if (image.type() != CV_8UC3) return; // 仅支持 3 通道图像

    // 1. 将 cv::Mat 数据包装为 QImage (零拷贝)
    // 注意：OpenCV 是 BGR 顺序，QImage::Format_RGB888 认为是 RGB。
    // 这会导致颜色红蓝反转。我们通过调整 QPen 的颜色来补偿。
    QImage qimg(image.data, image.cols, image.rows, static_cast<int>(image.step), QImage::Format_RGB888);

    QPainter painter(&qimg);

    // 2. 设置中文字体 (优先使用文泉驿或思源黑体，如果没有则使用系统默认)
    QFont font = painter.font();
    font.setPixelSize(30);  // 设置字体大小
    font.setBold(true);     // 加粗
    // font.setFamily("WenQuanYi Micro Hei"); // 如果板子上有特定字体可取消注释
    painter.setFont(font);

    // 3. 设置颜色 (补偿 BGR -> RGB 的通道错位)
    // OpenCV Scalar: (Blue, Green, Red)
    // QImage RGB888 Wrapper: Byte0=R, Byte1=G, Byte2=B
    // 实际内存: Byte0=B, Byte1=G, Byte2=R
    // 我们想把 Blue 写入 Byte0，Green 写入 Byte1，Red 写入 Byte2。
    // QPainter 的 QColor(r,g,b) 会把 r 写到 Byte0, g 写到 Byte1, b 写到 Byte2。
    // 所以 QColor 应该填 (Scalar[0], Scalar[1], Scalar[2])
    painter.setPen(QColor((int)color[0], (int)color[1], (int)color[2]));

    // 4. 绘制文字 (需转换为 QString)
    painter.drawText(pos.x, pos.y, QString::fromUtf8(text.c_str()));
    painter.end();
}

// ==========================================
// 类实现
// ==========================================

OCRProcessor::OCRProcessor() {
    initInner();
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

void OCRProcessor::initInner()
{
    int ret = init_ppocr_det_model(DET_MODEL_PATH.data(), &m_rknn_det_ctx);
    if (ret != 0) qDebug() << "Init DET failed";

    ret = init_ppocr_rec_model(REC_MODEL_PATH.data(), &m_rknn_rec_ctx);
    if (ret != 0) qDebug() << "Init REC failed";

    is_initialized = true;
}

// 辅助函数：识别单个小图 (性能优化版)
std::string OCRProcessor::recognizeSingleBox(cv::Mat& crop_img)
{
    if (crop_img.empty()) return "";

    image_buffer_t src_image;
    ppocr_rec_result results;

    mapMat(crop_img, &src_image);
    int ret = inference_ppocr_rec_model(&m_rknn_rec_ctx, &src_image, &results);

    float score_normal = (ret == 0) ? results.score : 0.0f;
    std::string text_normal = (ret == 0) ? std::string(results.str) : "";

    // Fast-Return
    if (score_normal > 0.8) {
        if (score_normal > 0.5) {
             return text_normal;
        }
        return "";
    }

    // 尝试 180 度
    cv::Mat img_180;
    cv::rotate(crop_img, img_180, cv::ROTATE_180);

    image_buffer_t src_image_180;
    ppocr_rec_result results_180;
    mapMat(img_180, &src_image_180);

    ret = inference_ppocr_rec_model(&m_rknn_rec_ctx, &src_image_180, &results_180);

    float score_180 = (ret == 0) ? results_180.score : 0.0f;
    std::string text_180 = (ret == 0) ? std::string(results_180.str) : "";

    std::string final_text;
    float final_score;

    if (score_180 > score_normal) {
        final_text = text_180;
        final_score = score_180;
    } else {
        final_text = text_normal;
        final_score = score_normal;
    }

    if (final_score > 0.5) {
        return final_text;
    }

    return "";
}

void OCRProcessor::processDet(cv::Mat& frame)
{
    // =========================================================
    // 性能策略: Interval = 5 (牺牲实时性换取流畅度)
    // =========================================================
    struct CachedResult {
        std::vector<cv::Point> contours;
        std::string text;
    };

    static std::vector<CachedResult> g_last_results;
    static int g_frame_count = 0;
    // 建议设置为 5。如果 Rec 耗时 180ms，5 帧意味着 1帧处理+4帧快速通过，平均帧率约 15fps。
    const int DETECT_INTERVAL = 5;

    bool do_inference = (g_frame_count % DETECT_INTERVAL == 0);
    g_frame_count++;

    // ----------------------------------------------------
    // 缓存帧绘制 (跳过的帧)
    // ----------------------------------------------------
    if (!do_inference && !g_last_results.empty()) {
        for (const auto& item : g_last_results) {
            std::vector<std::vector<cv::Point>> contours_vec;
            contours_vec.push_back(item.contours);
            cv::polylines(frame, contours_vec, true, cv::Scalar(0, 255, 0), 2);
            if (!item.text.empty()) {
                // 修改：使用 Qt 绘制中文
                drawChineseText(frame, item.text, item.contours[0], cv::Scalar(0, 0, 255));
            }
        }
        return;
    }

    if (do_inference) {
        g_last_results.clear();
    }

    image_buffer_t src_image {};
    mapMat(frame, &src_image);

    ppocr_det_result results;
    ppocr_det_postprocess_params params;
    params.threshold = m_threshold;
    params.box_threshold = m_box_threshold;
    params.use_dilate = USE_DILATION;
    params.db_score_mode = const_cast<char*>(m_score_mode.c_str());
    params.db_box_type = DB_BOX_TYPE;
    params.db_unclip_ratio = DB_UNCLIP_RATIO;

    auto ret = inference_ppocr_det_model(&m_rknn_det_ctx, &src_image, &params, &results);
    if (ret != 0) {
        qDebug() << "inference_ppocr_det_model fail! ret=" << ret;
        return;
    }

    // =========================================================
    // 性能策略: Top-K 限制 (关键优化)
    // =========================================================

    const int MAX_REC_PER_FRAME = 2; // 每帧最多识别 2 个框

    struct BoxInfo {
        int index;
        float area;
    };
    std::vector<BoxInfo> boxes;

    for (int i = 0; i < results.count; ++i) {
        int w = std::abs(results.box[i].right_top.x - results.box[i].left_top.x);
        int h = std::abs(results.box[i].left_bottom.y - results.box[i].left_top.y);
        // 过滤小框
        if (w < 10 || h < 10) continue;

        boxes.push_back({i, (float)(w * h)});
    }

    std::sort(boxes.begin(), boxes.end(), [](const BoxInfo& a, const BoxInfo& b) {
        return a.area > b.area;
    });

    int process_count = std::min((int)boxes.size(), MAX_REC_PER_FRAME);

    // 1. 先把所有框都画出来(绿框)
    for (int i = 0; i < results.count; ++i) {
        std::vector<cv::Point> points;
        points.emplace_back(results.box[i].left_top.x,     results.box[i].left_top.y);
        points.emplace_back(results.box[i].right_top.x,    results.box[i].right_top.y);
        points.emplace_back(results.box[i].right_bottom.x, results.box[i].right_bottom.y);
        points.emplace_back(results.box[i].left_bottom.x,  results.box[i].left_bottom.y);

        std::vector<std::vector<cv::Point>> contours;
        contours.push_back(points);
        cv::polylines(frame, contours, true, cv::Scalar(0, 255, 0), 2);
    }

    // 2. 只对 Top-K 进行识别耗时操作
    for (int k = 0; k < process_count; ++k) {
        int idx = boxes[k].index;

        cv::Mat text_crop = get_rotate_crop_image(frame, results.box[idx]);
        std::string text_result = recognizeSingleBox(text_crop);

        std::vector<cv::Point> points;
        points.emplace_back(results.box[idx].left_top.x,     results.box[idx].left_top.y);
        points.emplace_back(results.box[idx].right_top.x,    results.box[idx].right_top.y);
        points.emplace_back(results.box[idx].right_bottom.x, results.box[idx].right_bottom.y);
        points.emplace_back(results.box[idx].left_bottom.x,  results.box[idx].left_bottom.y);

        if (!text_result.empty()) {
             // 修改：使用 Qt 绘制中文
             drawChineseText(frame, text_result, points[0], cv::Scalar(0, 0, 255));

             CachedResult cached_item;
             cached_item.contours = points;
             cached_item.text = text_result;
             g_last_results.push_back(cached_item);
        }
    }
}