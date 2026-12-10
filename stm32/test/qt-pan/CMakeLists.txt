# 平面轮盘模拟测试台 (Qt6 Widgets, 主机侧, 与固件构建完全独立)
#   cmake -S test/qt-pan -B test/qt-pan/build -G Ninja
#   cmake --build test/qt-pan/build
#   ./test/qt-pan/build/wheel_panel --selftest
cmake_minimum_required(VERSION 3.20)
project(wheel_panel LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

add_executable(wheel_panel wheel_panel.cpp)

# CSV 输出目录与 test_calc_dataset 读取路径保持一致
target_compile_definitions(wheel_panel PRIVATE
    PAN_RECORDS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../python-pan/records")

target_link_libraries(wheel_panel PRIVATE Qt6::Widgets)

enable_testing()
add_test(NAME wheel_panel_selftest COMMAND wheel_panel --selftest)
