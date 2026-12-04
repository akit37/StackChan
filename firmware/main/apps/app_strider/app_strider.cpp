/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */
// 頭をなでると歩き、もう一度なでると止まる。スマホ接続はしない。
// GetStackChan().update() は呼ばない。サーボへ書くのは drive タスクだけ。
#include "app_strider.h"
#include <hal/hal.h>
#include <stackchan/stackchan.h>
#include <stackchan/avatar/skins/default/default.h>
#include <assets/assets.h>
#include <settings.h>
#include <mooncake_log.h>
#include <esp_random.h>
#include <cstdio>

using namespace stackchan::avatar;

static const std::string_view kTag = "AppStrider";
constexpr uint32_t kTheme = 0x1ABC9C;
constexpr uint32_t kButtonIdle = 0x243038;

namespace {

void set_hidden(lv_obj_t* object, bool hidden)
{
    if (object == nullptr) {
        return;
    }
    if (hidden) {
        lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_remove_flag(object, LV_OBJ_FLAG_HIDDEN);
    }
}

lv_obj_t* make_panel(lv_obj_t* parent, bool opaque)
{
    lv_obj_t* panel = lv_obj_create(parent);
    lv_obj_set_pos(panel, 0, 0);
    lv_obj_set_size(panel, 320, 240);
    lv_obj_set_style_radius(panel, 0, 0);
    lv_obj_set_style_border_width(panel, 0, 0);
    lv_obj_set_style_pad_all(panel, 0, 0);
    lv_obj_set_style_shadow_width(panel, 0, 0);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    if (opaque) {
        lv_obj_set_style_bg_color(panel, lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    } else {
        lv_obj_set_style_bg_opa(panel, LV_OPA_TRANSP, 0);
    }
    return panel;
}

lv_obj_t* make_button(lv_obj_t* parent, int x, int y, int width, int height, const char* text, uint32_t color)
{
    lv_obj_t* button = lv_button_create(parent);
    lv_obj_set_pos(button, x, y);
    lv_obj_set_size(button, width, height);
    lv_obj_set_style_radius(button, 10, 0);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_set_style_border_width(button, 0, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(color), 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(color), LV_STATE_PRESSED);

    lv_obj_t* label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, &StriderJp20, 0);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_center(label);
    return button;
}

lv_obj_t* make_label(lv_obj_t* parent, int y)
{
    lv_obj_t* label = lv_label_create(parent);
    lv_obj_set_width(label, 300);
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_set_style_text_font(label, &StriderJp20, 0);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    return label;
}

void set_text(lv_obj_t* label, std::string& cache, const char* text)
{
    if (label == nullptr || cache == text) {
        return;
    }
    cache = text;
    lv_label_set_text(label, cache.c_str());
}

}  // namespace

AppStrider::AppStrider()
{
    setAppInfo().name = "STRIDER";
    static auto icon = assets::get_image("icon_strider.bin");
    setAppInfo().icon = (void*)&icon;
    static uint32_t theme_color = kTheme;
    setAppInfo().userData = (void*)&theme_color;
}

void AppStrider::onCreate()
{
    mclog::tagInfo(kTag, "onCreate");
}

void AppStrider::load_turn_center()
{
    Settings settings("strider", false);
    const int center = settings.GetInt("turn_center", -1);
    if (center >= 0 && center <= 1151) {
        _drive.turnCenter.store(center);
    } else {
        _drive.turnCenter.store(-1);
    }
}

void AppStrider::save_center_if_dirty()
{
    if (_drive.centerDirty.exchange(0) == 0) {
        return;
    }
    const int center = _drive.turnCenter.load();
    if (center < 0 || center > 1151) {
        return;
    }
    Settings settings("strider", true);
    settings.SetInt("turn_center", center);
    mclog::tagInfo(kTag, "saved turn center {}", center);
}

bool AppStrider::turn_center_valid() const
{
    const int center = _drive.turnCenter.load();
    return center >= 0 && center <= 1151;
}

void AppStrider::on_request_event(lv_event_t* event)
{
    auto* self = static_cast<AppStrider*>(lv_event_get_user_data(event));
    auto* target = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    const auto request = static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(target)));
    self->_request.store(request);
}

