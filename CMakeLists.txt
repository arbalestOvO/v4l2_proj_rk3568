cmake_minimum_required(VERSION 3.10)

# 1. 项目名称（你可以改成自己喜欢的名字）
project(RK3568_App LANGUAGES CXX)


if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    set(CMAKE_CXX_FLAGS_RELEASE "-O3 -DNDEBUG")
    set(CMAKE_C_FLAGS_RELEASE "-O3 -DNDEBUG")

    # 可选：针对 ARMv8-A (RK3568 CPU) 的特定优化 (根据实际情况开启)
    set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -march=armv8-a -mtune=cortex-a55")
endif()
message(STATUS "Build Type: ${CMAKE_BUILD_TYPE}")

# 2. 核心设置
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 开启 Qt 的自动化处理 (替代 QMake 的幕后工作)
set(CMAKE_AUTOMOC ON) # 处理信号槽 (moc)
set(CMAKE_AUTORCC ON) # 处理资源文件 (qrc)
set(CMAKE_AUTOUIC ON) # 处理 UI 文件 (uic)

# 3. 查找 Qt 库
# 对应 .pro 里的: QT += core gui widgets
find_package(Qt5 COMPONENTS Core Gui Widgets Network REQUIRED)


find_package(OpenCV REQUIRED)
find_library(RKNN_LIB
        NAMES rknnrt
        PATHS
        "${CMAKE_SOURCE_DIR}/lib"
        "${CMAKE_SOURCE_DIR}/3rdparty/rknn/lib"
        NO_DEFAULT_PATH # 如果找到了就停止，不去找系统默认路径
)
if (NOT RKNN_LIB)
    find_library(RKNN_LIB NAMES rknnrt)
endif()

if (NOT RKNN_LIB)
    message(WARNING "RKNN library (librknnrt.so) not found in ${CMAKE_SOURCE_DIR}/lib or system paths.")
    message(WARNING "NPU inference will fail to link.")
else()
    message(STATUS "RKNN library found: ${RKNN_LIB}")
endif()

find_library(RGA_LIB NAMES rga)

if (NOT RGA_LIB)
    message(WARNING "RKNN library (librga.so) not found in ${CMAKE_SOURCE_DIR}/lib or system paths.")
    message(WARNING "NPU inference will fail to link.")
else()
    message(STATUS "RKNN library found: ${RGA_LIB}")
endif()

find_library(SNDFILE_LIB NAMES sndfile)
if (NOT SNDFILE_LIB)
    message(WARNING "libsndfile not found! Audio features may fail.")
endif()

find_library(TURBOJPEG_LIB NAMES turbojpeg)
if (NOT TURBOJPEG_LIB)
    message(WARNING "libturbojpeg not found! JPEG features may fail.")
endif()

# 4. 添加可执行文件
# 对应 .pro 里的 SOURCES, HEADERS, FORMS, RESOURCES
add_executable(${PROJECT_NAME}
        main.cpp
        mainwindow.cpp
        src/topbarsignal.cpp
        include/mainwindow.h
        include/topbarsignal.h
        mainwindow.ui
        icons.qrc
        src/FileUtils.cpp
        include/FileUtils.h
        src/V4L2Driver.cpp
        include/V4L2Driver.h
        include/videoglwidget.h
        src/VideoWorker.cpp
        include/VideoWorker.h
        include/SecurityManager.h
        src/RemoteServer.cpp
        include/RemoteServer.h
        web.qrc
        include/processors/IImageProcessor.h
        src/processors/NormalProcessor.cpp
        include/processors/NormalProcessor.h
        src/processors/OCRProcessor.cpp
        include/processors/OCRProcessor.h
        src/processors/FaceProcessor.cpp
        include/processors/FaceProcessor.h
        src/model_zoo/audio_utils.cc
        src/model_zoo/file_utils.cc
        src/model_zoo/image_drawing.cc
        src/model_zoo/image_utils.cc
        src/model_zoo/postprocess.cc
        src/model_zoo/yolov10.cc
        include/profile_utils.h
        src/model_zoo/clipper.cc
        src/model_zoo/postprocess_det.cc
        src/model_zoo/postprocess_rec.cc
        src/model_zoo/ppocr_det.cc
        src/model_zoo/ppocr_rec.cc
)

include_directories(include include/model_zoo)

target_include_directories(${PROJECT_NAME} PRIVATE ${OpenCV_INCLUDE_DIRS})

# 5. 链接库
# 对应 .pro 里的库链接逻辑
target_link_libraries(${PROJECT_NAME} PRIVATE
    Qt5::Core
    Qt5::Gui
    Qt5::Widgets
    Qt5::Network
    ${OpenCV_LIBS}
    ${SNDFILE_LIB}
    ${TURBOJPEG_LIB}
)

if (RKNN_LIB)
    target_link_libraries(${PROJECT_NAME} PRIVATE ${RKNN_LIB})
endif()
if (RGA_LIB)
    target_link_libraries(${PROJECT_NAME} PRIVATE ${RGA_LIB})
endif()
