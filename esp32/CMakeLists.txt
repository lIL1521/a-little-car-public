# ─────────────────────────────────────────────────────────────────────────────
# ESP32 固件 CMake 构建（复用 PlatformIO 已安装的工具链 / 框架包 / 依赖库，
# 绝对路径引用；仅新增本文件，不复制、不修改任何依赖代码）
#
#   cmake -S . -B build_cmake -G Ninja
#   cmake --build build_cmake -j
#   产物: build_cmake/firmware.elf / firmware.bin / firmware.map
#
# 编译参数、宏、包含路径、链接库与 platformio.ini [env:esp32dev] 一致；
# 依赖库(.pio/libdeps/esp32dev)由一次 `pio run` 安装。
# ─────────────────────────────────────────────────────────────────────────────
cmake_minimum_required(VERSION 3.20)

# ── 依赖来源：PlatformIO 包 ──────────────────────────────────────────────────
set(PIO_HOME     "$ENV{HOME}/.platformio"                            CACHE PATH "PlatformIO 根目录")
set(PIO_PACKAGES "${PIO_HOME}/packages"                              CACHE PATH "PlatformIO 包目录")
set(ARDUINO_FW   "${PIO_PACKAGES}/framework-arduinoespressif32"      CACHE PATH "arduino-esp32 框架包")
set(ESP_SDK      "${ARDUINO_FW}/tools/sdk/esp32"                     CACHE PATH "包内预编译 ESP-IDF SDK")
set(PIO_LIBDEPS  "${CMAKE_CURRENT_LIST_DIR}/.pio/libdeps/esp32dev"   CACHE PATH "PlatformIO 依赖库")
set(ESPTOOL      "${PIO_PACKAGES}/tool-esptoolpy/esptool.py"         CACHE FILEPATH "esptool.py")
set(TOOLCHAIN_BIN "${PIO_PACKAGES}/toolchain-xtensa-esp32/bin")

foreach(dep "${TOOLCHAIN_BIN}/xtensa-esp32-elf-gcc" "${ARDUINO_FW}/cores/esp32" "${PIO_LIBDEPS}")
  if(NOT EXISTS "${dep}")
    message(FATAL_ERROR "缺少依赖(请先 pio pkg install / pio run): ${dep}")
  endif()
endforeach()

# ── 交叉编译设置（必须在 project() 之前）─────────────────────────────────────
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR xtensa)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_C_COMPILER   "${TOOLCHAIN_BIN}/xtensa-esp32-elf-gcc" CACHE FILEPATH "")
set(CMAKE_CXX_COMPILER "${TOOLCHAIN_BIN}/xtensa-esp32-elf-g++" CACHE FILEPATH "")

project(a_little_car C CXX)

# ── 编译参数（对应 platformio.ini build_flags + arduino-esp32 默认参数）──────
set(APP_DEFINES

  PLATFORMIO=60200
  ARDUINO_ESP32_DEV
  CONFIG_MDNS_MAX_INTERFACES=3
  CONFIG_MDNS_MAX_SERVICES=10
  CONFIG_MDNS_ACTION_QUEUE_LEN=16
  CONFIG_MDNS_SERVICE_ADD_TIMEOUT_MS=2000
  CONFIG_MDNS_TIMER_PERIOD_MS=100
  CONFIG_MDNS_TASK_STACK_SIZE=4096
  CONFIG_MDNS_TASK_PRIORITY=1
  "CONFIG_MDNS_TASK_AFFINITY=0x0"
  CONFIG_MDNS_PREDEF_NETIF_STA=1
  CONFIG_MDNS_PREDEF_NETIF_AP=1
  CONFIG_LWIP_IPV4=1
  CORE_DEBUG_LEVEL=3
  HAVE_CONFIG_H
  "MBEDTLS_CONFIG_FILE=\"mbedtls/esp_config.h\""
  UNITY_INCLUDE_CONFIG_H
  WITH_POSIX
  _GNU_SOURCE
  "IDF_VER=\"v4.4.7-dirty\""
  ESP_PLATFORM
  _POSIX_READER_WRITER_LOCKS
  ARDUINO_ARCH_ESP32
  ESP32
  F_CPU=240000000L
  ARDUINO=10812
  "ARDUINO_VARIANT=\"esp32\""
  "ARDUINO_BOARD=\"Espressif ESP32 Dev Module\""
  ARDUINO_PARTITION_huge_app
  ARDUINO_CORE_BUILD
)

