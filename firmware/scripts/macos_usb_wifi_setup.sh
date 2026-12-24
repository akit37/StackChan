#!/bin/bash
# Usage: bash firmware/scripts/macos_usb_wifi_setup.sh
# Interactive macOS helper that sends USB Wi-Fi credentials to StackChan.

set -eu

BAUD=115200
MAX_SSID_BYTES=32
MAX_PASSWORD_BYTES=64
MAX_LINE_BYTES=192
READY_TIMEOUT_SEC=25
SAVE_TIMEOUT_SEC=15

PORTS=()
SELECTED_PORTS=()
SSID=""
PASSWORD=""
WIFI_COMMAND=""
SERIAL_FD=""
SERIAL_PORT=""
SERIAL_BUF=""

usage() {
    echo "Usage: bash firmware/scripts/macos_usb_wifi_setup.sh"
    echo "Keep this Mac on the target 2.4 GHz Wi-Fi, connect CoreS3 over USB-C, then run the script."
}

die() {
    echo "Error: $*" >&2
    exit 1
}

byte_len() {
    printf '%s' "$1" | wc -c | tr -d ' '
}

is_macos() {
    [ "$(uname -s)" = "Darwin" ]
}

escape_wifi_arg() {
    local value=$1
    value=${value//\\/\\\\}
    value=${value//\"/\\\"}
    printf '%s' "$value"
}

build_wifi_set_command() {
    local ssid=$1
    local password=$2
    printf 'wifi set "%s" "%s"' "$(escape_wifi_arg "$ssid")" "$(escape_wifi_arg "$password")"
}

ssid_is_readable() {
    local ssid=$1
    [ -n "$ssid" ] || return 1
    case "$ssid" in
        "<redacted>"|"<redacted SSID>"|"redacted")
            return 1
            ;;
    esac
    return 0
}

wifi_interface() {
    local iface=""
    iface=$(networksetup -listallhardwareports 2>/dev/null | awk '
        $0 ~ /Hardware Port: (Wi-Fi|AirPort)/ { getline; if ($1 == "Device:") { print $2; exit } }
    ')
    if [ -n "$iface" ]; then
        printf '%s' "$iface"
        return 0
    fi
    printf '%s' "en0"
}

read_current_ssid() {
    local iface ssid="" summary profiler

    iface=$(wifi_interface)

    ssid=$(networksetup -getairportnetwork "$iface" 2>/dev/null | sed -n 's/^Current Wi-Fi Network: //p')
    if ssid_is_readable "$ssid"; then
        printf '%s' "$ssid"
        return 0
    fi

    summary=$(ipconfig getsummary "$iface" 2>/dev/null || true)
    ssid=$(printf '%s\n' "$summary" | awk -F ' : ' '/ SSID : / { print $2; exit }')
    if ssid_is_readable "$ssid"; then
        printf '%s' "$ssid"
        return 0
    fi

    profiler=$(system_profiler SPAirPortDataType 2>/dev/null || true)
    ssid=$(printf '%s\n' "$profiler" | awk '
        /Current Network Information:/ { in_current=1; next }
        in_current && /^[[:space:]]+[^:]+:$/ {
            name=$0
            sub(/^[[:space:]]+/, "", name)
            sub(/:$/, "", name)
            print name
            exit
        }
    ')
    if ssid_is_readable "$ssid"; then
        printf '%s' "$ssid"
        return 0
    fi

    return 1
}

read_keychain_password() {
    local ssid=$1
    local password=""

    password=$(security find-generic-password -D "AirPort network password" -a "$ssid" -w 2>/dev/null) && {
        printf '%s' "$password"
        return 0
    }
    password=$(security find-generic-password -s "AirPort" -a "$ssid" -w 2>/dev/null) && {
        printf '%s' "$password"
        return 0
    }
    return 1
}

prompt_password() {
    local password=""
    local confirm=""

    while true; do
        printf 'Wi-Fi password (input hidden, empty for an open network): ' >&2
        IFS= read -r -s password
        printf '\n' >&2
        if [ "$(byte_len "$password")" -le "$MAX_PASSWORD_BYTES" ]; then
            printf '%s' "$password"
            return 0
        fi
        echo "Password must contain at most ${MAX_PASSWORD_BYTES} bytes." >&2
        printf 'Try again? [Y/n] ' >&2
        IFS= read -r confirm
        case "$confirm" in
            n|N|no|NO) return 1 ;;
        esac
    done
}

prompt_ssid() {
    local detected=$1
    local typed=""

    if [ -n "$detected" ]; then
        echo "Current Wi-Fi SSID: ${detected}" >&2
        printf 'Press Enter to use this SSID, or type another: ' >&2
        IFS= read -r typed
        if [ -z "$typed" ]; then
            typed=$detected
        fi
    else
        echo "macOS did not allow this script to read the current Wi-Fi SSID." >&2
        printf 'Type the 2.4 GHz SSID StackChan should join: ' >&2
        IFS= read -r typed
    fi

    printf '%s' "$typed"
}

validate_credentials() {
    local ssid=$1
    local password=$2
    local command=$3
    local ssid_bytes password_bytes command_bytes

    ssid_bytes=$(byte_len "$ssid")
    password_bytes=$(byte_len "$password")
    command_bytes=$(byte_len "$command")

    if [ "$ssid_bytes" -lt 1 ] || [ "$ssid_bytes" -gt "$MAX_SSID_BYTES" ]; then
        die "Wi-Fi SSID must contain 1-${MAX_SSID_BYTES} bytes."
    fi
    if [ "$password_bytes" -gt "$MAX_PASSWORD_BYTES" ]; then
        die "Wi-Fi password must contain at most ${MAX_PASSWORD_BYTES} bytes."
    fi
    if [ "$command_bytes" -ge "$MAX_LINE_BYTES" ]; then
        die "Quoted wifi set command is too long for the USB console."
    fi
}

list_usb_ports() {
    local port
    PORTS=()
    # macOS bash 3.2 has no nullglob by default in this form; test the glob.
    for port in /dev/cu.usbmodem*; do
        if [ -e "$port" ]; then
            PORTS[${#PORTS[@]}]=$port
        fi
    done
}

choose_ports() {
    local i choice count

    list_usb_ports
    count=${#PORTS[@]}
    if [ "$count" -eq 0 ]; then
        die "No /dev/cu.usbmodem* devices found. Connect CoreS3 over USB-C and try again."
    fi

    echo "Connected USB serial devices:"
    i=0
    while [ "$i" -lt "$count" ]; do
        echo "  $((i + 1))) ${PORTS[$i]}"
        i=$((i + 1))
    done
    echo "  a) All connected devices"

    while true; do
        printf 'Select a device number, or a for all: '
        IFS= read -r choice
        case "$choice" in
            a|A|all|ALL)
                SELECTED_PORTS=("${PORTS[@]}")
                return 0
                ;;
        esac
        if [ "$choice" -ge 1 ] 2>/dev/null && [ "$choice" -le "$count" ]; then
            SELECTED_PORTS=("${PORTS[$((choice - 1))]}")
            return 0
        fi
        echo "Enter a listed number or a."
    done
}

close_serial() {
    if [ -n "$SERIAL_FD" ]; then
        eval "exec ${SERIAL_FD}<&-"
        eval "exec ${SERIAL_FD}>&-"
        SERIAL_FD=""
    fi
    SERIAL_PORT=""
    SERIAL_BUF=""
}

open_serial() {
    local port=$1

    close_serial
    if [ ! -e "$port" ]; then
        echo "  ${port} is not available."
        return 1
    fi
    if ! stty -f "$port" "$BAUD" cs8 -cstopb -parenb raw -echo clocal cread >/dev/null 2>&1; then
        echo "  Could not configure ${port}. Close screen or another serial monitor and retry."
        return 1
    fi

    SERIAL_FD=3
    SERIAL_PORT=$port
    SERIAL_BUF=""
    # Opening USB Serial/JTAG can reset CoreS3. Keep the descriptor open.
    if ! eval "exec ${SERIAL_FD}<>\"\$port\""; then
        echo "  Could not open ${port}."
        SERIAL_FD=""
        SERIAL_PORT=""
        return 1
    fi
    return 0
}

serial_read_some() {
    local chunk=""
    # bash 3.2 read -n can pull a short burst from the already configured port.
    if IFS= read -r -n 128 -t 1 -u "$SERIAL_FD" chunk; then
        SERIAL_BUF="${SERIAL_BUF}${chunk}"
        return 0
    fi
    if [ -n "$chunk" ]; then
        SERIAL_BUF="${SERIAL_BUF}${chunk}"
        return 0
    fi
    return 1
}

serial_contains() {
    case "$SERIAL_BUF" in
        *"$1"*) return 0 ;;
    esac
    return 1
}

wait_for_console() {
    local deadline=$((SECONDS + READY_TIMEOUT_SEC))

    echo "  Waiting for the USB Wi-Fi console..."
    while [ "$SECONDS" -lt "$deadline" ]; do
        serial_read_some || true
        if serial_contains "USB Wi-Fi console ready"; then
            echo "  Console is ready."
            return 0
        fi
    done
    echo "  Console ready message was not seen. Sending the command anyway."
    return 0
}

redact_serial() {
    local text=$1
    if [ -n "$PASSWORD" ]; then
        text=${text//"$PASSWORD"/********}
    fi
    printf '%s' "$text"
}

wait_for_save() {
    local deadline=$((SECONDS + SAVE_TIMEOUT_SEC))
    local snippet=""

    while [ "$SECONDS" -lt "$deadline" ]; do
        serial_read_some || true
        if serial_contains "Saved Wi-Fi SSID"; then
            echo "  Saved SSID [${SSID}] and rebooting."
            return 0
        fi
        if serial_contains "Wi-Fi SSID must" || serial_contains "Wi-Fi password must" || serial_contains "Unclosed quote" || serial_contains "Unknown command" || serial_contains "Usage: wifi set"; then
            snippet=$(redact_serial "$SERIAL_BUF")
            echo "  Device rejected the command."
            printf '%s\n' "$snippet" | tr '\r' '\n' | grep -E 'Wi-Fi |Unclosed|Unknown|Usage:' || true
            return 1
        fi
    done

    echo "  Timed out waiting for the device to save the SSID."
    return 1
}

send_to_port() {
    local port=$1

    echo "Configuring ${port}..."
    if ! open_serial "$port"; then
        return 1
    fi
    wait_for_console
    # Ignore boot and help text so later status checks only see the reply.
    SERIAL_BUF=""
    # Firmware echoes typed characters. Do not print the command or the echo.
    printf '%s\n' "$WIFI_COMMAND" >&"$SERIAL_FD"
    if wait_for_save; then
        close_serial
        return 0
    fi
    close_serial
    return 1
}

main() {
    local detected=""
    local port
    local failures=0
    local successes=0

    if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
        usage
        exit 0
    fi

    if ! is_macos; then
        die "This script runs on macOS."
    fi

    echo "StackChan USB Wi-Fi setup"
    echo "Keep this Mac on the target 2.4 GHz Wi-Fi. ESP32-S3 cannot join a 5 GHz-only network."
    echo

    choose_ports

    detected=$(read_current_ssid || true)
    SSID=$(prompt_ssid "$detected")
    if [ -z "$SSID" ]; then
        die "SSID is required."
    fi

    if PASSWORD=$(read_keychain_password "$SSID"); then
        echo "Using the saved keychain password for [${SSID}]."
    else
        echo "No keychain password was available for [${SSID}]."
        PASSWORD=$(prompt_password) || die "Password entry cancelled."
    fi

    WIFI_COMMAND=$(build_wifi_set_command "$SSID" "$PASSWORD")
    validate_credentials "$SSID" "$PASSWORD" "$WIFI_COMMAND"

    echo
    echo "Sending wifi set for SSID [${SSID}] to ${#SELECTED_PORTS[@]} device(s)."
    for port in "${SELECTED_PORTS[@]}"; do
        if send_to_port "$port"; then
            successes=$((successes + 1))
        else
            failures=$((failures + 1))
        fi
    done

    PASSWORD=""
    WIFI_COMMAND=""

    echo
    if [ "$successes" -gt 0 ]; then
        echo "Credentials were saved. The launcher does not start station mode by itself."
        echo "Open a network app such as AI Agent on StackChan so it can join [${SSID}]."
    fi
    if [ "$failures" -gt 0 ]; then
        die "${failures} device(s) did not confirm the Wi-Fi save."
    fi
}

if [ "${MACOS_USB_WIFI_SETUP_LIB:-}" != "1" ]; then
    trap close_serial EXIT
    main "$@"
fi
