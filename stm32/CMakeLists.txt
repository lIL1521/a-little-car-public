# ─────────────────────────────────────────────────────────────────────────────
# CMake 构建（复用 PlatformIO 已安装的工具链与框架包，绝对路径引用）
# 仅新增本文件，不修改任何依赖代码。
#
# 固件(交叉编译):
#   cmake -S . -B build -G Ninja
#   cmake --build build
#   产物: build/firmware.elf / firmware.bin / firmware.map
#
# 主机侧 Unity 单元测试(对应 pio test -e native):
#   cmake -S . -B build-test -G Ninja -DBUILD_TESTS=ON
#   cmake --build build-test && ctest --test-dir build-test --output-on-failure
# 注: 一个构建目录只能一个编译器，测试需单独目录(主机 gcc 与 arm-none-eabi-gcc 不可混用)
# ─────────────────────────────────────────────────────────────────────────────
cmake_minimum_required(VERSION 3.20)

option(BUILD_TESTS "构建主机侧 Unity 单元测试(不编译固件)" OFF)

# ── 依赖来源：PlatformIO 包 ──────────────────────────────────────────────────
set(PIO_HOME "$ENV{HOME}/.platformio" CACHE PATH "PlatformIO 根目录")
set(TOOLCHAIN_BIN "${PIO_HOME}/packages/toolchain-gccarmnoneeabi/bin")
set(FW_DIR        "${PIO_HOME}/packages/framework-arduinoststm32")
set(CMSIS_DIR     "${PIO_HOME}/packages/framework-cmsis/CMSIS")
set(CMSIS_DSP_DIR "${PIO_HOME}/packages/framework-cmsis-dsp")
set(VARIANT_DIR   "${FW_DIR}/variants/STM32F4xx/F407V(E-G)T_F417V(E-G)T")

if(NOT BUILD_TESTS)
foreach(dep
    "${TOOLCHAIN_BIN}/arm-none-eabi-gcc"
    "${FW_DIR}/cores/arduino"
    "${CMSIS_DIR}/Core/Include"
    "${VARIANT_DIR}/ldscript.ld")
  if(NOT EXISTS "${dep}")
    message(FATAL_ERROR "缺少依赖(请先 pio pkg install): ${dep}")
  endif()
endforeach()

# ── 交叉编译设置（必须在 project() 之前）─────────────────────────────────────
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR cortex-m4)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_C_COMPILER   "${TOOLCHAIN_BIN}/arm-none-eabi-gcc"     CACHE FILEPATH "")
set(CMAKE_CXX_COMPILER "${TOOLCHAIN_BIN}/arm-none-eabi-g++"     CACHE FILEPATH "")
set(CMAKE_ASM_COMPILER "${TOOLCHAIN_BIN}/arm-none-eabi-gcc"     CACHE FILEPATH "")
set(CMAKE_OBJCOPY      "${TOOLCHAIN_BIN}/arm-none-eabi-objcopy" CACHE FILEPATH "")
set(CMAKE_SIZE         "${TOOLCHAIN_BIN}/arm-none-eabi-size"    CACHE FILEPATH "")
endif()

project(a_little_car C CXX ASM)

if(NOT BUILD_TESTS)

# ── 编译/链接参数（对应 platformio.ini + Arduino_Core_STM32 构建脚本）───────
set(MCU_FLAGS -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard)

set(APP_DEFINES
  STM32F407xx STM32F4 STM32F4xx
  ARDUINO_STM32GenericF407VET6 ARDUINO_GENERIC_F407VETX
  "BOARD_NAME=\"GENERIC_F407VETX\""
  "VARIANT_H=\"variant_generic.h\""
  ARDUINO=10808 ARDUINO_ARCH_STM32 NDEBUG
  USBCON USBD_USE_CDC USBD_IRQ_PRIO=5 CUSTOM_USBD_PID=0x5720
  MSC_EPIN_ADDR=0x82 SDMMC_DATATIMEOUT=0x00FFFFFFU
  HAL_UART_MODULE_ENABLED HAL_PCD_MODULE_ENABLED
  USE_HAL_DRIVER USE_FULL_LL_DRIVER VECT_TAB_OFFSET=0x0
  PLATFORMIO=60200
)

