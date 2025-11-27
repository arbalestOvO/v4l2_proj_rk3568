//
// Created by root on 11/24/25.
//

#ifndef RK3568_APP_V4L2DRIVER_H
#define RK3568_APP_V4L2DRIVER_H

#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

class V4L2Driver {
public:
    struct Buffer {
        void *start = nullptr;
        size_t length = 0;
    };

    explicit V4L2Driver(std::string devName = "/dev/video0", int w = 640, int h = 480)
        : m_deviceName(std::move(devName)), m_width(w), m_height(h), m_fd(-1) {}

    ~V4L2Driver();

    V4L2Driver(const V4L2Driver&) = delete;
    V4L2Driver& operator=(const V4L2Driver&) = delete;

    bool openDevice();
    bool initDevice();
    bool startCapturing()const;
    bool stopCapturing()const;
    bool getFrame(void **ptr, size_t *size, uint32_t *index)const;
    bool queueFrame(int index)const;
    void closeDevice();
    [[nodiscard]] uint32_t getWidth() const { return m_width; }
    [[nodiscard]] uint32_t getHeight() const { return m_height; }

private:
    std::string m_deviceName;
    uint32_t m_width, m_height;
    int m_fd;
    std::vector<Buffer> m_buffers;
    int x_ioctl(int request, void *arg) const;
    bool initMmap();
};


#endif //RK3568_APP_V4L2DRIVER_H