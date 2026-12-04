/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace strider {

enum class DriveMode : int {
    Stop = 0,
    Walk = 1,
    TurnRight = 2,
    TurnLeft = 3,
    Calibrate = 4,
};

enum class CalibState : int {
    None = 0,
    Running = 1,
    Done = 2,
    Failed = 3,
};

// アプリのスレッドと drive タスクが共有する。サーボへ書くのは drive タスクだけ。
struct DriveControl {
    std::atomic<int> mode{static_cast<int>(DriveMode::Stop)};
    std::atomic<int> walkDuty{0};
    std::atomic<int> turnCenter{-1};
    std::atomic<int> calib{static_cast<int>(CalibState::None)};
    std::atomic<int> centerDirty{0};
    std::atomic<int> exitRequested{0};
    std::atomic<int> yawPos{-1};
    std::atomic<int> returning{0};
    std::atomic<TaskHandle_t> waiter{nullptr};
    TaskHandle_t task = nullptr;
};

void start_drive_task(DriveControl& control);
void join_drive_task(DriveControl& control);

}  // namespace strider
