/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */
#include "strider_math.h"
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {

void fail(const char* label)
{
    std::cerr << label << '\n';
    std::exit(1);
}

void expectTrue(bool value, const char* label)
{
    if (!value) {
        fail(label);
    }
}

void expectNear(double actual, double expected, double tolerance, const char* label)
{
    if (std::fabs(actual - expected) > tolerance) {
        std::cerr << label << ": expected " << expected << ", got " << actual << '\n';
        std::exit(1);
    }
}

void expectEqual(int actual, int expected, const char* label)
{
    if (actual != expected) {
        std::cerr << label << ": expected " << expected << ", got " << actual << '\n';
        std::exit(1);
    }
}

void testWrapTo()
{
    expectNear(strider::wrapTo(10, strider::kCircle), 10, 1e-9, "wrap inside");
    expectNear(strider::wrapTo(0, strider::kCircle), 0, 1e-9, "wrap zero");
    expectNear(strider::wrapTo(strider::kCircle, strider::kCircle), 0, 1e-9, "wrap period");
    expectNear(strider::wrapTo(1153, strider::kCircle), 1, 1e-9, "wrap over");
    expectNear(strider::wrapTo(-10, strider::kCircle), 1142, 1e-6, "wrap negative");
}

void testSolve5()
{
    double identity[5][5] = {};
    double value[5] = {1, 2, 3, 4, 5};
    double solved[5] = {};
    for (int i = 0; i < 5; i++) {
        identity[i][i] = static_cast<double>(i + 1);
        value[i] = static_cast<double>((i + 1) * (i + 2));
    }
    expectTrue(strider::solve5(identity, value, solved), "solve diagonal");
    for (int i = 0; i < 5; i++) {
        expectNear(solved[i], static_cast<double>(i + 2), 1e-9, "solve diagonal value");
    }

    double singular[5][5] = {};
    double zero[5] = {};
    double unused[5] = {};
    expectTrue(!strider::solve5(singular, zero, unused), "solve singular");
}

int fitCenter(bool readable_only, double yaw_phase)
{
    double at_a[5][5] = {};
    double at_b[2][5] = {};
    int count = 0;
    const double phi = strider::kRefPitch2 / (strider::kCircle / 2.0) * 2.0 * strider::kPi;
    const double psi = yaw_phase / strider::kCircle * 2.0 * strider::kPi;
    for (int pos = 0; pos < static_cast<int>(strider::kCircle); pos += 2) {
        if (readable_only && (pos <= 10 || pos >= 1015)) {
            continue;
        }
        const double theta = 2 * strider::kPi * static_cast<double>(pos) / strider::kCircle;
        const double basis[5] = {
            1.0, std::cos(theta), std::sin(theta), std::cos(2 * theta), std::sin(2 * theta)};
        const double rates[2] = {std::cos(2 * theta - phi), std::cos(theta - psi)};
        for (int i = 0; i < 5; i++) {
            for (int j = 0; j < 5; j++) {
                at_a[i][j] += basis[i] * basis[j];
            }
            at_b[0][i] += basis[i] * rates[0];
            at_b[1][i] += basis[i] * rates[1];
        }
        count++;
    }
    return strider::centerFromFit(at_a, at_b, count);
}

void testCenterFromFit()
{
    const int readable = fitCenter(true, strider::kRefYaw1);
    if (std::abs(readable - 668) > 2) {
        std::cerr << "readable center: expected 668 ± 2, got " << readable << '\n';
        std::exit(1);
    }
    expectEqual(fitCenter(false, strider::kRefYaw1), 668, "full-circle center");
    expectEqual(fitCenter(false, strider::kRefYaw1 + strider::kCircle / 2.0), 92, "half-cycle center");
    double empty_a[5][5] = {};
    double empty_b[2][5] = {};
    expectEqual(strider::centerFromFit(empty_a, empty_b, 10), -1, "too few samples");
}

void testTurnRepeatsNinetyDegrees()
{
    constexpr double step = 4.0;
    auto run = [&](double phase, double start, const char* label) {
        double estimate = start;
        strider::TurnCommand state = strider::stepTurn(estimate, phase, {}, true);
        double previous = state.duty;
        double last_reversal = estimate;
        int full_strokes = 0;
        for (int i = 0; i < 2500 && full_strokes < 4; i++) {
            estimate += state.duty > 0 ? -step : step;
            state = strider::stepTurn(estimate, phase, state, false);
            if (state.duty != previous) {
                const double stroke = std::fabs(estimate - last_reversal);
                expectTrue(stroke <= strider::kCircle / 2.0 + strider::kTurnHalf + step, label);
                if (stroke >= 2.0 * strider::kTurnHalf - step && stroke <= 2.0 * strider::kTurnHalf + step) {
                    full_strokes++;
                    const double mid = (estimate + last_reversal) / 2.0;
                    expectNear(strider::signedOffset(mid, phase), 0, step, label);
                }
                last_reversal = estimate;
                previous = state.duty;
            }
        }
        expectTrue(full_strokes >= 4, label);
    };

    run(668, 668, "right 90");

    double estimate = 668;
    strider::TurnCommand state = strider::stepTurn(estimate, 668, {}, true);
    for (int i = 0; i < 200 && state.duty > 0; i++) {
        estimate -= step;
        state = strider::stepTurn(estimate, 668, state, false);
    }
    expectTrue(state.duty < 0, "right reversed");
    const int held = state.duty;
    state = strider::stepTurn(estimate, 668, state, false);
    expectEqual(state.duty, held, "no chatter");
}

// 左は右と同じ中心を、モーター指示だけ逆にして往復する。
void testLeftReversesTheSameWindow()
{
    constexpr double phase = 668.0;
    constexpr double step = 4.0;
    double real = phase;
    strider::TurnCommand right = strider::stepTurn(real, phase, {}, true);
    strider::TurnCommand state = strider::stepTurn(strider::mirroredTurnEstimate(real, phase), phase, {}, true);
    const int physical = -state.duty;
    expectEqual(physical, -right.duty, "left starts opposite the right command");
    expectTrue(state.bouncing, "left starts inside the same window");

    int previous = physical;
    double last_reversal = real;
    int full_strokes = 0;
    int written = physical;
    for (int i = 0; i < 2500 && full_strokes < 4; i++) {
        real += written > 0 ? -step : step;
        state = strider::stepTurn(strider::mirroredTurnEstimate(real, phase), phase, state, false);
        written = -state.duty;
        if (written != previous) {
            const double stroke = std::fabs(real - last_reversal);
            expectTrue(stroke <= 2.0 * strider::kTurnHalf + step, "left stroke");
            if (stroke >= 2.0 * strider::kTurnHalf - step) {
                full_strokes++;
                const double mid = (real + last_reversal) / 2.0;
                expectNear(strider::signedOffset(mid, phase), 0, step, "left center");
            }
            last_reversal = real;
            previous = written;
        }
    }
    expectTrue(full_strokes >= 4, "left 90");
}

// 窓の外で見積もりが止まっても、進入の出力を出し続けない。
void testLeftStopsRunningWhenEstimateSticks()
{
    const double phase = 668.0;
    const double estimate = 968.0;
    strider::TurnCommand state = strider::stepTurn(estimate, phase, {}, true);
    expectEqual(state.duty, strider::kTurnApproachDuty, "approach is slower than the reciprocation");
    expectTrue(!state.bouncing, "starts outside the window");

    constexpr double dt = 0.02;
    double same_sign = 0;
    double longest_forward = 0;
    int reversals = 0;
    int previous = state.duty;
    for (int i = 0; i < 300; i++) {
        state = strider::stepTurn(estimate, phase, state, false, dt);
        if (state.duty > 0) {
            same_sign += dt;
            if (same_sign > longest_forward) {
                longest_forward = same_sign;
            }
        } else {
            same_sign = 0;
        }
        if (state.duty != previous) {
            reversals++;
            previous = state.duty;
        }
    }

    const double approach = static_cast<double>(strider::kTurnApproachDuty) / 1000.0 * strider::kEstVmax;
    const double cap_s = (strider::kCircle / 2.0) / approach;
    expectTrue(longest_forward < cap_s + 0.15, "left forward is capped at half a turn");
    expectTrue(reversals >= 6, "left keeps reciprocating without a position estimate");
    expectTrue(state.duty == strider::kTurnDuty || state.duty == -strider::kTurnDuty, "left stays at turn duty");
}

}  // namespace

int main()
{
    testWrapTo();
    testSolve5();
    testCenterFromFit();
    testTurnRepeatsNinetyDegrees();
    testLeftReversesTheSameWindow();
    testLeftStopsRunningWhenEstimateSticks();
    return 0;
}
