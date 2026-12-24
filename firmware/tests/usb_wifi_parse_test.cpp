/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */
#include "usb_wifi_parse.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

void fail(const std::string& label)
{
    std::cerr << label << '\n';
    std::exit(1);
}

void expect(bool value, const std::string& label)
{
    if (!value) {
        fail(label);
    }
}

}  // namespace

int main()
{
    {
        const auto command = parse_usb_wifi_line("wifi set VenueWifi secret");
        expect(command.type == UsbWifiCommandType::Set, "plain set type");
        expect(command.ssid == "VenueWifi", "plain ssid");
        expect(command.password == "secret", "plain password");
    }
    {
        const auto command = parse_usb_wifi_line("wifi set \"Cafe WiFi\" \"pass word\"");
        expect(command.type == UsbWifiCommandType::Set, "quoted set type");
        expect(command.ssid == "Cafe WiFi", "quoted ssid");
        expect(command.password == "pass word", "quoted password");
    }
    {
        const auto command = parse_usb_wifi_line("wifi set OpenNet \"\"");
        expect(command.type == UsbWifiCommandType::Set, "open network type");
        expect(command.ssid == "OpenNet", "open ssid");
        expect(command.password.empty(), "open password");
    }
    {
        const auto command = parse_usb_wifi_line("wifi set \"Quote\\\"Net\" \"p\\\\w\"");
        expect(command.type == UsbWifiCommandType::Set, "escaped set type");
        expect(command.ssid == "Quote\"Net", "escaped ssid");
        expect(command.password == "p\\w", "escaped password");
    }
    {
        const auto command = parse_usb_wifi_line("wifi help");
        expect(command.type == UsbWifiCommandType::Help, "help type");
    }
    {
        const auto command = parse_usb_wifi_line("   ");
        expect(command.type == UsbWifiCommandType::None, "empty line");
    }
    {
        const auto command = parse_usb_wifi_line("wifi set Cafe WiFi secret");
        expect(command.type == UsbWifiCommandType::Error, "unquoted spaces rejected");
    }
    {
        const auto command = parse_usb_wifi_line("wifi set \"Cafe WiFi\" secret");
        expect(command.type == UsbWifiCommandType::Set, "quoted ssid with unquoted password");
        expect(command.ssid == "Cafe WiFi", "mixed quote ssid");
    }
    {
        const auto command = parse_usb_wifi_line("wifi set \"unterminated");
        expect(command.type == UsbWifiCommandType::Error, "unclosed quote");
    }
    {
        const auto command = parse_usb_wifi_line("wifi set " + std::string(33, 'a') + " secret");
        expect(command.type == UsbWifiCommandType::Error, "ssid too long");
    }
    {
        const auto command = parse_usb_wifi_line("wifi set VenueWifi " + std::string(65, 'b'));
        expect(command.type == UsbWifiCommandType::Error, "password too long");
    }

    std::cout << "usb_wifi_parse_test passed\n";
    return 0;
}
