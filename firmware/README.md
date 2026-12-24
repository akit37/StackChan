
## Build

### Fetch Dependencies

```bash
python3 ./fetch_repos.py
```

### Tool Chains

[ESP-IDF v6.1](https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32s3/index.html)

### Build

```bash
idf.py build
```

### Host-side tests

The motion coordinate helpers can be tested without ESP-IDF hardware:

```bash
cmake -S tests -B build-host-tests
cmake --build build-host-tests
ctest --test-dir build-host-tests --output-on-failure
```

### Flash

```bash
idf.py flash
```

### USB Wi-Fi setup from a Mac

The SoftAP portal (`StackChan-XXXX` / `http://192.168.4.1`) is still available. To keep the Mac on the venue Wi-Fi, connect CoreS3 over USB-C and run the interactive helper:

```bash
bash firmware/scripts/macos_usb_wifi_setup.sh
```

The script lists `/dev/cu.usbmodem*` devices, reads the current SSID when macOS allows it, loads the saved password from the keychain without printing it, and sends a quoted `wifi set` command. After the reboot, open a network app such as AI Agent. The launcher does not start station mode by itself.

Manual serial fallback:

```bash
ls /dev/cu.usbmodem*
screen /dev/cu.usbmodemXXXX 115200
```

Then type:

```text
wifi set VenueWifi secret
wifi set "Cafe WiFi" "pass word"
wifi set "InternationalRescue#1" "pass word"
wifi help
```

Leave `screen` with Ctrl-A then K. StackChan stores the credentials in the existing `wifi` NVS namespace and reboots. Other NVS data is left intact. Open a network app such as AI Agent afterward so station mode can start.

Limits:

- ESP32-S3 is 2.4 GHz only. A 5 GHz-only SSID will not join.
- Unquoted SSIDs and passwords cannot contain spaces. Quote those values.
- SSID is 1-32 bytes; password is at most 64 bytes. Use `""` for an open network.
- WPA2-Enterprise and captive-portal login pages are not supported.
- USB setup does not verify the password before reboot. If association fails, use SETUP → Change Wi-Fi or send `wifi set` again.
