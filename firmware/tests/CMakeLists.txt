cmake_minimum_required(VERSION 3.16)

project(stackchan_firmware_tests LANGUAGES CXX)

enable_testing()

add_executable(motion_math_test
    motion_math_test.cpp
    ../main/stackchan/motion/motion_math.cpp
)

target_include_directories(motion_math_test PRIVATE
    ../main
)

target_compile_features(motion_math_test PRIVATE cxx_std_17)

add_test(NAME motion_math_test COMMAND $<TARGET_FILE:motion_math_test>)

add_executable(strider_math_test
    strider_math_test.cpp
)

target_include_directories(strider_math_test PRIVATE
    ../main/apps/app_strider
)

target_compile_features(strider_math_test PRIVATE cxx_std_17)

add_test(NAME strider_math_test COMMAND $<TARGET_FILE:strider_math_test>)

add_executable(usb_wifi_parse_test
    usb_wifi_parse_test.cpp
    ../main/hal/utils/usb_wifi_console/usb_wifi_parse.cpp
)

target_include_directories(usb_wifi_parse_test PRIVATE
    ../main/hal/utils/usb_wifi_console
)

target_compile_features(usb_wifi_parse_test PRIVATE cxx_std_17)

add_test(NAME usb_wifi_parse_test COMMAND $<TARGET_FILE:usb_wifi_parse_test>)
