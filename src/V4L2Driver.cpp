//
// Created by root on 11/24/25.
//

#include "../include/V4L2Driver.h"
#include <fcntl.h>
#include <linux/videodev2.h>
#include <sys/mman.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include "QDebug"

V4L2Driver::~V4L2Driver(){
    closeDevice();
}

bool V4L2Driver::openDevice() {
    m_fd = open(m_deviceName.c_str(), O_RDWR | O_NONBLOCK, 0);
    if (m_fd == -1) {
        qDebug() << "Cannot open device:" << m_deviceName.c_str() << strerror(errno);
        return false;
    }
    return true;
}

bool V4L2Driver::initDevice() {
    v4l2_capability cap{};
    if (x_ioctl(VIDIOC_QUERYCAP, &cap) == -1) {
        qCritical() << "Cannot query capability:" << strerror(errno);
        return false;
    }
    qDebug() << "Device capabilities hex:" << QString::number(cap.capabilities, 16);
    bool isCapture = (cap.capabilities & V4L2_CAP_VIDEO_CAPTURE) ||
                     (cap.capabilities & V4L2_CAP_VIDEO_CAPTURE_MPLANE);
    if (!isCapture) {
        qCritical() << "Cannot get capture:" << strerror(errno);
        return false;
    }

    v4l2_format fmt{};
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    fmt.fmt.pix_mp.width = m_width;
    fmt.fmt.pix_mp.height = m_height;
    fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;

    fmt.fmt.pix_mp.field = V4L2_FIELD_NONE;
    fmt.fmt.pix_mp.num_planes = 1;

    if (x_ioctl(VIDIOC_S_FMT, &fmt) == -1) {
        qCritical() << "Cannot set capture format:" << strerror(errno);
        qCritical() << "Tried to set:" << m_width << "x" << m_height << "Type:" << fmt.type;
        return false;
    }

    m_width = fmt.fmt.pix_mp.width;
    m_height = fmt.fmt.pix_mp.height;

    v4l2_streamparm parm;
    parm.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    parm.parm.capture.timeperframe.numerator = 1;
    parm.parm.capture.timeperframe.denominator = 30; // 设置 30fps
    if (x_ioctl(VIDIOC_S_PARM, &parm) == -1) {
        qWarning() << "Cannot VIDIOC_S_PARM:" << strerror(errno);
    }

    v4l2_streamparm streamparm {};
    streamparm.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    if (x_ioctl(VIDIOC_G_PARM, &streamparm) == -1) {
        qWarning() << "Cannot VIDIOC_G_PARM:" << strerror(errno);
    }
    v4l2_fract *tpf = &streamparm.parm.capture.timeperframe;
    qDebug() << "denominator: " << tpf->denominator << "numerator: " << tpf->numerator;
    return initMmap();
}

bool V4L2Driver::startCapturing()const {
    // 遍历所有缓冲区，将它们放入驱动的采集队列 (Queue)
    for (size_t i = 0; i < m_buffers.size(); ++i) {
        v4l2_plane planes[1] {};
        v4l2_buffer buf{}; // 零初始化
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        buf.memory = V4L2_MEMORY_MMAP;
        // static_cast: 安全的类型转换，将 size_t 转为 __u32
        buf.index = static_cast<__u32>(i);
        buf.m.planes = planes;
        buf.length = 1;
        // VIDIOC_QBUF: 将空缓冲区交给内核填充数据
        if (x_ioctl(VIDIOC_QBUF, &buf) == -1) return false;
    }
    v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    return x_ioctl(VIDIOC_STREAMON, &type) != -1;
}

bool V4L2Driver::stopCapturing()const {
    v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    return x_ioctl(VIDIOC_STREAMOFF, &type) != -1;
}

