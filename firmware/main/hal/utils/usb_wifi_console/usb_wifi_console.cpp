/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */
#include "usb_wifi_console.h"
#include "usb_wifi_parse.h"

#include <cstring>
#include <string>
#include <string_view>

#include <driver/usb_serial_jtag.h>
#include <driver/usb_serial_jtag_vfs.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <mooncake_log.h>
#include <ssid_manager.h>

namespace {

constexpr std::string_view kTag          = "UsbWifi";
constexpr size_t kMaxLineBytes           = 192;
constexpr TickType_t kReadWaitTicks      = pdMS_TO_TICKS(50);
constexpr TickType_t kRebootDelayTicks   = pdMS_TO_TICKS(200);

bool _started = false;

void write_usb(const char* text)
{
    if (text == nullptr) {
        return;
    }
    const size_t len = std::strlen(text);
    if (len == 0) {
        return;
    }
    usb_serial_jtag_write_bytes(text, len, pdMS_TO_TICKS(100));
}

void write_usb_line(const std::string& text)
{
    write_usb(text.c_str());
    write_usb("\r\n");
}

void print_help()
{
    write_usb_line("USB Wi-Fi setup");
    write_usb_line("  wifi set <ssid> <password>");
    write_usb_line("  wifi help");
    write_usb_line("Quote values that contain spaces, for example:");
    write_usb_line("  wifi set \"Cafe WiFi\" \"pass word\"");
    write_usb_line("Use \"\" as the password for an open network.");
    write_usb_line("Credentials are stored in the existing wifi NVS namespace.");
    write_usb_line("SETUP -> Change Wi-Fi still uses StackChan World over Bluetooth.");
}

void apply_wifi_set(const UsbWifiCommand& command)
{
    // Same credential store the official Wi-Fi station uses. AddSsid updates only
    // the wifi NVS namespace and leaves servo, timezone, and other keys intact.
    SsidManager::GetInstance().AddSsid(command.ssid, command.password);
    mclog::tagInfo(kTag, "saved Wi-Fi SSID {}", command.ssid);
    write_usb_line("Saved Wi-Fi SSID [" + command.ssid + "]. Rebooting into station mode...");
    vTaskDelay(kRebootDelayTicks);
    esp_restart();
}

void handle_line(const std::string& line)
{
    const UsbWifiCommand command = parse_usb_wifi_line(line);
    switch (command.type) {
        case UsbWifiCommandType::None:
            return;
        case UsbWifiCommandType::Help:
            print_help();
            return;
        case UsbWifiCommandType::Error:
            write_usb_line(command.error);
            return;
        case UsbWifiCommandType::Set:
            apply_wifi_set(command);
            return;
    }
}

void console_task(void*)
{
    write_usb_line("");
    write_usb_line("USB Wi-Fi console ready. Type: wifi help");

    std::string line;
    line.reserve(kMaxLineBytes);

    while (true) {
        uint8_t ch = 0;
        const int n = usb_serial_jtag_read_bytes(&ch, 1, kReadWaitTicks);
        if (n <= 0) {
            continue;
        }

        if (ch == '\r' || ch == '\n') {
            write_usb("\r\n");
            handle_line(line);
            line.clear();
            continue;
        }

        if (ch == 0x08 || ch == 0x7f) {
            if (!line.empty()) {
                line.pop_back();
                write_usb("\b \b");
            }
            continue;
        }

        if (ch < 0x20) {
            continue;
        }

        if (line.size() + 1 >= kMaxLineBytes) {
            write_usb_line("Line too long.");
            line.clear();
            continue;
        }

        line.push_back(static_cast<char>(ch));
        usb_serial_jtag_write_bytes(&ch, 1, pdMS_TO_TICKS(20));
    }
}

}  // namespace

void start_usb_wifi_console()
{
    if (_started) {
        return;
    }

    usb_serial_jtag_driver_config_t cfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    const esp_err_t install_err         = usb_serial_jtag_driver_install(&cfg);
    if (install_err != ESP_OK && install_err != ESP_ERR_INVALID_STATE) {
        mclog::tagError(kTag, "USB Serial/JTAG driver install failed: {}", esp_err_to_name(install_err));
        return;
    }
    usb_serial_jtag_vfs_use_driver();

    const BaseType_t created =
        xTaskCreate(console_task, "usb_wifi", 4096, nullptr, 4, nullptr);
    if (created != pdPASS) {
        mclog::tagError(kTag, "failed to start USB Wi-Fi console task");
        return;
    }

    _started = true;
    mclog::tagInfo(kTag, "USB Wi-Fi console started");
}
