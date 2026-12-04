/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */
#include "hal.h"
#include "board/hal_bridge.h"
#include "drivers/bmi270/bmi270.h"
#include "utils/motion_detector/motion_detector.h"
#include <mooncake_log.h>
#include <freertos/semphr.h>
#include <memory>

static const std::string_view _tag = "HAL-IMU";

static std::unique_ptr<BMI270> _bmi270;
static SemaphoreHandle_t _imu_lock = nullptr;

static void _imu_task(void* param)
{
    auto motion_detector = std::make_unique<MotionDetector>();
    motion_detector->setShakeThreshold(16.0f);

    while (1) {
        if (_bmi270 && _imu_lock && xSemaphoreTake(_imu_lock, pdMS_TO_TICKS(20)) == pdTRUE) {
            const bool updated = _bmi270->update();
            BMI270_Data data{};
            if (updated) {
                data = _bmi270->getData();
            }
            xSemaphoreGive(_imu_lock);

            if (updated) {
                motion_detector->update(data.accel_x, data.accel_y, data.accel_z);

                if (motion_detector->isShakeDetected()) {
                    mclog::tagInfo(_tag, "Shake Detected!");
                    GetHAL().onImuMotionEvent.emit(ImuMotionEvent::Shake);
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

bool Hal::readGyroDps(float& x, float& y, float& z)
{
    if (!_bmi270 || !_imu_lock) {
        return false;
    }
    if (xSemaphoreTake(_imu_lock, pdMS_TO_TICKS(20)) != pdTRUE) {
        return false;
    }
    const bool updated = _bmi270->update();
    if (updated) {
        const auto& data = _bmi270->getData();
        x                = data.gyro_x;
        y                = data.gyro_y;
        z                = data.gyro_z;
    }
    xSemaphoreGive(_imu_lock);
    return updated;
}

void Hal::imu_init()
{
    mclog::tagInfo(_tag, "init");

    auto i2c_bus = hal_bridge::board_get_i2c_bus();

    _bmi270 = std::make_unique<BMI270>(i2c_bus, 0x69);
    if (!_bmi270->begin()) {
        _bmi270.reset();
        mclog::tagError(_tag, "BMI270 init failed");
        return;
    }
    mclog::tagInfo(_tag, "BMI270 init ok");

    if (!_imu_lock) {
        _imu_lock = xSemaphoreCreateMutex();
    }

    // xTaskCreateWithCaps(_imu_task, "imu", 4096, NULL, 2, NULL, MALLOC_CAP_SPIRAM);
    xTaskCreatePinnedToCoreWithCaps(_imu_task, "imu", 4096, NULL, 2, NULL, 1, MALLOC_CAP_SPIRAM);
}