# 与 PlatformIO 生成的 -I 列表一致（顺序敏感：lib/mqtt/include 必须早于框架旧版 mqtt 头）
set(APP_INCLUDES
  ${CMAKE_SOURCE_DIR}/src
  ${ARDUINO_FW}/libraries/Preferences/src
  ${ARDUINO_FW}/libraries/WiFi/src
  ${CMAKE_SOURCE_DIR}/lib/mdns
  ${CMAKE_SOURCE_DIR}/lib/mqtt
  ${PIO_LIBDEPS}/PubSubClient/src
  ${PIO_LIBDEPS}/ArduinoJson/src
  ${PIO_LIBDEPS}/NimBLE-Arduino/src
  "${PIO_LIBDEPS}/Adafruit SSD1306"
  "${PIO_LIBDEPS}/Adafruit GFX Library"
  "${PIO_LIBDEPS}/Adafruit BusIO"
  ${ARDUINO_FW}/libraries/SPI/src
  ${ARDUINO_FW}/libraries/Wire/src
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/lib/mqtt/include
  ${CMAKE_SOURCE_DIR}/lib/mqtt/lib/include
  ${CMAKE_SOURCE_DIR}/lib/mqtt/lib/mqtt_utils/include
  ${CMAKE_SOURCE_DIR}/lib/mdns/include
  ${CMAKE_SOURCE_DIR}/lib/mdns/private_include
  ${CMAKE_SOURCE_DIR}/lib/net_connect/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/newlib/platform_include
  ${ARDUINO_FW}/tools/sdk/esp32/include/freertos/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/freertos/include/esp_additions/freertos
  ${ARDUINO_FW}/tools/sdk/esp32/include/freertos/port/xtensa/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/freertos/include/esp_additions
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_hw_support/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_hw_support/include/soc
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_hw_support/include/soc/esp32
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_hw_support/port/esp32
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_hw_support/port/esp32/private_include
  ${ARDUINO_FW}/tools/sdk/esp32/include/heap/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/log/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/lwip/include/apps
  ${ARDUINO_FW}/tools/sdk/esp32/include/lwip/include/apps/sntp
  ${ARDUINO_FW}/tools/sdk/esp32/include/lwip/lwip/src/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/lwip/port/esp32/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/lwip/port/esp32/include/arch
  ${ARDUINO_FW}/tools/sdk/esp32/include/soc/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/soc/esp32
  ${ARDUINO_FW}/tools/sdk/esp32/include/soc/esp32/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/hal/esp32/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/hal/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/hal/platform_port/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_rom/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_rom/include/esp32
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_rom/esp32
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_common/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_system/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_system/port/soc
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_system/port/public_compat
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp32/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/xtensa/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/xtensa/esp32/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/driver/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/driver/esp32/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_pm/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_ringbuf/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/efuse/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/efuse/esp32/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/vfs/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_wifi/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_event/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_netif/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_eth/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/tcpip_adapter/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_phy/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_phy/esp32/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_ipc/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/app_trace/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_timer/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/mbedtls/port/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/mbedtls/mbedtls/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/mbedtls/esp_crt_bundle/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/app_update/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/spi_flash/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/bootloader_support/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/nvs_flash/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/pthread/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_gdbstub/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_gdbstub/xtensa
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_gdbstub/esp32
  ${ARDUINO_FW}/tools/sdk/esp32/include/espcoredump/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espcoredump/include/port/xtensa
  ${ARDUINO_FW}/tools/sdk/esp32/include/wpa_supplicant/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/wpa_supplicant/port/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/wpa_supplicant/esp_supplicant/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/ieee802154/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/console
  ${ARDUINO_FW}/tools/sdk/esp32/include/asio/asio/asio/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/asio/port/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/common/osi/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/include/esp32/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/common/api/include/api
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/common/btc/profile/esp/blufi/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/common/btc/profile/esp/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/host/bluedroid/api/include/api
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/esp_ble_mesh/mesh_common/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/esp_ble_mesh/mesh_common/tinycrypt/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/esp_ble_mesh/mesh_core
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/esp_ble_mesh/mesh_core/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/esp_ble_mesh/mesh_core/storage
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/esp_ble_mesh/btc/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/esp_ble_mesh/mesh_models/common/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/esp_ble_mesh/mesh_models/client/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/esp_ble_mesh/mesh_models/server/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/esp_ble_mesh/api/core/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/esp_ble_mesh/api/models/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/bt/esp_ble_mesh/api
  ${ARDUINO_FW}/tools/sdk/esp32/include/cbor/port/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/unity/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/unity/unity/src
  ${ARDUINO_FW}/tools/sdk/esp32/include/cmock/CMock/src
  ${ARDUINO_FW}/tools/sdk/esp32/include/coap/port/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/coap/libcoap/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/nghttp/port/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/nghttp/nghttp2/lib/includes
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp-tls
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp-tls/esp-tls-crypto
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_adc_cal/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_hid/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/tcp_transport/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_http_client/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_http_server/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_https_ota/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_https_server/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_lcd/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_lcd/interface
  ${ARDUINO_FW}/tools/sdk/esp32/include/protobuf-c/protobuf-c
  ${ARDUINO_FW}/tools/sdk/esp32/include/protocomm/include/common
  ${ARDUINO_FW}/tools/sdk/esp32/include/protocomm/include/security
  ${ARDUINO_FW}/tools/sdk/esp32/include/protocomm/include/transports
  ${ARDUINO_FW}/tools/sdk/esp32/include/mdns/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_local_ctrl/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/sdmmc/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_serial_slave_link/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_websocket_client/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/expat/expat/expat/lib
  ${ARDUINO_FW}/tools/sdk/esp32/include/expat/port/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/wear_levelling/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/fatfs/diskio
  ${ARDUINO_FW}/tools/sdk/esp32/include/fatfs/vfs
  ${ARDUINO_FW}/tools/sdk/esp32/include/fatfs/src
  ${ARDUINO_FW}/tools/sdk/esp32/include/freemodbus/freemodbus/common/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/idf_test/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/idf_test/include/esp32
  ${ARDUINO_FW}/tools/sdk/esp32/include/jsmn/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/json/cJSON
  ${ARDUINO_FW}/tools/sdk/esp32/include/libsodium/libsodium/src/libsodium/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/libsodium/port_include
  ${ARDUINO_FW}/tools/sdk/esp32/include/mqtt/esp-mqtt/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/openssl/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/perfmon/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/spiffs/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/ulp/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/wifi_provisioning/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/rmaker_common/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_diagnostics/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/rtc_store/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_insights/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/json_parser/upstream/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/json_parser/upstream
  ${ARDUINO_FW}/tools/sdk/esp32/include/json_generator/upstream
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_schedule/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp_secure_cert_mgr/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_rainmaker/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/gpio_button/button/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/qrcode/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/ws2812_led
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp_littlefs/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp-dl/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp-dl/include/tool
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp-dl/include/typedef
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp-dl/include/image
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp-dl/include/math
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp-dl/include/nn
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp-dl/include/layer
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp-dl/include/detect
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp-dl/include/model_zoo
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp32-camera/driver/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/esp32-camera/conversions/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/dotprod/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/support/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/support/mem/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/windows/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/windows/hann/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/windows/blackman/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/windows/blackman_harris/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/windows/blackman_nuttall/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/windows/nuttall/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/windows/flat_top/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/iir/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/fir/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/math/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/math/add/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/math/sub/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/math/mul/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/math/addc/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/math/mulc/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/math/sqrt/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/matrix/mul/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/matrix/add/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/matrix/addc/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/matrix/mulc/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/matrix/sub/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/matrix/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/fft/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/dct/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/conv/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/common/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/matrix/mul/test/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/kalman/ekf/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/espressif__esp-dsp/modules/kalman/ekf_imu13states/include
  ${ARDUINO_FW}/tools/sdk/esp32/include/fb_gfx/include
  ${ARDUINO_FW}/tools/sdk/esp32/dio_qspi/include
  ${ARDUINO_FW}/cores/esp32
  ${ARDUINO_FW}/variants/esp32

)

