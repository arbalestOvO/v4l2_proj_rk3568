# 声明系统名称和架构
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

# --- 根据你的截图配置编译器路径 ---
set(tools_path "/opt/atk-dlrk3568-5_10_sdk-toolchain/bin")
set(CMAKE_C_COMPILER "${tools_path}/aarch64-buildroot-linux-gnu-gcc")
set(CMAKE_CXX_COMPILER "${tools_path}/aarch64-buildroot-linux-gnu-g++")

# --- 配置 Sysroot (根文件系统) ---
# 根据你的 Qt 路径推断，sysroot 应该在这里，如果报错请确认该目录是否存在
set(CMAKE_SYSROOT "/root/rk3568_sysroot")

# --- 告诉 CMake 你的 Qt 库在哪 ---
# 这是根据你截图里的 "qmake path" 推导出的 prefix path
set(CMAKE_PREFIX_PATH "/root/rk3568_sysroot/usr/local/qt5.15.2-rk3568-gles")

# --- 交叉编译查找规则 ---
# 找程序时（如 qmake）不在 sysroot 找
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
# 找库和头文件时，只在 sysroot 和指定路径找
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
