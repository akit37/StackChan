/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */
// 歩行・旋回・調整は Yeq6X/stackchan-strider (MIT) の driveTask に合わせる。
// 正の出力でヨーの生位置は減る。止めるときは PWM 0 とし、角度指令では止めない。
#include "strider_drive.h"
#include "strider_math.h"
#include <hal/hal.h>
#include <stackchan/stackchan.h>
#include <mooncake_log.h>
#include <esp_timer.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace strider {
namespace {

constexpr const char* kTag = "Strider";

int wrap_count(double value)
{
    int hold = static_cast<int>(std::lround(wrapTo(value, kCircle)));
    hold %= static_cast<int>(kCircle);
    if (hold < 0) {
        hold += static_cast<int>(kCircle);
    }
    return hold;
}

void drive_task(void* arg)
{
    auto* control = static_cast<DriveControl*>(arg);
    auto& yaw = GetStackChan().motion().yawServo();

    int duty = 0;
    bool used_pwm = false;
    int current = static_cast<int>(DriveMode::Stop);
    bool est_init = false;
    double est = 0;
    double est_vel = 0;
    int64_t est_us = esp_timer_get_time();
    int est_prev_raw = -1;
    int est_miss = 0;

    double at_a[5][5];
    double at_b[2][5];
    int calib_count = 0;
    int calib_prev_pos = -1;
    int64_t calib_prev_us = 0;
    double calib_prev_angle[2] = {0, 0};
    uint32_t calib_start_ms = 0;
    bool calib_returning = false;
    int calib_before = static_cast<int>(CalibState::None);
    double gyro_angle[2] = {0, 0};
    int64_t last_gyro_us = 0;
    TurnCommand turn;
    int64_t turn_us = 0;

    auto write_duty = [&](int value) {
        if (value > 1000) {
            value = 1000;
        } else if (value < -1000) {
            value = -1000;
        }
        duty = value;
        yaw.rotate(value);
        used_pwm = true;
    };

    auto update_est = [&](bool got, int pos, int64_t now_us) {
        double dt = static_cast<double>(now_us - est_us) / 1e6;
        est_us = now_us;
        if (dt < 1e-4) {
            dt = 1e-4;
        } else if (dt > 0.1) {
            dt = 0.1;
        }
        control->yawPos.store(got ? pos : -1);
        if (!est_init) {
            if (got) {
                est = pos;
                est_vel = 0;
                est_init = true;
                est_prev_raw = pos;
            }
            return;
        }

        const double target = -static_cast<double>(duty) / 1000.0 * kEstVmax;
        est_vel += (target - est_vel) * std::min(1.0, dt / kEstTau);
        const double predicted = est + est_vel * dt;
        bool used = false;
        if (got) {
            const bool clamped = pos <= 10 || pos >= 1015;
            // 読めない区間では 330〜415 前後のでたらめな値が返る。見積もりがその帯の外なら採用しない。
            // 帯の中にいるときの本当の位置は、見積もりも帯の中なので残す。
            const double wrapped_est = wrapTo(predicted, kCircle);
            const bool ghost_band = pos >= 280 && pos <= 460;
            const bool predicted_in_band = wrapped_est >= 220.0 && wrapped_est <= 520.0;
            if (ghost_band && !predicted_in_band) {
                est = predicted;
                return;
            }
            const double candidate = pos + kCircle * std::round((predicted - pos) / kCircle);
            const bool consistent = !clamped && std::fabs(candidate - predicted) < kEstTol;
            const bool anchor = !clamped && est_prev_raw >= 0 &&
                                ((est_prev_raw <= 10 && pos < 80 && est_vel > 0) ||
                                 (est_prev_raw >= 1015 && pos > 950 && est_vel < 0));
            const double wrapped = wrapTo(predicted, kCircle);
            const int raw_delta = pos - est_prev_raw;
            const bool smooth = !clamped && est_prev_raw >= 0 && raw_delta > -60 && raw_delta < 60;
            est_miss = (!consistent && !anchor && smooth && wrapped > 150 && wrapped < 900) ? est_miss + 1 : 0;
            if (consistent || anchor) {
                est_vel = 0.5 * est_vel + 0.5 * (candidate - est) / dt;
                est = candidate;
                used = true;
            } else if (est_miss >= kEstMissMax) {
                est = candidate;
                est_miss = 0;
                used = true;
            }
            est_prev_raw = pos;
        }
        if (!used) {
            est = predicted;
        }
    };

    auto park = [&]() {
        if (!used_pwm) {
            yaw.settleAnimation();
            mclog::tagInfo(kTag, "park without pwm");
            return;
        }

        auto readable = [](int pos) { return pos > 10 && pos < 1015; };
        auto in_gap = [](int pos) { return pos <= 15 || pos >= 1010; };
        auto agrees = [&](int pos) {
            if (!est_init || !readable(pos)) {
                return false;
            }
            const double candidate = pos + kCircle * std::round((est - pos) / kCircle);
            return std::fabs(candidate - est) < kEstTol;
        };

        write_duty(0);
        int pos = yaw.readRawPosition();
        update_est(pos >= 0, pos, esp_timer_get_time());
        int hold = est_init ? wrap_count(est) : -1;
        const bool need_creep = !est_init || hold < 0 || in_gap(hold) || !agrees(pos);
        bool matched = agrees(pos) && !in_gap(hold);
        if (need_creep) {
            mclog::tagInfo(kTag, "park creep");
            write_duty(300);
            const int64_t start = esp_timer_get_time();
            while (esp_timer_get_time() - start < 450000) {
                vTaskDelay(pdMS_TO_TICKS(20));
                pos = yaw.readRawPosition();
                update_est(pos >= 0, pos, esp_timer_get_time());
                if (est_init && agrees(pos)) {
                    hold = wrap_count(est);
                    matched = true;
                    break;
                }
                if (!est_init && readable(pos)) {
                    hold = pos;
                    matched = true;
                    break;
                }
            }
            write_duty(0);
        }
        if (est_init) {
            hold = wrap_count(est);
        } else if ((hold < 0 || hold > 1151) && readable(pos)) {
            hold = pos;
        }
        mclog::tagInfo(kTag, "park hold {} match {}", hold, matched ? 1 : 0);
        yaw.endContinuousRotation(hold);
    };

    for (;;) {
        if (control->exitRequested.load() != 0) {
            park();
            TaskHandle_t waiter = control->waiter.load();
            if (waiter != nullptr) {
                xTaskNotifyGive(waiter);
            }
            vTaskDelete(nullptr);
        }

        const int pos = yaw.readRawPosition();
        const bool got = pos >= 0;
        const int64_t now_us = esp_timer_get_time();
        update_est(got, pos, now_us);
        vTaskDelay(pdMS_TO_TICKS(2));

        const int wanted = control->mode.load();
        const bool changed = wanted != current;
        if (changed && current == static_cast<int>(DriveMode::Calibrate)) {
            calib_returning = false;
            control->returning.store(0);
            if (control->calib.load() == static_cast<int>(CalibState::Running)) {
                control->calib.store(calib_before);
            }
        }
        current = wanted;

        if (current == static_cast<int>(DriveMode::Stop) || current == static_cast<int>(DriveMode::Walk)) {
            const int target = current == static_cast<int>(DriveMode::Walk) ? control->walkDuty.load() : 0;
            if (changed || target != duty) {
                write_duty(target);
            }
            continue;
        }

        if (current == static_cast<int>(DriveMode::Calibrate)) {
            const uint32_t now_ms = GetHAL().millis();
            if (changed) {
                calib_before = control->calib.load();
                control->calib.store(static_cast<int>(CalibState::Running));
                control->returning.store(0);
                memset(at_a, 0, sizeof(at_a));
                memset(at_b, 0, sizeof(at_b));
                calib_count = 0;
                calib_prev_us = 0;
                calib_prev_pos = -1;
                calib_returning = false;
                calib_start_ms = now_ms;
                gyro_angle[0] = 0;
                gyro_angle[1] = 0;
                last_gyro_us = 0;
                write_duty(kCalibDuty);
            }

            if (calib_returning) {
                if (now_ms - calib_start_ms >= kCalibWalkMs) {
                    write_duty(0);
                    control->returning.store(0);
                    control->mode.store(static_cast<int>(DriveMode::Stop));
                }
                continue;
            }

            float gyro_x = 0;
            float gyro_y = 0;
            float gyro_z = 0;
            const bool gyro_ok = GetHAL().readGyroDps(gyro_x, gyro_y, gyro_z);
            (void)gyro_z;
            const int64_t sample_us = esp_timer_get_time();
            if (gyro_ok) {
                if (last_gyro_us != 0) {
                    const double gyro_dt = static_cast<double>(sample_us - last_gyro_us) / 1e6;
                    if (gyro_dt > 0 && gyro_dt < 0.2) {
                        gyro_angle[0] += static_cast<double>(gyro_x) * gyro_dt;
                        gyro_angle[1] += static_cast<double>(gyro_y) * gyro_dt;
                    }
                }
                last_gyro_us = sample_us;
            } else {
                last_gyro_us = 0;
                calib_prev_us = 0;
            }

            const int pos_delta = pos - calib_prev_pos;
            const bool readable = got && pos > 10 && pos < 1015 && calib_prev_pos >= 0 && pos_delta > -100 && pos_delta < 100;
            if (gyro_ok && calib_prev_us != 0 && readable && now_ms - calib_start_ms >= kCalibSkipMs) {
                const double span = static_cast<double>(sample_us - calib_prev_us) / 1e6;
                const double theta = 2 * kPi * static_cast<double>(pos) / kCircle;
                const double basis[5] = {1.0, std::cos(theta), std::sin(theta), std::cos(2 * theta), std::sin(2 * theta)};
                if (span > 1e-4) {
                    for (int i = 0; i < 5; i++) {
                        for (int j = 0; j < 5; j++) {
                            at_a[i][j] += basis[i] * basis[j];
                        }
                        at_b[0][i] += basis[i] * (gyro_angle[0] - calib_prev_angle[0]) / span;
                        at_b[1][i] += basis[i] * (gyro_angle[1] - calib_prev_angle[1]) / span;
                    }
                    calib_count++;
                }
            }
            if (gyro_ok) {
                calib_prev_us = sample_us;
                calib_prev_angle[0] = gyro_angle[0];
                calib_prev_angle[1] = gyro_angle[1];
            }
            calib_prev_pos = got ? pos : -1;

            if (now_ms - calib_start_ms >= kCalibWalkMs) {
                const int center = centerFromFit(at_a, at_b, calib_count);
                if (center >= 0) {
                    control->turnCenter.store(center);
                    control->centerDirty.store(1);
                    control->calib.store(static_cast<int>(CalibState::Done));
                    mclog::tagInfo(kTag, "calib center {} samples {}", center, calib_count);
                } else {
                    control->calib.store(static_cast<int>(CalibState::Failed));
                    mclog::tagInfo(kTag, "calib failed samples {}", calib_count);
                }
                calib_returning = true;
                control->returning.store(1);
                calib_start_ms = now_ms;
                write_duty(-kCalibDuty);
            }
            continue;
        }

        if (control->turnCenter.load() < 0 || !est_init) {
            if (duty != 0) {
                write_duty(0);
            }
            continue;
        }
        // 右も左も同じ中心で幅 90° を往復する。左はモーター指示だけ逆向き。
        const bool reverse = current == static_cast<int>(DriveMode::TurnLeft);
        const double phase = static_cast<double>(control->turnCenter.load());
        const int64_t turn_now = esp_timer_get_time();
        double turn_dt = 0.0;
        if (!changed && turn_us != 0) {
            turn_dt = static_cast<double>(turn_now - turn_us) / 1e6;
        }
        turn_us = turn_now;
        const double sensed = reverse ? mirroredTurnEstimate(est, phase) : est;
        const TurnCommand next = stepTurn(sensed, phase, turn, changed, turn_dt);
        const int commanded = reverse ? -next.duty : next.duty;
        if (changed || commanded != duty) {
            write_duty(commanded);
        }
        turn = next;
    }
}

}  // namespace

void start_drive_task(DriveControl& control)
{
    if (control.task != nullptr) {
        return;
    }
    control.exitRequested.store(0);
    control.waiter.store(nullptr);
    control.returning.store(0);
    if (xTaskCreatePinnedToCore(drive_task, "strider", 12288, &control, 5, &control.task, 1) != pdPASS) {
        control.task = nullptr;
        mclog::tagError(kTag, "drive task create failed");
    }
}

void join_drive_task(DriveControl& control)
{
    if (control.task == nullptr) {
        return;
    }
    ulTaskNotifyTake(pdTRUE, 0);
    control.waiter.store(xTaskGetCurrentTaskHandle());
    control.exitRequested.store(1);

    const TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(3000);
    bool parked = false;
    while (xTaskGetTickCount() < deadline) {
        if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(200)) > 0) {
            parked = true;
            break;
        }
        GetHAL().feedTheDog();
    }
    if (!parked) {
        mclog::tagError(kTag, "drive task did not park");
    }
    control.waiter.store(nullptr);
    control.task = nullptr;
}

}  // namespace strider
