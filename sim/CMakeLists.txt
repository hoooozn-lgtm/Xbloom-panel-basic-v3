cmake_minimum_required(VERSION 3.16)
project(xbloom_ui_simulator C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT DEFINED LVGL_DIR OR NOT EXISTS "${LVGL_DIR}/CMakeLists.txt")
  message(FATAL_ERROR "Set LVGL_DIR to the LVGL v9.1.0 source directory")
endif()
if(NOT DEFINED ARDUINOJSON_DIR OR NOT EXISTS "${ARDUINOJSON_DIR}/src")
  message(FATAL_ERROR "Set ARDUINOJSON_DIR to the ArduinoJson source directory")
endif()

set(LV_CONF_PATH "${CMAKE_SOURCE_DIR}/../include/lv_conf.h" CACHE STRING "" FORCE)
add_compile_definitions(LV_CONF_INCLUDE_SIMPLE)
include_directories(${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/../include ${ARDUINOJSON_DIR}/src)
add_subdirectory(${LVGL_DIR} lvgl)
target_include_directories(lvgl PUBLIC ${CMAKE_SOURCE_DIR}/../include)
file(GLOB FONTS CONFIGURE_DEPENDS ../src/fonts/*.c)
add_executable(sim sim_main.cpp ../src/ui.cpp ../src/dotfx.cpp ../src/xbloom_protocol.cpp ${FONTS} ../src/lv_mem_psram.c net_stub.cpp cloud_stub.cpp storage_stub.cpp ../src/library.cpp)
target_compile_definitions(sim PRIVATE UI_SIM)
set_source_files_properties(${FONTS} ../src/lv_mem_psram.c PROPERTIES COMPILE_DEFINITIONS LV_LVGL_H_INCLUDE_SIMPLE)
target_link_libraries(sim lvgl)


# Hardware-independent protocol regression tests.
enable_testing()
add_executable(protocol_unit ../test_native/protocol_unit.cpp ../src/xbloom_protocol.cpp)
target_include_directories(protocol_unit PRIVATE ../include)
add_test(NAME protocol_unit COMMAND protocol_unit)
