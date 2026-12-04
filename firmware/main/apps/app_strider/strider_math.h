/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

// 旋回の中心を求める最小二乗と、角度の折り返し。
// Yeq6X/stackchan-strider (MIT) の driveTask と同じ式。
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdint>

namespace strider {

constexpr int kTurnDuty = 1000;
constexpr int kTurnApproachDuty = 450;
constexpr int kTurnHalf = 144;
constexpr double kCircle = 1152.0;
constexpr double kEstVmax = 1400.0;
constexpr double kEstTau = 0.07;
constexpr double kEstTol = 120.0;
constexpr int kEstMissMax = 10;
constexpr int kCalibDuty = 600;
constexpr uint32_t kCalibWalkMs = 8000;
constexpr uint32_t kCalibSkipMs = 600;
constexpr int kCalibMinSamples = 200;
constexpr double kRefPitch2 = 418.0;
constexpr double kRefYaw1 = 246.0;
constexpr double kRefCwCenter = 668.0;
constexpr double kPi = 3.14159265358979323846;

inline double wrapTo(double value, double period)
{
    return value - period * std::floor(value / period);
}

// 中心からの差を −半周〜+半周 に折る。
inline double signedOffset(double value, double center)
{
    return value - center - kCircle * std::round((value - center) / kCircle);
}

// 右も左も同じ中心で、幅 90°（中心 ± kTurnHalf）を往復する。左はモーター指示の符号だけ逆。
// 窓の外から始まるときだけ、近い側へ進んで入る。見積もりが指令について来ないときは、
// その進入を半周で打ち切り、あとは指令した移動量で 90° ごとに折り返す。
inline double mirroredTurnEstimate(double estimate, double phase)
{
    return 2.0 * phase - estimate;
}
struct TurnCommand {
    int duty = 0;
    double anchor = 0;
    double command = 0;
    double stroke = 0;
    double seek = 0;
    double seen = 0;
    double seen_command = 0;
    double silent = 0;
    bool bouncing = false;
};

inline TurnCommand stepTurn(double estimate, double phaseCenter, TurnCommand state, bool start, double dt = 0.0)
{
    if (dt < 0.0) {
        dt = 0.0;
    } else if (dt > 0.1) {
        dt = 0.1;
    }

    const double half = static_cast<double>(kTurnHalf);
    const double offset = signedOffset(estimate, phaseCenter);
    if (start || state.duty == 0) {
        const bool inside = std::fabs(offset) <= half;
        const int magnitude = inside ? kTurnDuty : kTurnApproachDuty;
        state.duty = offset < -half ? -magnitude : magnitude;
        state.anchor = estimate;
        state.command = estimate;
        state.stroke = estimate;
        state.seek = std::fabs(offset);
        state.seen = estimate;
        state.seen_command = estimate;
        state.silent = 0;
        state.bouncing = std::fabs(offset) <= half;
        return state;
    }

    state.command += -static_cast<double>(state.duty) / 1000.0 * kEstVmax * dt;
    const double est_step = std::fabs(estimate - state.seen);
    const double cmd_step = std::fabs(state.command - state.seen_command);
    state.seen = estimate;
    state.seen_command = state.command;
    if (est_step >= 4.0) {
        state.silent = 0;
    } else {
        state.silent += cmd_step;
    }
    // 見積もりが 45° 分止まったら、読んだ位置では折り返さない。
    const bool following = state.silent < half;
    const double cmd_moved = state.duty > 0 ? state.stroke - state.command : state.command - state.stroke;
    const double est_moved = state.duty > 0 ? state.anchor - estimate : estimate - state.anchor;

    // use_estimate が偽のときは silent を残す。止まった見積もりへ合わせると、次のフレームで往復が反転する。
    auto reverse_to = [&](double here, bool use_estimate) {
        state.duty = state.duty > 0 ? -kTurnDuty : kTurnDuty;
        state.anchor = here;
        state.command = here;
        state.stroke = here;
        state.seen_command = here;
        state.bouncing = true;
        if (use_estimate) {
            state.seen = estimate;
            state.silent = 0;
        }
    };

    if (!state.bouncing) {
        if (following && std::fabs(offset) <= half) {
            state.bouncing = true;
            state.duty = state.duty > 0 ? kTurnDuty : -kTurnDuty;
            state.anchor = estimate;
            state.command = estimate;
            state.stroke = estimate;
            state.seen = estimate;
            state.seen_command = estimate;
            state.silent = 0;
            return state;
        }
        // 見積もりが生きていれば窓の向こう端（半周 + 90°）まで。止まっているなら中心まで。
        const double limit = following ? (kCircle / 2.0 + half) : std::max(state.seek, half);
        if (cmd_moved >= limit) {
            reverse_to(following ? estimate : state.command, following);
        }
        return state;
    }

    if (following) {
        const bool hit_end = state.duty > 0 ? offset <= -half : offset >= half;
        const bool crossed_middle = est_moved >= half;
        const bool full_stroke = est_moved >= 2.0 * half;
        if ((hit_end && crossed_middle) || full_stroke) {
            reverse_to(estimate, true);
        }
        return state;
    }

    if (cmd_moved >= 2.0 * half) {
        reverse_to(state.command, false);
    }
    return state;
}

// 5 元連立方程式。部分ピボット。解けなければ false。a と b は壊れる。
inline bool solve5(double a[5][5], double b[5], double x[5])
{
    for (int col = 0; col < 5; col++) {
        int pivot = col;
        for (int row = col + 1; row < 5; row++) {
            if (std::fabs(a[row][col]) > std::fabs(a[pivot][col])) {
                pivot = row;
            }
        }
        if (std::fabs(a[pivot][col]) < 1e-9) {
            return false;
        }
        for (int k = 0; k < 5; k++) {
            std::swap(a[col][k], a[pivot][k]);
        }
        std::swap(b[col], b[pivot]);
        for (int row = col + 1; row < 5; row++) {
            const double factor = a[row][col] / a[col][col];
            for (int k = col; k < 5; k++) {
                a[row][k] -= factor * a[col][k];
            }
            b[row] -= factor * b[col];
        }
    }
    for (int row = 4; row >= 0; row--) {
        double sum = b[row];
        for (int k = row + 1; k < 5; k++) {
            sum -= a[row][k] * x[k];
        }
        x[row] = sum / a[row][row];
    }
    return true;
}

// 時計回りの往復の中心 (0〜1151)。サンプルが足りない、または解けなければ -1。
inline int centerFromFit(double atA[5][5], double atB[2][5], int count)
{
    if (count < kCalibMinSamples) {
        return -1;
    }
    double coef[2][5];
    for (int axis = 0; axis < 2; axis++) {
        double a[5][5];
        double b[5];
        memcpy(a, atA, sizeof(a));
        memcpy(b, atB[axis], sizeof(b));
        if (!solve5(a, b, coef[axis])) {
            return -1;
        }
    }
    const double pitch2 = wrapTo(std::atan2(coef[0][4], coef[0][3]) / (2 * kPi) * kCircle / 2, kCircle / 2);
    const double yaw1 = wrapTo(std::atan2(coef[1][2], coef[1][1]) / (2 * kPi) * kCircle, kCircle);
    const double shift = wrapTo(pitch2 - kRefPitch2, kCircle / 2);
    const auto miss = [&](double candidate) {
        return std::fabs(wrapTo(yaw1 - (kRefYaw1 + candidate) + kCircle / 2, kCircle) - kCircle / 2);
    };
    const double chosen = miss(shift) <= miss(shift + kCircle / 2) ? shift : shift + kCircle / 2;
    return static_cast<int>(std::lround(wrapTo(kRefCwCenter + chosen, kCircle))) % static_cast<int>(kCircle);
}

}  // namespace strider