set(CFLAGS_EXTRA
  -Wno-old-style-declaration
  -std=gnu99)
set(CXXFLAGS_EXTRA
  -fexceptions
  -fno-rtti
  -std=gnu++11)
set(CCFLAGS_EXTRA
  -Wno-frame-address
  -Os
  -ffunction-sections
  -fdata-sections
  -include
  esp_mqtt_compat.h
  -mlongcalls
  -Wno-error=unused-function
  -Wno-error=unused-variable
  -Wno-error=deprecated-declarations
  -Wno-unused-parameter
  -Wno-sign-compare
  -ggdb
  -freorder-blocks
  -Wwrite-strings
  -fstack-protector
  -fstrict-volatile-bitfields
  -Wno-error=unused-but-set-variable
  -fno-jump-tables
  -fno-tree-switch-conversion)

# ── 源文件（与 PlatformIO 实际参与构建的 308 个编译单元一致）─────────────────
# 工程自身
file(GLOB_RECURSE PROJECT_SRC CONFIGURE_DEPENDS
  "${CMAKE_SOURCE_DIR}/src/*.cpp" "${CMAKE_SOURCE_DIR}/src/*.c")

# arduino-esp32 内核 + 用到的框架内置库
file(GLOB_RECURSE FW_CORE_SRC CONFIGURE_DEPENDS
  "${ARDUINO_FW}/cores/esp32/*.c" "${ARDUINO_FW}/cores/esp32/*.cpp")