void AppStrider::bind_request(lv_obj_t* button, Request request)
{
    lv_obj_set_user_data(button, reinterpret_cast<void*>(static_cast<intptr_t>(request)));
    lv_obj_add_event_cb(button, &AppStrider::on_request_event, LV_EVENT_CLICKED, this);
}

void AppStrider::create_ui()
{
    auto avatar = std::make_unique<DefaultAvatar>();
    avatar->init(lv_screen_active());
    if (avatar->getPanel() != nullptr) {
        _avatar_panel = avatar->getPanel()->get();
    }
    GetStackChan().attachAvatar(std::move(avatar));
    GetStackChan().avatar().setEmotion(Emotion::Neutral);
    _last_emotion = static_cast<int>(Emotion::Neutral);

    _panel_menu = make_panel(lv_screen_active(), true);
    bind_request(make_button(_panel_menu, 20, 28, 280, 52, "スタート", kTheme), Request::OpenRun);
    bind_request(make_button(_panel_menu, 20, 96, 280, 52, "旋回調整", kTheme), Request::OpenCalib);
    bind_request(make_button(_panel_menu, 20, 164, 280, 52, "ホームに戻る", kTheme), Request::Home);

    _panel_run = make_panel(lv_screen_active(), false);
    bind_request(make_button(_panel_run, 8, 8, 132, 40, "メニュー", kButtonIdle), Request::OpenMenu);
    _label_hint = make_label(_panel_run, 14);
    lv_obj_set_width(_label_hint, 160);
    lv_obj_align(_label_hint, LV_ALIGN_TOP_RIGHT, -8, 14);
    _label_status = make_label(_panel_run, 168);
    _btn_walk = make_button(_panel_run, 8, 198, 96, 36, "歩く", kTheme);
    _btn_left = make_button(_panel_run, 112, 198, 96, 36, "左", kButtonIdle);
    _btn_right = make_button(_panel_run, 216, 198, 96, 36, "右", kButtonIdle);
    bind_request(_btn_walk, Request::ArmWalk);
    bind_request(_btn_left, Request::ArmLeft);
    bind_request(_btn_right, Request::ArmRight);

    _panel_calib = make_panel(lv_screen_active(), false);
    bind_request(make_button(_panel_calib, 8, 8, 132, 40, "メニュー", kButtonIdle), Request::OpenMenu);
    lv_obj_t* instruction = make_label(_panel_calib, 52);
    lv_label_set_text(instruction, "床に置いてなでる");
    _label_calib_status = make_label(_panel_calib, 168);

    lv_label_set_text(_label_hint, "なでて動く");
    lv_label_set_text(_label_status, "停止");
    lv_label_set_text(_label_calib_status, "");
    _hint_cache = "なでて動く";
    _status_cache = "停止";
    _calib_cache.clear();

    set_hidden(_avatar_panel, true);
    set_hidden(_panel_menu, false);
    set_hidden(_panel_run, true);
    set_hidden(_panel_calib, true);
}

void AppStrider::destroy_ui()
{
    if (_panel_menu != nullptr) {
        lv_obj_delete(_panel_menu);
    }
    if (_panel_run != nullptr) {
        lv_obj_delete(_panel_run);
    }
    if (_panel_calib != nullptr) {
        lv_obj_delete(_panel_calib);
    }
    _panel_menu = nullptr;
    _panel_run = nullptr;
    _panel_calib = nullptr;
    _btn_walk = nullptr;
    _btn_left = nullptr;
    _btn_right = nullptr;
    _label_hint = nullptr;
    _label_status = nullptr;
    _label_calib_status = nullptr;
    _avatar_panel = nullptr;
    _hint_cache.clear();
    _status_cache.clear();
    _calib_cache.clear();
}

void AppStrider::apply_request(Request request)
{
    switch (request) {
        case Request::OpenRun:
            _drive.mode.store(static_cast<int>(strider::DriveMode::Stop));
            _armed = Armed::Walk;
            _screen = Screen::Run;
            break;
        case Request::OpenCalib:
            _drive.mode.store(static_cast<int>(strider::DriveMode::Stop));
            _calib_canceled = false;
            _screen = Screen::Calib;
            break;
        case Request::OpenMenu:
            _drive.mode.store(static_cast<int>(strider::DriveMode::Stop));
            _screen = Screen::Menu;
            break;
        case Request::ArmWalk:
            _armed = Armed::Walk;
            break;
        case Request::ArmLeft:
            _armed = Armed::TurnLeft;
            break;
        case Request::ArmRight:
            _armed = Armed::TurnRight;
            break;
        case Request::Home:
        case Request::None:
            break;
    }
}

