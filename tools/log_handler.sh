#!/bin/bash
# Copyright (C) 2026 ItsJokerZz
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the
# Free Software Foundation; either version 3, or (at your option) any
# later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; see the file COPYING. If not, see
# <http://www.gnu.org/licenses/>.

LOG_TZ="${LOG_TZ:-America/New_York}"
[[ -e "/usr/share/zoneinfo/$LOG_TZ" ]] || LOG_TZ=""

if printf -v __ts_probe '%(%H)T' -1 2>/dev/null; then
    if [[ -n "$LOG_TZ" ]]; then
        log_ts() { TZ="$LOG_TZ" printf -v TS '%(%I:%M:%S %p)T' -1; }
    else
        log_ts() { printf -v TS '%(%I:%M:%S %p)T' -1; }
    fi
elif [[ -n "$LOG_TZ" ]]; then
    log_ts() { TS="$(TZ="$LOG_TZ" date '+%I:%M:%S %p')"; }
else
    log_ts() { TS="$(date '+%I:%M:%S %p')"; }
fi
unset __ts_probe

if [[ -z "${LOG_COLOR-}" ]]; then
    if [[ -n "${NO_COLOR-}" ]]; then
        LOG_COLOR=0
    elif [[ -n "${FORCE_COLOR-}" ]]; then
        LOG_COLOR=1
    elif [[ -t 1 && "${TERM:-dumb}" != dumb ]]; then
        LOG_COLOR=1
    else
        LOG_COLOR=0
    fi
fi

case "$LOG_COLOR" in
    1|always|yes|true) LOG_COLOR=1 ;;
    *) LOG_COLOR=0 ;;
esac
export LOG_COLOR

NONE=$'\033[0m'
BOLD=$'\033[1m'
DIM=$'\033[2m'
RED=$'\033[0;31m'
GREEN=$'\033[0;32m'
YELLOW=$'\033[0;33m'
BLUE=$'\033[0;94m'
MAGENTA=$'\033[0;35m'
CYAN=$'\033[0;36m'
BRED=$'\033[1;31m'
BGREEN=$'\033[1;32m'
BYELLOW=$'\033[1;33m'

if [[ "$LOG_COLOR" != 1 ]]; then
    NONE="" BOLD="" DIM="" RED="" GREEN="" YELLOW="" BLUE="" MAGENTA="" CYAN="" BRED="" BGREEN="" BYELLOW=""
fi

LOG_LABEL_W=13
LOG_CONT_W=21

log_set_level() {
    case "${1,,}" in
        debug|verbose) LOG_LV=10 ;;
        info|quiet) LOG_LV=20 ;;
        warn|warning) LOG_LV=30 ;;
        error) LOG_LV=40 ;;
        *) LOG_LV=15 ;;
    esac
}

log_set_level "${LOG_LEVEL-}"
[[ -n "${LOG_LEVEL-}" ]] && export LOG_LEVEL

