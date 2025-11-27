//
// Created by root on 11/25/25.
//

#include "../include/VideoWorker.h"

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

void VideoWorker::setWorkMode(const int mode)
{
    qDebug() << "lock before";
    QMutexLocker locker(&m_processorMutex);

    switch (mode) {
        case 1:
            qDebug() << "Switching to Face Detection Mode (Loading NPU...)";
            m_processor = std::make_unique<FaceProcessor>();
            break;
        case 2:
            qDebug() << "Switching to OCR Mode";
            m_processor = std::make_unique<OCRProcessor>();
            break;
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

    cv::Mat bgrFrame; // 只需要这一个
    m_fpsTimer.start();
    m_frameCount = 0;
    while (m_running) {
        if (m_driver->getFrame(&ptr, &size, &index)) {
            cv::Mat nv12Frame(m_driver->getHeight() * 3 / 2, m_driver->getWidth(), CV_8UC1, ptr);

            // 1. 只做一次转换：NV12 -> BGR
            cv::cvtColor(nv12Frame, bgrFrame, cv::COLOR_YUV2BGR_NV12);

            // 前置处理
            {
                QMutexLocker locker(&m_processorMutex);
                if (m_processor) {
                    m_processor->process(bgrFrame);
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
            cv::putText(bgrFrame, fpsText, cv::Point(20, 40),
                        cv::FONT_HERSHEY_SIMPLEX, 1.0, cv::Scalar(0, 0, 0), 4);
            // 再画绿色的文字
            cv::putText(bgrFrame, fpsText, cv::Point(20, 40),
                        cv::FONT_HERSHEY_SIMPLEX, 1.0, cv::Scalar(0, 255, 0), 2);
            // 2. 处理报警
            handleAlarm(bgrFrame);

            // 3. 直接用 BGR 构造 QImage
            // 技巧：告诉 Qt 这是 RGB888，但实际上喂给它 BGR 数据。
            // 结果：显示的颜色红蓝反转。
            // 修正：如果你的 Qt 支持 QImage::Format_BGR888，直接用这个格式，颜色就对了！
            // 如果不支持，先凑合看反色，或者在 Shader 里交换 RB，比 CPU 转换快得多。
            QImage img(static_cast<const uchar*>(bgrFrame.data),
                    bgrFrame.cols,
                    bgrFrame.rows,
                    bgrFrame.step,
                    QImage::Format_BGR888); // <-- 重点：查看你的 Qt 是否支持此格式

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