void AppStrider::handle_pet()
{
    if (_screen == Screen::Menu) {
        return;
    }

    const int mode = _drive.mode.load();
    if (_screen == Screen::Calib) {
        if (mode == static_cast<int>(strider::DriveMode::Calibrate)) {
            const int calib = _drive.calib.load();
            const bool finished = calib == static_cast<int>(strider::CalibState::Done) ||
                                  calib == static_cast<int>(strider::CalibState::Failed);
            _calib_canceled = !finished;
            _drive.mode.store(static_cast<int>(strider::DriveMode::Stop));
            if (finished) {
                mclog::tagInfo(kTag, "calib return stop");
            } else {
                mclog::tagInfo(kTag, "calib cancel");
            }
            return;
        }
        _calib_canceled = false;
        _drive.mode.store(static_cast<int>(strider::DriveMode::Calibrate));
        mclog::tagInfo(kTag, "calib start");
        return;
    }

    if (mode != static_cast<int>(strider::DriveMode::Stop)) {
        _drive.mode.store(static_cast<int>(strider::DriveMode::Stop));
        mclog::tagInfo(kTag, "stop");
        return;
    }

    if (_armed == Armed::Walk) {
        const int percent = 20 + static_cast<int>(esp_random() % 31);
        const int sign = (esp_random() & 1) != 0 ? 1 : -1;
        _last_percent = percent;
        _last_sign = sign;
        _drive.walkDuty.store(sign * percent * 10);
        _drive.mode.store(static_cast<int>(strider::DriveMode::Walk));
        mclog::tagInfo(kTag, "walk {} {}%", sign > 0 ? "forward" : "back", percent);
        return;
    }

    if (!turn_center_valid()) {
        mclog::tagInfo(kTag, "turn blocked");
        return;
    }
    const auto turn = _armed == Armed::TurnLeft ? strider::DriveMode::TurnLeft : strider::DriveMode::TurnRight;
    _drive.mode.store(static_cast<int>(turn));
    mclog::tagInfo(kTag, "turn {}", turn == strider::DriveMode::TurnLeft ? "left" : "right");
}

void AppStrider::refresh_widgets()
{
    const bool menu = _screen == Screen::Menu;
    const bool run = _screen == Screen::Run;
    const bool calib = _screen == Screen::Calib;
    set_hidden(_panel_menu, !menu);
    set_hidden(_panel_run, !run);
    set_hidden(_panel_calib, !calib);
    set_hidden(_avatar_panel, menu);

    auto paint = [](lv_obj_t* button, bool armed) {
        if (button == nullptr) {
            return;
        }
        const uint32_t color = armed ? kTheme : kButtonIdle;
        lv_obj_set_style_bg_color(button, lv_color_hex(color), 0);
        lv_obj_set_style_bg_color(button, lv_color_hex(color), LV_STATE_PRESSED);
    };
    paint(_btn_walk, _armed == Armed::Walk);
    paint(_btn_left, _armed == Armed::TurnLeft);
    paint(_btn_right, _armed == Armed::TurnRight);

    const int mode = _drive.mode.load();
    const int calib_state = _drive.calib.load();
    const bool returning = _drive.returning.load() != 0;
    Emotion emotion = Emotion::Neutral;

    if (run) {
        if (mode == static_cast<int>(strider::DriveMode::Walk)) {
            emotion = _last_sign > 0 ? Emotion::Happy : Emotion::Sad;
            char text[32];
            std::snprintf(text, sizeof(text), _last_sign > 0 ? "前進 %d%%" : "後退 %d%%", _last_percent);
            set_text(_label_status, _status_cache, text);
        } else if (mode == static_cast<int>(strider::DriveMode::TurnRight)) {
            emotion = Emotion::Doubt;
            set_text(_label_status, _status_cache, "右旋回");
        } else if (mode == static_cast<int>(strider::DriveMode::TurnLeft)) {
            emotion = Emotion::Angry;
            set_text(_label_status, _status_cache, "左旋回");
        } else if (_armed != Armed::Walk && !turn_center_valid()) {
            set_text(_label_status, _status_cache, "未調整");
        } else {
            set_text(_label_status, _status_cache, "停止");
        }
        set_text(_label_hint, _hint_cache, mode == static_cast<int>(strider::DriveMode::Stop) ? "なでて動く" : "なでて止まる");
    } else if (calib) {
        const char* text = "";
        if (mode == static_cast<int>(strider::DriveMode::Calibrate) && returning) {
            text = "戻っています";
            emotion = calib_state == static_cast<int>(strider::CalibState::Failed) ? Emotion::Sad : Emotion::Happy;
        } else if (mode == static_cast<int>(strider::DriveMode::Calibrate)) {
            text = "調整中";
            emotion = Emotion::Doubt;
        } else if (_calib_canceled) {
            text = "中断";
        } else if (calib_state == static_cast<int>(strider::CalibState::Done)) {
            text = "できました";
            emotion = Emotion::Happy;
        } else if (calib_state == static_cast<int>(strider::CalibState::Failed)) {
            text = "失敗";
            emotion = Emotion::Sad;
        }
        set_text(_label_calib_status, _calib_cache, text);
    }

    if (GetStackChan().hasAvatar() && static_cast<int>(emotion) != _last_emotion) {
        GetStackChan().avatar().setEmotion(emotion);
        _last_emotion = static_cast<int>(emotion);
    }
}