log_fit() {
    local text="$1" width="$2" head tail
    FIT="$text"
    (( ${#text} > width )) || return 0
    head=$(( (width - 3) * 2 / 5 ))
    tail=$(( width - 3 - head ))
    FIT="${text:0:head}...${text: -tail}"
}

log_line() {
    local level="$1" color="$2" tag="$3" msg="$4" label="${5-}" room
    (( LOG_LV <= level )) || return 0
    if (( level == 15 || level == 20 )); then
        room=$((LOG_COLS - 22))
        [[ -n "$label" ]] && room=$((room - LOG_LABEL_W - 1))
        (( room < 40 )) && room=40
        log_fit "$msg" "$room"
        msg="$FIT"
    fi
    log_ts
    if [[ -n "$label" ]]; then
        printf '%s %s%-9s%s %-*s %s\n' "$TS" "$color" "[$tag]" "$NONE" "$LOG_LABEL_W" "$label" "${msg:0:3000}"
    else
        printf '%s %s%-9s%s %s\n' "$TS" "$color" "[$tag]" "$NONE" "${msg:0:3000}"
    fi
}

log_info() { log_line 20 "$CYAN" INFO "$1" "${2-}"; }

log_warn() { log_line 30 "$YELLOW" WARN "$1" "${2-}"; }

log_error() { log_line 40 "$RED" ERROR "$1" "${2-}"; }

log_debug() { log_line 10 "$MAGENTA" DEBUG "$1" "${2-}"; }

log_success() { log_line 20 "$GREEN" SUCCESS "$1" "${2-}"; }

log_step() { log_line 15 "${4:-$BLUE}" "$1" "$3" "${2-}"; }

log_cont() {
    local level="$1" label="$2" text="$3"
    (( LOG_LV <= level )) || return 0
    if [[ -n "$label" ]]; then
        printf '%*s %-*s %s\n' "$LOG_CONT_W" '' "$LOG_LABEL_W" "$label" "${text:0:3000}"
    else
        printf '%*s %s\n' "$LOG_CONT_W" '' "${text:0:3000}"
    fi
}

term_cols() {
    local c=""
    if [[ -t 0 || -t 1 || -t 2 ]]; then
        shopt -s checkwinsize
        /bin/true 2>/dev/null
        c="$COLUMNS"
        if [[ ! "$c" =~ ^[0-9]+$ ]] || (( c < 20 )); then
            c="$(stty size 2>/dev/null </dev/tty)"
            c="${c##* }"
        fi
    fi
    if [[ ! "$c" =~ ^[0-9]+$ ]] || (( c < 20 )); then
        c="${LOG_COLS:-100}"
        [[ "$c" =~ ^[0-9]+$ ]] && (( c >= 20 )) || c=100
    fi
    (( c > 120 )) && c=120
    LOG_COLS="$c"
}

[[ "${LOG_COLS-}" =~ ^[0-9]+$ ]] || term_cols
export LOG_COLS

log_separator() {
    (( LOG_LV <= 20 )) || return 0
    local width="$LOG_COLS"
    (( width > 100 )) && width=100
    if [[ "${#SEP_LINE}" != "$width" ]]; then
        printf -v SEP_LINE '%*s' "$width" ''
        SEP_LINE="${SEP_LINE// /-}"
    fi
    printf '%s%s%s\n' "$DIM" "$SEP_LINE" "$NONE"
}

now_cs() {
    local up _
    if [[ -r /proc/uptime ]] && read -r up _ < /proc/uptime && [[ "$up" == *.* ]]; then
        LOG_NOW=$((10#${up/./}))
    else
        LOG_NOW=$((SECONDS * 100))
    fi
}

fmt_dur() {
    local cs="$1" s
    (( cs < 0 )) && cs=0
    if (( cs < 6000 )); then
        printf -v FMT '%d.%ds' $((cs / 100)) $((cs % 100 / 10))
        return
    fi
    s=$((cs / 100))
    if (( s >= 3600 )); then
        printf -v FMT '%dh %02dm %02ds' $((s / 3600)) $((s % 3600 / 60)) $((s % 60))
    else
        printf -v FMT '%dm %02ds' $((s / 60)) $((s % 60))
    fi
}

human_size() {
    local b="$1" t
    if (( b >= 1048576 )); then
        t=$(( (b * 10 + 524288) / 1048576 ))
        printf -v HS '%d.%d MB' $((t / 10)) $((t % 10))
    elif (( b >= 1024 )); then
        t=$(( (b * 10 + 512) / 1024 ))
        printf -v HS '%d.%d KB' $((t / 10)) $((t % 10))
    else
        HS="$b B"
    fi
}

log_blank() {
    (( LOG_LV <= 15 )) && echo
    return 0
}

log_open() {
    local file="$1" teeopt=()
    command -v tee >/dev/null 2>&1 && command -v sed >/dev/null 2>&1 || return 1
    [[ -e /dev/fd/0 ]] || exec 0</dev/null
    [[ -e /dev/fd/1 ]] || exec 1>/dev/null
    [[ -e /dev/fd/2 ]] || exec 2>/dev/null
    tee --help 2>&1 | grep -q -- '--output-error' && teeopt=(-p)
    exec 4>&1 5>&2
    exec 3> >(trap '' INT TERM HUP; exec sed -u 's/\x1b\[[0-9;]*[A-Za-z]//g; s/\r//g' >> "$file")
    LOG_SED_PID=$!
    exec > >(trap '' INT TERM HUP; exec tee "${teeopt[@]}" /dev/fd/3)
    LOG_TEE_PID=$!
    exec 2>&1
}

log_close() {
    [[ -n "${LOG_TEE_PID-}" ]] || return 0
    exec 1>&4 2>&5
    wait "$LOG_TEE_PID" 2>/dev/null
    exec 3>&-
    wait "$LOG_SED_PID" 2>/dev/null
    exec 4>&- 5>&-
    LOG_TEE_PID=""
}