set(APP_INCLUDES
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/include/usb"
  "${CMAKE_CURRENT_SOURCE_DIR}/include/FATFS"
  "${CMAKE_CURRENT_SOURCE_DIR}/include/FreeRTOS"
  "${CMAKE_CURRENT_SOURCE_DIR}/lib/FreeRTOS/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/lib/FreeRTOS/portable/GCC/ARM_CM4F"
  "${CMAKE_CURRENT_SOURCE_DIR}/lib/FATFS/source"
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${FW_DIR}/cores/arduino"
  "${FW_DIR}/cores/arduino/avr"
  "${FW_DIR}/cores/arduino/stm32"
  "${FW_DIR}/libraries/SrcWrapper/inc"
  "${FW_DIR}/libraries/SrcWrapper/inc/LL"
  "${FW_DIR}/libraries/USBDevice/inc"
  "${FW_DIR}/libraries/VirtIO/inc"
  "${FW_DIR}/libraries/EEPROM/src"
  "${FW_DIR}/system/Drivers/STM32F4xx_HAL_Driver/Inc"
  "${FW_DIR}/system/Drivers/STM32F4xx_HAL_Driver/Src"
  "${FW_DIR}/system/STM32F4xx"
  "${FW_DIR}/system/Middlewares/ST/STM32_USB_Device_Library/Core/Inc"
  "${FW_DIR}/system/Middlewares/ST/STM32_USB_Device_Library/Core/Src"
  "${FW_DIR}/system/Middlewares/OpenAMP"
  "${FW_DIR}/system/Middlewares/OpenAMP/open-amp/lib/include"
  "${FW_DIR}/system/Middlewares/OpenAMP/libmetal/lib/include"
  "${FW_DIR}/system/Middlewares/OpenAMP/virtual_driver"
  "${CMSIS_DIR}/Core/Include"
  "${FW_DIR}/system/Drivers/CMSIS/Device/ST/STM32F4xx/Include"
  "${FW_DIR}/system/Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/gcc"
  "${CMSIS_DSP_DIR}/Include"
  "${CMSIS_DSP_DIR}/PrivateInclude"
  "${VARIANT_DIR}"
)

set(CFLAGS_EXTRA   -std=gnu17)
set(CXXFLAGS_EXTRA -std=gnu++17 -fno-threadsafe-statics -fno-rtti -fno-exceptions -fno-use-cxa-atexit)
set(CCFLAGS_EXTRA
  -Os -ffunction-sections -fdata-sections -nostdlib
  --param max-inline-insns-single=500)