bool V4L2Driver::getFrame(void** ptr, size_t* size, uint32_t* index)const {
    // 1. 使用 select 等待数据可读
    // 这能有效避免 DQBUF 阻塞过久，或者在无数据时占用 CPU
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(m_fd, &fds);

    struct timeval tv;
    tv.tv_sec = 2;  // 超时时间 2秒
    tv.tv_usec = 0;

    int r = select(m_fd + 1, &fds, nullptr, nullptr, &tv);
    if (r == -1) {
        if (errno == EINTR) return false; // 被信号中断
        qWarning() << "select error:" << strerror(errno);
        return false;
    }
    if (r == 0) {
        qWarning() << "select timeout (camera stuck?)";
        return false;
    }

    // 2. 数据已就绪，安全执行 DQBUF
    struct v4l2_plane planes[1] {};

    v4l2_buffer buf{};
    memset(&buf, 0, sizeof(buf));

    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    buf.memory = V4L2_MEMORY_MMAP;

    buf.m.planes = planes;
    buf.length = 1;

    if (x_ioctl(VIDIOC_DQBUF, &buf) == -1) {
        if (errno == EAGAIN) return false;
        qWarning() << "VIDIOC_DQBUF failed:" << strerror(errno);
        return false;
    }

    if (buf.index >= m_buffers.size()) return false;

    *ptr = m_buffers[buf.index].start;
    *size = planes[0].bytesused;
    *index = buf.index;

    return true;
}

bool V4L2Driver::queueFrame(const int index)const {
    v4l2_buffer buf{};
    v4l2_plane planes[1] {};
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    buf.memory = V4L2_MEMORY_MMAP;
    buf.index = static_cast<__u32>(index);
    buf.m.planes = planes;
    buf.length = 1;

    // VIDIOC_QBUF: 重新入队
    return x_ioctl(VIDIOC_QBUF, &buf) != -1;
}

void V4L2Driver::closeDevice() {
    // 先停止采集流
    (void)stopCapturing();

    for (const auto& [start, length] : m_buffers) {
        // 检查指针有效性
        if (start != nullptr && start != MAP_FAILED) {
            // munmap: 解除内存映射
            munmap(start, length);
        }
    }
    m_buffers.clear();

    // 关闭文件描述符
    if (m_fd != -1) {
        close(m_fd);
        m_fd = -1;
    }
}

int V4L2Driver::x_ioctl(const int request, void* arg) const {
    int r;
    do { r = ioctl(m_fd, request, arg); }
    while (r == -1 && errno == EINTR);
    return r;
}

bool V4L2Driver::initMmap() {
    // 1. 申请内核缓冲区 (REQBUFS)
    v4l2_requestbuffers req{};
    req.count = 4; // 申请 4 个缓冲区 (环形队列)
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    req.memory = V4L2_MEMORY_MMAP; // 指定使用 mmap 方式

    if (x_ioctl(VIDIOC_REQBUFS, &req) == -1) {
        qCritical() << "device not support VIDIOC_REQBUFS";
        return false;
    }

    // 假如内核给的缓冲区太少，无法工作
    if (req.count < 2) {
        qCritical() << "Device doesn't support multiple buffers";
        return false;
    }

    // std::vector 调整大小，预分配空间
    m_buffers.resize(req.count);

    // 2. 逐个映射缓冲区
    for (size_t i = 0; i < m_buffers.size(); ++i) {
        v4l2_plane planes[1] = {};
        v4l2_buffer buf{};
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = static_cast<__u32>(i);
        buf.length = 1;
        buf.m.planes = planes;

        // 查询每个缓冲区的信息 (主要是 offset 和 length)
        if (x_ioctl(VIDIOC_QUERYBUF, &buf) == -1) {
            qCritical() << "device not support VIDIOC_QUERYBUF";
            return false;
        }

        m_buffers[i].length = planes[0].length;

        // mmap 系统调用: 将文件描述符对应的内核内存映射到用户空间
        // PROT_READ | PROT_WRITE: 可读可写
        // MAP_SHARED: 共享映射 (修改会同步)
        m_buffers[i].start = mmap(nullptr, planes[0].length,
                                PROT_READ | PROT_WRITE, MAP_SHARED,
                                m_fd, planes[0].m.mem_offset);

        // 检查映射是否成功
        if (m_buffers[i].start == MAP_FAILED) {
            qCritical() << "Failed to map device memory";
            return false;
        }
    }
    return true;
}