void AppStrider::onOpen()
{
    mclog::tagInfo(kTag, "onOpen");
    _screen = Screen::Menu;
    _armed = Armed::Walk;
    _last_sign = 1;
    _last_percent = 0;
    _calib_canceled = false;
    _request.store(static_cast<int>(Request::None));
    _pet_releases.store(0);
    _drive.mode.store(static_cast<int>(strider::DriveMode::Stop));
    _drive.walkDuty.store(0);
    _drive.calib.store(static_cast<int>(strider::CalibState::None));
    _drive.centerDirty.store(0);
    _drive.exitRequested.store(0);
    _drive.returning.store(0);
    _drive.yawPos.store(-1);
    _drive.turnCenter.store(-1);
    load_turn_center();

    auto& motion = GetStackChan().motion();
    motion.yawServo().settleAnimation();
    motion.pitchServo().settleAnimation();
    motion.setActuationEnabled(false);
    motion.yawServo().setAutoTorqueReleaseEnabled(false);

    {
        LvglLockGuard lock;
        create_ui();
    }

    _head_pet_connection = GetHAL().onHeadPetGesture.connect([this](HeadPetGesture gesture) {
        if (gesture == HeadPetGesture::Release) {
            _pet_releases.fetch_add(1);
        }
    });

    strider::start_drive_task(_drive);
}

void AppStrider::onRunning()
{
    const auto request = static_cast<Request>(_request.exchange(static_cast<int>(Request::None)));
    if (request == Request::Home) {
        _drive.mode.store(static_cast<int>(strider::DriveMode::Stop));
        _pet_releases.store(0);
        close();
        return;
    }
    if (request != Request::None) {
        apply_request(request);
    }

    int pets = _pet_releases.exchange(0);
    if (pets > 4) {
        pets = 4;
    }
    for (int i = 0; i < pets; i++) {
        handle_pet();
    }

    {
        LvglLockGuard lock;
        refresh_widgets();
    }
    save_center_if_dirty();
}

void AppStrider::onClose()
{
    mclog::tagInfo(kTag, "onClose");
    if (_head_pet_connection != -1) {
        GetHAL().onHeadPetGesture.disconnect(_head_pet_connection);
        _head_pet_connection = -1;
    }

    strider::join_drive_task(_drive);

    auto& motion = GetStackChan().motion();
    motion.yawServo().settleAnimation();
    motion.pitchServo().settleAnimation();
    motion.setActuationEnabled(true);
    motion.yawServo().setAutoTorqueReleaseEnabled(true);

    LvglLockGuard lock;
    destroy_ui();
    if (GetStackChan().hasAvatar()) {
        GetStackChan().resetAvatar();
    }
}