# ── 源文件（与 PlatformIO 实际参与构建集合一致）─────────────────────────────
file(GLOB_RECURSE PROJECT_SRC CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/*.S")
list(REMOVE_ITEM PROJECT_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src/fuction/calculate/csv_replay.c")

# FreeRTOS: 内核 + GCC/ARM_CM4F 端口层 + heap_4
file(GLOB FREERTOS_SRC CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/lib/FreeRTOS/*.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/lib/FreeRTOS/portable/GCC/ARM_CM4F/*.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/lib/FreeRTOS/portable/MemMang/heap_4.c")

file(GLOB FATFS_SRC CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/lib/FATFS/source/*.c")

# Arduino 框架（cores / SrcWrapper / USBDevice / EEPROM / variant）
# 注意: cores/arduino 下有 avr、stm32 子目录，SrcWrapper/src 下有 HAL、LL、stm32 子目录，
# 必须递归收集才能得到与 PlatformIO 相同的源集合。
file(GLOB_RECURSE FW_CORE_SRC CONFIGURE_DEPENDS
  "${FW_DIR}/cores/arduino/*.c" "${FW_DIR}/cores/arduino/*.cpp" "${FW_DIR}/cores/arduino/*.S")
file(GLOB_RECURSE FW_SRCWRAPPER_SRC CONFIGURE_DEPENDS
  "${FW_DIR}/libraries/SrcWrapper/src/*.c" "${FW_DIR}/libraries/SrcWrapper/src/*.cpp"
  "${FW_DIR}/libraries/SrcWrapper/src/*.S")
file(GLOB_RECURSE FW_USB_SRC CONFIGURE_DEPENDS
  "${FW_DIR}/libraries/USBDevice/*.c" "${FW_DIR}/libraries/USBDevice/*.cpp"
  "${FW_DIR}/libraries/USBDevice/*.S")
file(GLOB_RECURSE FW_EEPROM_SRC CONFIGURE_DEPENDS "${FW_DIR}/libraries/EEPROM/src/*.c")
file(GLOB FW_VARIANT_SRC CONFIGURE_DEPENDS "${VARIANT_DIR}/*.c" "${VARIANT_DIR}/*.cpp")

# ── 目标 ────────────────────────────────────────────────────────────────────
add_executable(firmware
  ${PROJECT_SRC} ${FREERTOS_SRC} ${FATFS_SRC}
  ${FW_CORE_SRC} ${FW_SRCWRAPPER_SRC} ${FW_USB_SRC} ${FW_EEPROM_SRC} ${FW_VARIANT_SRC})

set_target_properties(firmware PROPERTIES OUTPUT_NAME "firmware" SUFFIX ".elf")

target_compile_definitions(firmware PRIVATE ${APP_DEFINES})
target_include_directories(firmware PRIVATE ${APP_INCLUDES})

target_compile_options(firmware PRIVATE
  $<$<COMPILE_LANGUAGE:C>:${MCU_FLAGS};${CFLAGS_EXTRA};${CCFLAGS_EXTRA}>
  $<$<COMPILE_LANGUAGE:CXX>:${MCU_FLAGS};${CXXFLAGS_EXTRA};${CCFLAGS_EXTRA}>
  $<$<COMPILE_LANGUAGE:ASM>:${MCU_FLAGS}>)

target_link_options(firmware PRIVATE
  ${MCU_FLAGS}
  -Os
  --specs=nano.specs
  -Wl,--gc-sections,--relax
  -Wl,--check-sections
  -Wl,--entry=Reset_Handler
  -Wl,--unresolved-symbols=report-all
  -Wl,--warn-common
  -Wl,--defsym=LD_MAX_SIZE=514288
  -Wl,--defsym=LD_MAX_DATA_SIZE=131072
  -Wl,--defsym=LD_FLASH_OFFSET=0x0
  "-Wl,-Map=${CMAKE_BINARY_DIR}/firmware.map"
  "-Wl,--default-script=${VARIANT_DIR}/ldscript.ld"
  -T "${FW_DIR}/system/ldscript.ld")

target_link_libraries(firmware PRIVATE
  -Wl,--start-group c m gcc stdc++ -Wl,--end-group)

set_target_properties(firmware PROPERTIES
  LINK_DEPENDS "${FW_DIR}/system/ldscript.ld;${VARIANT_DIR}/ldscript.ld")

add_custom_command(TARGET firmware POST_BUILD
  COMMAND "${CMAKE_OBJCOPY}" -O binary "$<TARGET_FILE:firmware>" "${CMAKE_BINARY_DIR}/firmware.bin"
  COMMAND "${CMAKE_SIZE}" "$<TARGET_FILE:firmware>"
  COMMENT "生成 firmware.bin")

else()

# ═══ 主机侧 Unity 单元测试（对应 platformio.ini [env:native]）═══════════════
# Unity 来自 pio 为 native 环境安装的库(绝对路径引用，不下载、不改动)
set(UNITY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.pio/libdeps/native/Unity/src"
    CACHE PATH "Unity 源码目录(先跑一次 pio test -e native 或手填)")
if(NOT EXISTS "${UNITY_DIR}/unity.c")
  message(FATAL_ERROR "缺少 Unity: ${UNITY_DIR}\n请先运行 pio test -e native，或 -DUNITY_DIR=<路径>")
endif()

enable_testing()

# 与 [env:native] build_src_filter 一致：只编译纯计算模块，不碰 HAL/Arduino/FreeRTOS
set(NATIVE_SRC
  "${CMAKE_CURRENT_SOURCE_DIR}/src/fuction/calculate/battery_calc.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/fuction/calculate/motion_calc.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/fuction/calculate/pid_calc.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/fuction/calculate/attitude_calc.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/fuction/calculate/geo_calc.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/fuction/calculate/vehicle_model.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/fuction/calculate/abs_brake.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/fuction/calculate/stability_calc.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/fuction/calculate/wheel_speed_calc.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/fuction/calculate/hall/hall_speed_calc.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/fuction/calculate/speed_pi_calc.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/fuction/calculate/csv_replay.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/fuction/control/motion/cmd_motion_control.c")

# 与 [env:native] build_flags 一致
set(NATIVE_DEFINES
  CALC_HOST_TEST=1
  OPEN_CALC_ABS=1
  OPEN_CALC_STABILITY=1
  "PIO_PROJECT_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}\"")
set(NATIVE_INCLUDES
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/fuction/control/motion"
  "${UNITY_DIR}")

# test/test_calc_*/test_main.cpp 每个目录一个可执行文件 + 一个 CTest 用例
file(GLOB TEST_MAINS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/test/test_calc_*/test_main.cpp")
foreach(main_src ${TEST_MAINS})
  get_filename_component(test_name "${main_src}" DIRECTORY)
  get_filename_component(test_name "${test_name}" NAME)

  add_executable(${test_name} "${main_src}" ${NATIVE_SRC} "${UNITY_DIR}/unity.c")
  target_include_directories(${test_name} PRIVATE ${NATIVE_INCLUDES})
  target_compile_definitions(${test_name} PRIVATE ${NATIVE_DEFINES})
  add_test(NAME ${test_name} COMMAND ${test_name})
endforeach()

endif()
