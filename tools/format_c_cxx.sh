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

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 1

source "$ROOT/tools/log_handler.sh"

CLANG_FORMAT="/usr/bin/clang-format"
DOS2UNIX="/usr/bin/dos2unix"

case "${1,,}" in
    ps4) PLATFORMS=(PS4) ;;
    ps5) PLATFORMS=(PS5) ;;
    ""|all) PLATFORMS=(PS4 PS5) ;;
    *) log_error "Unknown system '$1', expected ps4, ps5 or all"; exit 1 ;;
esac

if [ ! -x "$CLANG_FORMAT" ]; then
    log_error "clang-format not found at $CLANG_FORMAT"
    exit 1
fi

if [ ! -x "$DOS2UNIX" ]; then
    log_error "dos2unix not found at $DOS2UNIX"
    exit 1
fi

SOURCE_DIRS=()

for dir in common bootstrapper daemon shellui; do
    [[ -d "source/$dir" ]] && SOURCE_DIRS+=("source/$dir")
done

for platform in "${PLATFORMS[@]}"; do
    [[ -d "source/$platform" ]] && SOURCE_DIRS+=("source/$platform")
done

if (( ${#SOURCE_DIRS[@]} == 0 )); then
    log_error "No source directories found to format"
    exit 1
fi

cleanup_temps() {
    find "${SOURCE_DIRS[@]}" -type f -name 'd2utmp??????' -delete 2>/dev/null
}

try_cmd() {
    local attempt
    TRY_ERR=""
    for attempt in 1 2 3; do
        TRY_ERR="$("$@" 2>&1)" && return 0
        cleanup_temps
        sleep 0.5
    done
    return 1
}

trap cleanup_temps EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

cleanup_temps

log_info "Formatting ${PLATFORMS[*]} sources"

total=0
failed=0

while IFS= read -r -d '' file; do

    total=$((total + 1))
    log_debug "Formatting file: $file"

    if LC_ALL=C grep -q $'\r' "$file" && ! try_cmd "$DOS2UNIX" "$file"; then
        log_error "dos2unix failed: $file"
        log_cont 40 "" "${TRY_ERR%%$'\n'*}"
        failed=$((failed + 1))
        continue
    fi

    if ! try_cmd "$CLANG_FORMAT" -i "$file"; then
        log_error "clang-format failed: $file"
        log_cont 40 "" "${TRY_ERR%%$'\n'*}"
        failed=$((failed + 1))
        continue
    fi
done < <(find "${SOURCE_DIRS[@]}" -type f \( -name "*.c" -o -name "*.cpp" -o -name "*.h" -o -name "*.hpp" \) -print0)

if (( failed )); then
    log_error "Formatted $((total - failed)) of $total files, $failed failed"
    exit 1
fi

log_success "Formatted $total files"
