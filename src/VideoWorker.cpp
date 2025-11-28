//
// Created by root on 11/25/25.
//

#include "../include/VideoWorker.h"
#include "im2d_version.h"
#include "im2d_buffer.h"
#include "im2d_single.h"
#include "im2d_type.h"
#include "profile_utils.h"
#include "processors/FaceProcessor.h"
#include "processors/OCRProcessor.h"

#include <qdatetime.h>
#include <QDebug>
#include <QThread>
#include <QDir>


void VideoWorker::setup()
{
    m_driver = std::make_unique<V4L2Driver>();

    if (!m_driver->openDevice()) {
        qCritical() << "Failed to open device";
        return;
    }

    if (!m_driver->initDevice()) {
        qCritical() << "Failed to initialize device";
        return;
    }

    qDebug() << "VideoWorker: Setup complete";
}

void VideoWorker::startWork()
{
    if (m_running) return;

    if (!m_driver->startCapturing()) {
        qCritical() << "Failed to start capturing";
        return;
    }

    m_running = true;
    qDebug() << "VideoWorker: Started capturing";

    processLoop();
}

void VideoWorker::stopWork()
{
    if (!m_running) return;
    m_running = false;
    if (m_driver) {
        (void)m_driver->stopCapturing();
    }
    qDebug() << "VideoWorker: Stopped capturing";
}


std::map<std::string, std::string> parseQueryString(const std::string& url) {
    std::map<std::string, std::string> params;

    // 1. 找到 '?' 的位置
    size_t qPos = url.find('?');
    if (qPos == std::string::npos) return params; // 没有参数

    // 2. 截取 '?' 后面的内容
    std::string query = url.substr(qPos + 1);

    // 3. 按 '&' 分割
    std::stringstream ss(query);
    std::string segment;
    while (std::getline(ss, segment, '&')) {
        // 4. 按 '=' 分割键和值
        size_t eqPos = segment.find('=');
        if (eqPos != std::string::npos) {
            std::string key = segment.substr(0, eqPos);
            std::string value = segment.substr(eqPos + 1);
            params[key] = value;
        }
    }
    return params;
}

void VideoWorker::setWorkMode(const int mode, QString request)
{
    QMutexLocker locker(&m_processorMutex);

    switch (mode) {
        case 1:
            qDebug() << "Switching to Face Detection Mode (Loading NPU...)";
            m_processor = std::make_unique<FaceProcessor>();
            break;
        case 2: {
            qDebug() << "Switching to OCR Mode";
            auto params = parseQueryString(request.toStdString());
            std::string strBoxThresh = params["box_thresh"]; // "0.6"
            std::string strThresh = params["thresh"];         // "0.3"
            std::string mode = params["mode"];
            float boxThresh = 0.6f; // 默认值
            float thresh = 0.3f;    // 默认值
            try {
                if (!strBoxThresh.empty()) boxThresh = std::stof(strBoxThresh);
                if (!strThresh.empty()) thresh = std::stof(strThresh);
            } catch (...) {
                qDebug() << "invalid args";
            }
            m_processor = std::make_unique<OCRProcessor>(boxThresh, thresh, mode);
            qDebug() << "OCR param update: Box=" << boxThresh
                              << ", Thresh=" << thresh
                              << ", Mode=" << QString(mode.c_str());
            break;
        }
        case 0:
        default:
            qDebug() << "Switching to Normal Mode (Default)";
            m_processor = std::make_unique<NormalProcessor>();
            break;
    }
}

