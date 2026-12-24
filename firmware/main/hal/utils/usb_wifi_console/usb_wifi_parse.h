/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <string>
#include <vector>

enum class UsbWifiCommandType {
    None,
    Help,
    Set,
    Error,
};

struct UsbWifiCommand {
    UsbWifiCommandType type = UsbWifiCommandType::None;
    std::string ssid;
    std::string password;
    std::string error;
};

// Split a console line into tokens. Double quotes group spaces; \" and \\ are
// the only supported escapes. Returns false when a quote is left open.
bool tokenize_usb_wifi_line(const std::string& line, std::vector<std::string>& tokens, std::string& error);

UsbWifiCommand parse_usb_wifi_line(const std::string& line);
