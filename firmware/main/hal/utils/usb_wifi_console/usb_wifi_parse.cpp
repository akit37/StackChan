/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */
#include "usb_wifi_parse.h"

namespace {

constexpr size_t kMaxSsidBytes     = 32;
constexpr size_t kMaxPasswordBytes = 64;

bool is_space(char ch)
{
    return ch == ' ' || ch == '\t';
}

}  // namespace

bool tokenize_usb_wifi_line(const std::string& line, std::vector<std::string>& tokens, std::string& error)
{
    tokens.clear();
    error.clear();

    std::string current;
    bool in_token  = false;
    bool in_quotes = false;

    for (size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (ch == '\r' || ch == '\n') {
            break;
        }

        if (in_quotes) {
            if (ch == '\\' && i + 1 < line.size()) {
                const char next = line[i + 1];
                if (next == '"' || next == '\\') {
                    current.push_back(next);
                    ++i;
                    continue;
                }
            }
            if (ch == '"') {
                in_quotes = false;
                continue;
            }
            current.push_back(ch);
            continue;
        }

        if (is_space(ch)) {
            if (in_token) {
                tokens.push_back(current);
                current.clear();
                in_token = false;
            }
            continue;
        }

        if (ch == '"') {
            in_quotes = true;
            in_token  = true;
            continue;
        }

        in_token = true;
        current.push_back(ch);
    }

    if (in_quotes) {
        error = "Unclosed quote. Wrap SSIDs or passwords that contain spaces in double quotes.";
        tokens.clear();
        return false;
    }
    if (in_token) {
        tokens.push_back(current);
    }
    return true;
}

UsbWifiCommand parse_usb_wifi_line(const std::string& line)
{
    UsbWifiCommand command;
    std::vector<std::string> tokens;
    std::string error;
    if (!tokenize_usb_wifi_line(line, tokens, error)) {
        command.type  = UsbWifiCommandType::Error;
        command.error = error;
        return command;
    }
    if (tokens.empty()) {
        return command;
    }

    if (tokens[0] == "help" || (tokens[0] == "wifi" && tokens.size() == 2 && tokens[1] == "help") ||
        (tokens.size() == 1 && tokens[0] == "wifi")) {
        command.type = UsbWifiCommandType::Help;
        return command;
    }

    if (tokens[0] != "wifi" || tokens.size() < 2 || tokens[1] != "set") {
        command.type  = UsbWifiCommandType::Error;
        command.error = "Unknown command. Use: wifi set <ssid> <password>";
        return command;
    }

    if (tokens.size() != 4) {
        command.type  = UsbWifiCommandType::Error;
        command.error = "Usage: wifi set <ssid> <password>. Quote values that contain spaces. Use \"\" for an open network.";
        return command;
    }

    command.ssid     = tokens[2];
    command.password = tokens[3];

    if (command.ssid.empty() || command.ssid.size() > kMaxSsidBytes || command.ssid.find('\0') != std::string::npos) {
        command.type  = UsbWifiCommandType::Error;
        command.error = "Wi-Fi SSID must contain 1-32 bytes.";
        return command;
    }
    if (command.password.size() > kMaxPasswordBytes || command.password.find('\0') != std::string::npos) {
        command.type  = UsbWifiCommandType::Error;
        command.error = "Wi-Fi password must contain at most 64 bytes.";
        return command;
    }

    command.type = UsbWifiCommandType::Set;
    return command;
}