file(GLOB_RECURSE FW_LIB_SRC CONFIGURE_DEPENDS
  "${ARDUINO_FW}/libraries/WiFi/src/*.cpp"
  "${ARDUINO_FW}/libraries/SPI/src/*.cpp"
  "${ARDUINO_FW}/libraries/Wire/src/*.cpp"
  "${ARDUINO_FW}/libraries/Preferences/src/*.cpp")

# PlatformIO 依赖库（NimBLE / Adafruit / PubSubClient；Adafruit 只用库根目录，不含 examples）
file(GLOB_RECURSE NIMBLE_SRC CONFIGURE_DEPENDS "${PIO_LIBDEPS}/NimBLE-Arduino/src/*.c"
                                               "${PIO_LIBDEPS}/NimBLE-Arduino/src/*.cpp")
file(GLOB ADAFRUIT_SRC CONFIGURE_DEPENDS
  "${PIO_LIBDEPS}/Adafruit GFX Library/*.cpp"   "${PIO_LIBDEPS}/Adafruit GFX Library/*.c"
  "${PIO_LIBDEPS}/Adafruit SSD1306/*.cpp"
  "${PIO_LIBDEPS}/Adafruit BusIO/*.cpp")
file(GLOB PUBSUB_SRC CONFIGURE_DEPENDS "${PIO_LIBDEPS}/PubSubClient/src/*.cpp")

