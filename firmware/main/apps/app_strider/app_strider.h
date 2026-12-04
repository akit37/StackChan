/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "strider_drive.h"
#include <mooncake.h>
#include <lvgl.h>
#include <atomic>
#include <string>

class AppStrider : public mooncake::AppAbility {
public:
    AppStrider();

    void onCreate() override;
    void onOpen() override;
    void onRunning() override;
    void onClose() override;

private:
    enum class Screen { Menu, Run, Calib };
    enum class Armed { Walk, TurnLeft, TurnRight };
    enum class Request : int {
        None = 0,
        OpenRun,
        OpenCalib,
        OpenMenu,
        Home,
        ArmWalk,
        ArmLeft,
        ArmRight,
    };

    void load_turn_center();
    void save_center_if_dirty();
    void create_ui();
    void destroy_ui();
    void apply_request(Request request);
    void handle_pet();
    void refresh_widgets();
    bool turn_center_valid() const;

    static void on_request_event(lv_event_t* event);
    void bind_request(lv_obj_t* button, Request request);

    strider::DriveControl _drive;
    std::atomic<int> _request{static_cast<int>(Request::None)};
    std::atomic<int> _pet_releases{0};
    int _head_pet_connection = -1;

    Screen _screen = Screen::Menu;
    Armed _armed = Armed::Walk;
    int _last_sign = 1;
    int _last_percent = 0;
    bool _calib_canceled = false;
    int _last_emotion = 0;

    lv_obj_t* _avatar_panel = nullptr;
    lv_obj_t* _panel_menu = nullptr;
    lv_obj_t* _panel_run = nullptr;
    lv_obj_t* _panel_calib = nullptr;
    lv_obj_t* _btn_walk = nullptr;
    lv_obj_t* _btn_left = nullptr;
    lv_obj_t* _btn_right = nullptr;
    lv_obj_t* _label_hint = nullptr;
    lv_obj_t* _label_status = nullptr;
    lv_obj_t* _label_calib_status = nullptr;
    std::string _hint_cache;
    std::string _status_cache;
    std::string _calib_cache;
};