void VideoWorker::processLoop()
{
    void *ptr = nullptr;
    size_t size = 0;
    uint32_t index = 0;

    cv::Mat rgbFrame; // 只需要这一个
    m_fpsTimer.start();
    m_frameCount = 0;
    QElapsedTimer frameIntervalTimer;
    while (m_running) {
        if (m_driver->getFrame(&ptr, &size, &index)) {
            int w = m_driver->getWidth();
            int h = m_driver->getHeight();
            // 确保 rgbFrame 大小匹配
            if (rgbFrame.cols != w || rgbFrame.rows != h) {
                rgbFrame.create(h, w, CV_8UC3);
            }

            // ================== RGA 硬件转换 (核心优化) ==================
            // NV12 (V4L2) -> RGB888 (Qt/OpenCV)
            // 这一步替代了之前两次 cv::cvtColor，极快且不占 CPU
            rga_buffer_t src, dst;
            int ret;
            src = wrapbuffer_virtualaddr(ptr, w, h, RK_FORMAT_YCbCr_420_SP);
            dst = wrapbuffer_virtualaddr(rgbFrame.data, w, h, RK_FORMAT_RGB_888);
            ret = imcopy(src, dst);
            if (ret != IM_STATUS_SUCCESS) {
                qWarning() << "RGA conversion failed:" << ret;
                // 回退到 OpenCV 软解 (仅做兜底)
                cv::Mat nv12(h * 3 / 2, w, CV_8UC1, ptr);
                cv::cvtColor(nv12, rgbFrame, cv::COLOR_YUV2RGB_NV12);
            }
            // 前置处理
            {
                QMutexLocker locker(&m_processorMutex);
                if (m_processor) {
                    m_processor->process(rgbFrame);
                }
            }
            m_frameCount++;
            // 每经过 1000ms (1秒) 更新一次 FPS 数值，避免数字跳变太快看不清
            if (m_fpsTimer.elapsed() >= 1000) {
                qDebug() << "VideoWorker: count: " << m_frameCount;
                m_currentFps = m_frameCount * 1000.0 / m_fpsTimer.elapsed();
                m_fpsTimer.restart();
                m_frameCount = 0;
            }

            // --- [新增] 在左上角绘制 FPS ---
            std::string fpsText = "FPS: " + std::to_string(static_cast<int>(m_currentFps));

            // 为了文字清晰，先画一个黑色的描边(可选)
            cv::putText(rgbFrame, fpsText, cv::Point(20, 40),
                        cv::FONT_HERSHEY_SIMPLEX, 1.0, cv::Scalar(0, 0, 0), 4);
            // 再画绿色的文字
            cv::putText(rgbFrame, fpsText, cv::Point(20, 40),
                        cv::FONT_HERSHEY_SIMPLEX, 1.0, cv::Scalar(0, 255, 0), 2);
            // 2. 处理报警
            handleAlarm(rgbFrame);

            // 3. 直接用 BGR 构造 QImage
            // 技巧：告诉 Qt 这是 RGB888，但实际上喂给它 BGR 数据。
            // 结果：显示的颜色红蓝反转。
            // 修正：如果你的 Qt 支持 QImage::Format_BGR888，直接用这个格式，颜色就对了！
            // 如果不支持，先凑合看反色，或者在 Shader 里交换 RB，比 CPU 转换快得多。
            QImage img(static_cast<const uchar*>(rgbFrame.data),
                    rgbFrame.cols,
                    rgbFrame.rows,
                    rgbFrame.step,
                    QImage::Format_RGB888); // <-- 重点：查看你的 Qt 是否支持此格式

            emit frameReady(img.copy());
            if (!m_driver->queueFrame(static_cast<int>(index))) {
                qCritical() << "Failed to queue frame";
                stopWork();
                break;
            }
        } else {
            QThread::msleep(10);
        }
    }
}

void VideoWorker::handleAlarm(const cv::Mat& frame)
{
    // static int frameCounter = 0;
    // frameCounter++;
    //
    // if (frameCounter %  100 == 0) {
    //     const QString saveDir = "./captures";
    //     if (const QDir dir; !dir.exists(saveDir)) {
    //         if (!dir.mkpath(saveDir)) {
    //             qCritical() << "Failed to create directory";
    //             return;
    //         }
    //     }
    //
    //     const QString timestamp = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz");
    //     const QString fileName = QString("%1/alarm_%2.jpg").arg(saveDir, timestamp);
    //
    //     cv::imwrite(fileName.toStdString(), frame);
    //     const QString msg = QString("Motion Detected at %1").arg(timestamp);
    //     emit alarmTriggered(msg, fileName);
    // }
}