# 工程内 ESP-IDF 组件（lib/mdns、lib/mqtt）
file(GLOB MDNS_SRC CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/lib/mdns/*.c")
# lib/mqtt 按组件 CMakeLists 的 srcs 取源文件（未定义 CONFIG_MQTT_PROTOCOL_5，
# mqtt5_client.c / mqtt5_msg.c / mqtt_outbox.c 不参与构建，与 PlatformIO 一致）
set(MQTT_SRC
  "${CMAKE_SOURCE_DIR}/lib/mqtt/mqtt_client.c"
  "${CMAKE_SOURCE_DIR}/lib/mqtt/lib/mqtt_msg.c"
  "${CMAKE_SOURCE_DIR}/lib/mqtt/lib/platform_esp32_idf.c"
  "${CMAKE_SOURCE_DIR}/lib/mqtt/lib/mqtt_utils/mqtt_utils.c")

# ── 目标 ────────────────────────────────────────────────────────────────────
add_executable(firmware ${PROJECT_SRC})

# 依赖打成静态库（等价 PlatformIO 的 libXxx.a）：按需拉取目标文件，
# 例如 lib/mdns 的 mdns_networking_lwip.c 与 mdns_networking_socket.c 互为替代实现。
add_library(fw_deps STATIC
  ${FW_CORE_SRC} ${FW_LIB_SRC} ${NIMBLE_SRC} ${ADAFRUIT_SRC} ${PUBSUB_SRC}
  ${MDNS_SRC} ${MQTT_SRC})

set_target_properties(firmware PROPERTIES OUTPUT_NAME "firmware" SUFFIX ".elf")

foreach(tgt firmware fw_deps)
  target_compile_definitions(${tgt} PRIVATE ${APP_DEFINES})
  target_include_directories(${tgt} PRIVATE ${APP_INCLUDES})
  target_compile_options(${tgt} PRIVATE
    $<$<COMPILE_LANGUAGE:C>:${CFLAGS_EXTRA};${CCFLAGS_EXTRA}>
    $<$<COMPILE_LANGUAGE:CXX>:${CXXFLAGS_EXTRA};${CCFLAGS_EXTRA}>)
endforeach()

# ── 链接：链接脚本 + 强制符号 + 框架预编译 ESP-IDF 静态库 ────────────────────
target_link_options(firmware PRIVATE
  -Wl,--gc-sections
  -mlongcalls
  -Wl,--cref
  -fno-rtti
  -fno-lto
  -Wl,--wrap=esp_log_write
  -Wl,--wrap=esp_log_writev
  -Wl,--wrap=log_printf
  -Wl,--wrap=longjmp
  -Wl,--undefined=uxTopUsedPriority
  "-Wl,-Map=${CMAKE_BINARY_DIR}/firmware.map"
  -T${ESP_SDK}/ld/esp32.rom.redefined.ld
  -T${ESP_SDK}/ld/memory.ld
  -T${ESP_SDK}/ld/sections.ld
  -T${ESP_SDK}/ld/esp32.rom.ld
  -T${ESP_SDK}/ld/esp32.rom.api.ld
  -T${ESP_SDK}/ld/esp32.rom.libgcc.ld
  -T${ESP_SDK}/ld/esp32.rom.newlib-data.ld
  -T${ESP_SDK}/ld/esp32.rom.syscalls.ld
  -T${ESP_SDK}/ld/esp32.peripherals.ld
  -Wl,--undefined=ld_include_hli_vectors_bt
  -Wl,--undefined=_Z5setupv
  -Wl,--undefined=_Z4loopv
  -Wl,--undefined=esp_app_desc
  -Wl,--undefined=pthread_include_pthread_impl
  -Wl,--undefined=pthread_include_pthread_cond_var_impl
  -Wl,--undefined=pthread_include_pthread_local_storage_impl
  -Wl,--undefined=pthread_include_pthread_rwlock_impl
  -Wl,--undefined=include_esp_phy_override
  -Wl,--undefined=ld_include_highint_hdl
  -Wl,--undefined=start_app
  -Wl,--undefined=start_app_other_cores
  -Wl,--undefined=__ubsan_include
  -Wl,--undefined=__assert_func
  -Wl,--undefined=vfs_include_syscalls_impl
  -Wl,--undefined=app_main
  -Wl,--undefined=newlib_include_heap_impl
  -Wl,--undefined=newlib_include_syscalls_impl
  -Wl,--undefined=newlib_include_pthread_impl
  -Wl,--undefined=newlib_include_assert_impl
  -Wl,--undefined=__cxa_guard_dummy
)

# SDK 预编译静态库：lib/ + ld/ + dio_qspi/ 全量（已核对与 PlatformIO 链接集完全一致；
# 外层 --start-group 循环扫描，库顺序不影响结果）
file(GLOB ESP_SDK_LIBS CONFIGURE_DEPENDS
  "${ESP_SDK}/lib/*.a" "${ESP_SDK}/ld/*.a" "${ESP_SDK}/dio_qspi/*.a")

target_link_libraries(firmware PRIVATE
  -Wl,--start-group
  fw_deps
  ${ESP_SDK_LIBS}
  -lc
  -lm
  -lstdc++
  -lgcc
  -Wl,--end-group)

set_target_properties(firmware PROPERTIES LINK_DEPENDS
  "${ESP_SDK}/ld/memory.ld;${ESP_SDK}/ld/sections.ld")

# ── 生成可烧写镜像（等价 pio run 的 elf2image 步骤）──────────────────────────
# esptool 需要 pyserial：优先用 PlatformIO 的虚拟环境 python
set(PIO_PYTHON "${PIO_HOME}/penv/bin/python" CACHE FILEPATH "PlatformIO 虚拟环境 python")
if(NOT EXISTS "${PIO_PYTHON}")
  find_package(Python3 COMPONENTS Interpreter)
  set(PIO_PYTHON "${Python3_EXECUTABLE}")
endif()
if(EXISTS "${ESPTOOL}")
  add_custom_command(TARGET firmware POST_BUILD
    COMMAND ${PIO_PYTHON} ${ESPTOOL} --chip esp32 elf2image
            --flash_mode dio --flash_freq 40m --flash_size 4MB
            --elf-sha256-offset 0xb0
            -o ${CMAKE_BINARY_DIR}/firmware.bin $<TARGET_FILE:firmware>
    COMMENT "生成 firmware.bin")
endif()

