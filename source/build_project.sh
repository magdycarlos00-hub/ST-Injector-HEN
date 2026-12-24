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

usage() {
    echo "Usage: ./source/build_project.sh [ps4 | ps5 | all] [clean | all | master] [options] [VAR=value ...]"
    echo
    echo "  system   ps4, ps5 or all            (default: all)"
    echo "  option   clean, all or master       (default: all)"
    echo "  extra    passed straight to make,   e.g. DEBUG=1 or -k"
    echo
    echo "  -v, --verbose   also show every raw make line"
    echo "  -q, --quiet     only stage results, warnings, errors and the summary"
    echo "      --no-color  plain output (NO_COLOR=1 does the same)"
    echo "      --no-log    do not write output/<system>/logs"
    echo "  -h, --help      show this text"
    echo
    echo "  environment     JOBS=<n> make jobs (default: nproc)"
    echo "                  LOG_LEVEL=debug|step|info|warn|error, LOG_COLOR=0|1, LOG_CLEAR=0 keeps the screen"
}

die_usage() {
    printf 'Error: %s\n\n' "$1" >&2
    usage >&2
    exit 2
}

SYS="all"
OPT="all"
NOLOG=0
POS=()
CHILD_FLAGS=()

for arg in "$@"; do
    case "$arg" in
        -h|--help) usage; exit 0 ;;
        -v|--verbose) LOG_LEVEL=debug; CHILD_FLAGS+=("$arg") ;;
        -q|--quiet) LOG_LEVEL=info; CHILD_FLAGS+=("$arg") ;;
        --no-color) LOG_COLOR=0; CHILD_FLAGS+=("$arg") ;;
        --no-log) NOLOG=1; CHILD_FLAGS+=("$arg") ;;
        *) POS+=("$arg") ;;
    esac
done

idx=0

case "${POS[0],,}" in
    help) usage; exit 0 ;;
    ps4|ps5|all) SYS="${POS[0],,}"; idx=1 ;;
esac

case "${POS[$idx],,}" in
    clean|all|master) OPT="${POS[$idx],,}"; idx=$((idx + 1)) ;;
esac

EXTRA=("${POS[@]:$idx}")

EXTRA_JOBS=""

for arg in "${EXTRA[@]}"; do
    if [[ "$arg" != *=* && "$arg" != -* ]]; then
        case "${arg,,}" in
            ps4|ps5|all|clean|master) die_usage "'$arg' is out of place, the order is [system] [option] [extras]" ;;
            *) die_usage "Unknown argument '$arg'" ;;
        esac
    fi
    [[ "$arg" =~ ^-j([0-9]+)$ ]] && EXTRA_JOBS="${BASH_REMATCH[1]}"
done

MAKE_ARGS=("$OPT" "${EXTRA[@]}")

case "$SYS" in
    ps4) PLATFORMS=(PS4) ;;
    ps5) PLATFORMS=(PS5) ;;
    all) PLATFORMS=(PS4 PS5) ;;
esac

case "$OPT" in
    clean) ACTION="clean" ;;
    master) ACTION="master build" ;;
    *) ACTION="build" ;;
esac

source "$ROOT/tools/log_handler.sh"

JOBS="${EXTRA_JOBS:-${JOBS:-$(nproc 2>/dev/null || echo 4)}}"

if ! [[ "$JOBS" =~ ^[1-9][0-9]*$ ]]; then
    log_error "JOBS must be a positive integer, got '$JOBS'"
    exit 2
fi

if ! command -v make >/dev/null 2>&1; then
    log_error "make was not found in PATH"
    exit 1
fi

if [[ -z "${LLVM_CONFIG:-}" ]]; then
    llvm_search_path="$(printf '%s' "$PATH" | tr ':' '\n' | grep -v '^/mnt/' | paste -sd: -)"

    for llvm_version in {30..15}; do
        if llvm_found="$(PATH="$llvm_search_path" command -v "llvm-config-$llvm_version")"; then
            export LLVM_CONFIG="$llvm_found"
            break
        fi
    done

    unset llvm_search_path llvm_version llvm_found
fi

MAKE_FLAGS=(-j"$JOBS" --no-print-directory)

if make --help 2>/dev/null | grep -q -- '--output-sync'; then
    MAKE_FLAGS+=(--output-sync=target)
fi

if [[ -t 1 && -n "${TERM-}" && "${TERM-}" != dumb && "${LOG_CLEAR:-1}" != 0 && "$LOG_COLOR" == 1 ]]; then
    clear -x 2>/dev/null || clear
fi

RUN_DIR="$(mktemp -d)" || exit 1
LOG_REL=""
LOG_DIR=""
RAW_DIR="$RUN_DIR"
LOG_FILE=""

platform_log_open() {
    LOG_REL="output/$PLATFORM/logs"
    LOG_DIR="$ROOT/$LOG_REL"
    RAW_DIR="$RUN_DIR"
    LOG_FILE=""

    if (( NOLOG == 0 )) && mkdir -p "$LOG_DIR" 2>/dev/null; then
        [[ -f "$LOG_DIR/build.log" ]] && mv -f "$LOG_DIR/build.log" "$LOG_DIR/build.prev.log" 2>/dev/null

        if { : > "$LOG_DIR/build.log"; } 2>/dev/null; then
            LOG_FILE="$LOG_DIR/build.log"
            RAW_DIR="$LOG_DIR"
        fi
    fi

    if [[ -n "$LOG_FILE" ]] && ! log_open "$LOG_FILE"; then
        LOG_FILE=""
        RAW_DIR="$RUN_DIR"
    fi
}

platform_log_close() {
    log_close
    LOG_FILE=""
    RAW_DIR="$RUN_DIR"
}

finish() {
    [[ -n "$RUN_DIR" && -d "$RUN_DIR" ]] && rm -rf "$RUN_DIR"
    log_close
}

on_signal() {
    local name="$1" num="$2" pid
    local -a pids
    trap - INT TERM HUP EXIT
    pids=($(jobs -p))
    for pid in "${pids[@]}"; do
        kill -TERM -- "-$pid" 2>/dev/null
        kill -CONT -- "-$pid" 2>/dev/null
    done
    log_warn "Interrupted by SIG$name, stopping builds"
    (( ${#pids[@]} )) && wait "${pids[@]}" 2>/dev/null
    finish
    kill -"$name" $$
    exit $((128 + num))
}

trap finish EXIT
trap 'on_signal INT 2' INT
trap 'on_signal TERM 15' TERM
trap 'on_signal HUP 1' HUP

RE_DIAG='^([^[:space:]:][^[:space:]]*):([0-9]+):([0-9]+): (fatal error|error|warning|note|remark): (.*)$'
RE_DIAG2='^([^[:space:]:][^[:space:]]*):([0-9]+): (fatal error|error|warning|note): (.*)$'
RE_INC='^[[:space:]]*(In file included )?from ([^[:space:]].*):([0-9]+)[:,]?$'
RE_GCCHDR='^([^[:space:]:][^[:space:]]*): (In (member |static member |constructor |destructor |lambda )?function|At top level|In instantiation of)(.*)$'
RE_SRC='^[[:space:]]*[0-9]*[[:space:]]*[|]'
RE_TRAILER='^([^:[:space:]]+):([0-9]+): (.*)$'
RE_CFLAG='[[:space:]]-c[[:space:]]+([^[:space:]]+)'
RE_OFLAG='[[:space:]]-o[[:space:]]+([^[:space:]]+)'
RE_REDIR='(^|[[:space:]])>>?[[:space:]]*([^[:space:]]+)'
RE_ANSI=$'\033\\[[0-9;]*[A-Za-z]'
RE_RULE=$'^(\033\\[[0-9;]*m)*-{20,}(\033\\[[0-9;]*m)*$'

declare -A PLAT_RESULT=()
declare -A PLAT_TIME=()
declare -A D_SEEN=()

configure_platform() {
    PLATFORM="$1"
    PROJECT_ROOT="$ROOT/source/$PLATFORM"
    OUTPUT_ROOT="$ROOT/output/$PLATFORM"
    ASSETS_DIR="$ROOT/assets/$PLATFORM"
    BUILD_FILE="$ROOT/source/common/source/version.cpp"
    BUILD_REL="${BUILD_FILE#"$ROOT"/}"

    case "$PLATFORM" in
        PS4)
            SDK_VAR="PS4_PAYLOAD_SDK"
            CONCURRENT_DIRS=(kstuff shellui daemon)
            ;;
        PS5)
            SDK_VAR="PS5_PAYLOAD_SDK"
            CONCURRENT_DIRS=(shellui daemon)
            ;;
    esac

    ALL_DIRS=(common "${CONCURRENT_DIRS[@]}" bootstrapper)
}

norm_path() {
    local p="$1" seg
    local -a parts out=()
    [[ "$p" == /* ]] || p="$2/$p"
    IFS=/ read -ra parts <<<"$p"
    for seg in "${parts[@]}"; do
        case "$seg" in
            ""|.) ;;
            ..) (( ${#out[@]} )) && unset 'out[${#out[@]}-1]' ;;
            *) out+=("$seg") ;;
        esac
    done
    local IFS=/
    NP="/${out[*]}"
    NP="${NP#"$ROOT"/}"
}

fix_paths() {
    local w pre post out=""
    local -a words
    read -ra words <<<"$1"
    for w in "${words[@]}"; do
        pre=""
        post=""
        while [[ "$w" == [\'\"\`\(]?* ]]; do
            pre+="${w:0:1}"
            w="${w:1}"
        done
        while [[ "$w" == ?*[\'\"\`\):,\;] ]]; do
            post="${w: -1}$post"
            w="${w%?}"
        done
        case "$w" in
            ../*|"$ROOT"/*)
                norm_path "$w" "$D_FULL"
                w="$NP"
                ;;
            Makefile:[0-9]*:|*.mk:[0-9]*:)
                norm_path "${w%%:*}" "$D_FULL"
                w="$NP:${w#*:}"
                ;;
            /usr/bin/*|/usr/local/bin/*)
                w="${w##*/}"
                ;;
        esac
        out+="${out:+ }$pre$w$post"
    done
    FP="$out"
}

plural() {
    if (( $1 == 1 )); then
        PL="$1 $2"
    else
        PL="$1 $3"
    fi
}

stage_text() {
    local compiled="$1" linked="$2" steps="$3" cleaned="$4"
    if (( steps == 0 )); then
        (( cleaned > 0 )) && ST_TEXT="cleaned" || ST_TEXT="up to date"
        return
    fi
    ST_TEXT=""
    (( compiled )) && ST_TEXT="$compiled compiled"
    (( linked )) && ST_TEXT+="${ST_TEXT:+, }$linked linked"
    [[ -n "$ST_TEXT" ]] || ST_TEXT="$steps steps"
}

dir_reset() {
    D_COMPILED=0
    D_LINKED=0
    D_STEPS=0
    D_ERRORS=0
    D_WARNINGS=0
    D_SKEW=0
    D_DUPS=0
    D_CLEANED=0
    D_UPTODATE=0
    D_EXPLAINED=0
    D_DIAG=0
    D_SUPPRESS=0
    D_CTXLV=40
    D_PYTB=0
    D_LASTINFO=""
    D_PENDING=""
    D_PENDN=0
    D_FIRSTERR=""
    D_SEEN=()
    D_INC=()
    D_ARTIFACTS=()
}

step() {
    D_STEPS=$((D_STEPS + 1))
    log_step "$1" "$D_LABEL" "$2" "${3-}"
}

flush_inc() {
    local l
    for l in "${D_INC[@]}"; do
        log_cont "$D_CTXLV" "$D_LABEL" "$l"
    done
    D_INC=()
}

diag_ctx() {
    (( D_SUPPRESS )) && return 0
    case "$1" in
        '>>>'*|*': in function '*)
            fix_paths "$1"
            log_cont "$D_CTXLV" "$D_LABEL" "$FP"
            ;;
        *) log_cont "$D_CTXLV" "$D_LABEL" "$1" ;;
    esac
}

count_error() {
    D_ERRORS=$((D_ERRORS + 1))
    D_EXPLAINED=1
    [[ -n "$D_FIRSTERR" ]] || D_FIRSTERR="$1"
}

problem_line() {
    local sev="$1" line="$2"
    fix_paths "$line"
    line="$FP"
    [[ "$sev" == error ]] && D_CTXLV=40 || D_CTXLV=30
    flush_inc
    D_DIAG=1
    D_SUPPRESS=0
    if [[ "$sev" == error ]]; then
        if [[ "$line" == *'linker command failed'* || "$line" == 'collect2: error: ld returned'* ]]; then
            D_EXPLAINED=1
        else
            count_error "$line"
        fi
        log_line 40 "$RED" ERROR "$line" "$D_LABEL"
    else
        D_WARNINGS=$((D_WARNINGS + 1))
        log_line 30 "$YELLOW" WARN "$line" "$D_LABEL"
    fi
}

parse_diag() {
    local line="${1:0:2900}"
    [[ "$line" == *': '* ]] || return 1
    if [[ "$line" =~ $RE_DIAG ]]; then
        P_FILE="${BASH_REMATCH[1]}"
        P_LN="${BASH_REMATCH[2]}"
        P_COL="${BASH_REMATCH[3]}"
        P_SEV="${BASH_REMATCH[4]}"
        P_MSG="${BASH_REMATCH[5]}"
        return 0
    fi
    if [[ "$line" =~ $RE_DIAG2 ]]; then
        P_FILE="${BASH_REMATCH[1]}"
        P_LN="${BASH_REMATCH[2]}"
        P_COL=""
        P_SEV="${BASH_REMATCH[3]}"
        P_MSG="${BASH_REMATCH[4]}"
        return 0
    fi
    return 1
}

diag_head() {
    local key loc
    norm_path "$P_FILE" "$D_FULL"
    loc="$NP:$P_LN"
    [[ -n "$P_COL" ]] && loc+=":$P_COL"
    key="$loc|$P_SEV|$P_MSG"
    D_DIAG=1

    case "$P_SEV" in
        note|remark)
            if (( D_SUPPRESS )); then
                D_INC=()
            else
                flush_inc
            fi
            diag_ctx "$loc: $P_SEV: $P_MSG"
            return
            ;;
    esac

    if [[ -n "${D_SEEN[$key]+x}" ]]; then
        D_DUPS=$((D_DUPS + 1))
        D_SUPPRESS=1
        D_INC=()
        return
    fi

    D_SEEN[$key]=1
    D_SUPPRESS=0
    [[ "$P_SEV" == warning ]] && D_CTXLV=30 || D_CTXLV=40
    flush_inc

    if [[ "$P_SEV" == warning ]]; then
        D_WARNINGS=$((D_WARNINGS + 1))
        log_line 30 "$YELLOW" WARN "$loc: ${YELLOW}$P_SEV:${NONE} $P_MSG" "$D_LABEL"
    else
        count_error "$loc: $P_MSG"
        log_line 40 "$RED" ERROR "$loc: ${BRED}$P_SEV:${NONE} $P_MSG" "$D_LABEL"
    fi
}

collect_inc() {
    local file="$1" ln="$2" text="$3"
    norm_path "$file" "$D_FULL"
    D_INC+=("$text$NP${ln:+:$ln}${4-}")
}

on_trailer() {
    local line="$1" inner target rc where
    flush_inc
    D_DIAG=0
    D_SUPPRESS=0
    inner="${line#*: \*\*\* \[}"
    inner="${inner%\] Error*}"
    rc="${line##*Error }"
    target="$inner"
    where="exit $rc"
    if [[ "$inner" =~ $RE_TRAILER ]]; then
        target="${BASH_REMATCH[3]}"
        norm_path "${BASH_REMATCH[1]}" "$D_FULL"
        where="$NP, exit $rc"
    fi
    if [[ "$target" == */* ]]; then
        norm_path "$target" "$D_FULL"
        target="$NP"
    fi
    if (( ! D_ERRORS )) && [[ -n "$D_LASTINFO" ]]; then
        fix_paths "$D_LASTINFO"
        count_error "$FP"
    fi
    D_EXPLAINED=1
    log_line 40 "$RED" ERROR "FAILED $target ($where)" "$D_LABEL"
}

collect_artifacts() {
    local w
    local -a words
    read -ra words <<<"$1"
    for w in "${words[@]}"; do
        case "$w" in
            */*.elf|*/*.bin|*/*.prx|*/*.so)
                norm_path "$w" "$D_FULL"
                D_ARTIFACTS+=("$NP")
                ;;
        esac
    done
}

on_packed() {
    local line="$1" n out bytes
    n="${line#packed }"
    n="${n%% *}"
    out="${line#*' icons into '}"
    out="${out%% *}"
    bytes="${line##*\(}"
    bytes="${bytes%% *}"
    norm_path "$out" "$D_FULL"
    step PACK "$NP ($n icons, $bytes bytes)" "$DIM"
}

is_command() {
    local w
    (( ${#1} > 512 )) && return 1
    w="${1##*/}"
    [[ "$1" == /* && "$1" != *: ]] && return 0
    case "$w" in
        cd|cp|mv|rm|mkdir|touch|ln|install|xxd|python3|python|bash|sh|echo|printf|test|true|sleep|cmp|make) return 0 ;;
        gcc|g++|cc|c++|clang|clang++|ld|ld.*|ar|llvm-ar|strip|objcopy) return 0 ;;
        *-clang|*-clang++|*-gcc|*-g++|*-ld|*-ar|*-strip|*-objcopy) return 0 ;;
    esac
    return 1
}

brief_cmd() {
    local seg="$1" cwd="$2" w
    local -a words
    BRIEF=""
    read -ra words <<<"$seg"
    for w in "${words[@]}"; do
        case "$w" in
            python3|python|bash|sh|-*) continue ;;
        esac
        if [[ -z "$BRIEF" ]]; then
            BRIEF="${w##*/}"
        elif [[ "$w" == */* && "$w" != *://* && "$w" != *=* ]]; then
            norm_path "$w" "$cwd"
            BRIEF+=" $NP"
        else
            BRIEF+=" $w"
        fi
    done
}

run_tool() {
    local seg="$1" cwd="$2" tool out w i
    local -a words args
    tool="${seg%%[[:space:]]*}"
    (( ${#tool} > 512 )) && tool=""
    tool="${tool##*/}"

    case "$tool" in
        *clang*|gcc|g++|cc|c++|*-gcc|*-g++|*-cc|*-c++)
            if [[ "$seg" =~ $RE_CFLAG ]]; then
                out="${BASH_REMATCH[1]}"
                norm_path "$out" "$cwd"
                case "$out" in
                    *.c) step CC "$NP" ;;
                    *.S|*.s) step AS "$NP" ;;
                    *) step CXX "$NP" ;;
                esac
                D_COMPILED=$((D_COMPILED + 1))
            elif [[ "$seg" =~ $RE_OFLAG ]]; then
                out="${BASH_REMATCH[1]}"
                norm_path "$out" "$cwd"
                step LD "$NP" "$MAGENTA"
                D_LINKED=$((D_LINKED + 1))
            fi
            ;;
        ld|ld.*|lld|*-ld|*-ld.*)
            if [[ "$seg" =~ $RE_OFLAG ]]; then
                out="${BASH_REMATCH[1]}"
                norm_path "$out" "$cwd"
                step LD "$NP" "$MAGENTA"
                D_LINKED=$((D_LINKED + 1))
            fi
            ;;
        ar|llvm-ar|*-ar|*-llvm-ar)
            read -ra words <<<"$seg"
            out=""
            for w in "${words[@]:1}"; do
                if [[ "$w" == *.a ]]; then
                    out="$w"
                    break
                fi
            done
            if [[ -n "$out" ]]; then
                norm_path "$out" "$cwd"
                step AR "$NP" "$MAGENTA"
                D_LINKED=$((D_LINKED + 1))
            fi
            ;;
        strip|llvm-strip|*-strip|*-llvm-strip)
            read -ra words <<<"$seg"
            out="${words[${#words[@]}-1]}"
            norm_path "$out" "$cwd"
            step STRIP "$NP" "$DIM"
            ;;
        objcopy|llvm-objcopy|*-objcopy|*-llvm-objcopy)
            read -ra words <<<"$seg"
            out="${words[${#words[@]}-1]}"
            norm_path "$out" "$cwd"
            case "$seg" in
                *' -O binary '*) step GEN "$NP" "$DIM" ;;
                *' -I binary '*) step EMBED "$NP" "$DIM" ;;
            esac
            ;;
        xxd)
            if [[ "$seg" =~ $RE_REDIR ]]; then
                norm_path "${BASH_REMATCH[2]}" "$cwd"
                step GEN "$NP" "$DIM"
            fi
            ;;
        rm)
            case "$seg" in
                'rm -rf '*|'rm -fr '*|'rm -r '*)
                    D_CLEANED=$((D_CLEANED + 1))
                    read -ra words <<<"$seg"
                    for w in "${words[@]:1}"; do
                        [[ "$w" == -* ]] && continue
                        norm_path "$w" "$cwd"
                        log_step CLEAN "$D_LABEL" "$NP" "$DIM"
                    done
                    ;;
            esac
            ;;
        cp|mv|mkdir|touch|ln|install|echo|printf|test|true|sleep) ;;
        cmp)
            args=()
            read -ra words <<<"$seg"
            for w in "${words[@]:1}"; do
                [[ "$w" == -* ]] || args+=("$w")
            done
            if (( ${#args[@]} >= 2 )); then
                norm_path "${args[0]}" "$cwd"
                step CMP "$NP == ${args[1]##*/}" "$DIM"
            fi
            ;;
        make|gmake)
            out=""
            read -ra words <<<"$seg"
            for ((i = 1; i < ${#words[@]} - 1; i++)); do
                if [[ "${words[i]}" == -C ]]; then
                    out="${words[i + 1]}"
                    break
                fi
            done
            if [[ -n "$out" ]]; then
                norm_path "$out" "$cwd"
                out="make $NP"
            else
                brief_cmd "$seg" "$cwd"
                out="$BRIEF"
            fi
            D_LASTINFO="$out"
            log_line 20 "$CYAN" INFO "$out" "$D_LABEL"
            ;;
        python3|python)
            case "$seg" in
                *pack_icons.py*) ;;
                *pack_xz.py*)
                    brief_cmd "$seg" "$cwd"
                    read -ra words <<<"$BRIEF"
                    step PACK "${words[1]} -> ${words[2]##*/}" "$DIM"
                    ;;
                *)
                    brief_cmd "$seg" "$cwd"
                    step RUN "$BRIEF" "$DIM"
                    ;;
            esac
            ;;
        bash|sh)
            if [[ "$seg" == *prerequisites.sh* ]]; then
                log_line 15 "$CYAN" INFO "Fetching prebuilt assets" "$D_LABEL"
            else
                brief_cmd "$seg" "$cwd"
                step RUN "$BRIEF" "$DIM"
            fi
            ;;
        *)
            brief_cmd "$seg" "$cwd"
            step RUN "$BRIEF" "$DIM"
            ;;
    esac
}

run_command() {
    local rest="$1" seg cwd="$D_FULL"
    D_DIAG=0
    D_SUPPRESS=0
    D_LASTINFO=""
    flush_inc
    while :; do
        if [[ "$rest" == *' && '* ]]; then
            seg="${rest%% && *}"
            rest="${rest#* && }"
        else
            seg="$rest"
            rest=""
        fi
        seg="${seg#"${seg%%[![:space:]]*}"}"
        seg="${seg%"${seg##*[![:space:]]}"}"
        case "$seg" in
            'cd '*)
                seg="${seg#cd }"
                seg="${seg#"${seg%%[![:space:]]*}"}"
                [[ "$seg" == /* ]] && cwd="$seg" || cwd="$cwd/$seg"
                ;;
            *) run_tool "$seg" "$cwd" ;;
        esac
        [[ -n "$rest" ]] || break
    done
}

classify_other() {
    local line="$1" first

    if [[ "$line" == *$'\033'* ]]; then
        while [[ "$line" =~ $RE_ANSI ]]; do
            line="${line/"${BASH_REMATCH[0]}"/}"
        done
    fi

    first="${line%% *}"

    if [[ "$first" != *: ]] && is_command "$first" && [[ "$line" != *'error:'* && "$line" != *'warning:'* ]]; then
        run_command "$line"
        return
    fi

    if [[ "$line" =~ $RE_SRC ]]; then
        diag_ctx "$line"
        return
    fi

    if parse_diag "$line"; then
        diag_head
        return
    fi

    if [[ "$line" == *'from '* && "$line" =~ $RE_INC ]]; then
        collect_inc "${BASH_REMATCH[2]}" "${BASH_REMATCH[3]}" "In file included from " ":"
        return
    fi

    if [[ "$line" == *': '* && "$line" =~ $RE_GCCHDR ]]; then
        collect_inc "${BASH_REMATCH[1]}" "" "" ": ${BASH_REMATCH[2]}${BASH_REMATCH[4]}"
        return
    fi

    case "$line" in
        'Traceback (most recent call last):')
            flush_inc
            D_DIAG=1
            D_SUPPRESS=0
            D_CTXLV=40
            D_PYTB=1
            log_line 40 "$RED" ERROR "$line" "$D_LABEL"
            return
            ;;
        *'error:'*|*'undefined reference to'*|*'multiple definition of'*) problem_line error "$line"; return ;;
        *'warning:'*|*'Warning:'*) problem_line warning "$line"; return ;;
        'Makefile:'[0-9]*|*'.mk:'[0-9]*) problem_line error "$line"; return ;;
    esac

    if (( ! D_DIAG )); then
        case "$line" in
            *': No such file or directory'*|*': Permission denied'*|*': command not found'*|*': cannot '*)
                problem_line error "$line"
                return
                ;;
        esac
    fi

    if (( D_DIAG )); then
        if (( D_PYTB )) && [[ "$line" != [[:space:]]* ]]; then
            D_PYTB=0
            count_error "$line"
        fi
        diag_ctx "$line"
    else
        D_LASTINFO="$line"
        log_line 20 "$CYAN" INFO "$line" "$D_LABEL"
    fi
}

long_line() {
    local head="${1:0:600}"
    case "$head" in
        *'error:'*) problem_line error "$head" ;;
        *'warning:'*) problem_line warning "$head" ;;
        *) log_line 20 "$CYAN" INFO "$head" "$D_LABEL" ;;
    esac
}

handle_line() {
    local line="$1"

    if (( ${#line} > 16384 )); then
        long_line "$line"
        return 0
    fi

    line="${line%$'\r'}"
    [[ "$line" == *[![:space:]]* ]] || return 0

    log_line 10 "$MAGENTA" DEBUG "$line" "$D_LABEL"

    [[ "$line" == [-$'\033']* && "$line" =~ $RE_RULE ]] && return 0

    if [[ -n "$D_PENDING" ]]; then
        if [[ "$line" == *' \' ]] && (( D_PENDN < 64 )); then
            D_PENDING+="${line%\\}"
            D_PENDN=$((D_PENDN + 1))
        else
            line="$D_PENDING$line"
            D_PENDING=""
            D_PENDN=0
            run_command "$line"
        fi
        return 0
    fi

    if [[ "$line" == *' \' ]] && is_command "${line%% *}"; then
        D_PENDING="${line%\\}"
        D_PENDN=1
        return 0
    fi

    case "$line" in
        'make: *** ['*'] Error '*|'make['*']: *** ['*'] Error '*)
            on_trailer "$line"
            ;;
        *'*** Waiting for unfinished jobs'*)
            ;;
        'make: ***'*|'make['*']: ***'*|*': *** '*)
            problem_line error "$line"
            ;;
        'make: Nothing to be done'*|'make['*']: Nothing to be done'*)
            D_UPTODATE=1
            ;;
        *'Clock skew detected'*)
            D_SKEW=$((D_SKEW + 1))
            ;;
        'make:'*|'make['*)
            case "$line" in
                *[Ww]arning*) problem_line warning "$line" ;;
                *'Entering directory'*|*'Leaving directory'*) ;;
                *)
                    D_LASTINFO="$line"
                    log_line 20 "$CYAN" INFO "$line" "$D_LABEL"
                    ;;
            esac
            ;;
        'Stripping '*)
            norm_path "${line#Stripping }" "$D_FULL"
            step STRIP "$NP" "$DIM"
            ;;
        'Linking Library '*)
            ;;
        'Build successful: '*)
            collect_artifacts "${line#Build successful: }"
            ;;
        'packed '*' icons into '*)
            on_packed "$line"
            ;;
        [0-9][0-9]:[0-9][0-9]:[0-9][0-9]' '[AP]'M '*)
            printf '%s\n' "${line:0:3000}"
            ;;
        *' error generated.'|*' errors generated.'|*' warning generated.'|*' warnings generated.')
            diag_ctx "$line"
            ;;
        *)
            classify_other "$line"
            ;;
    esac
    return 0
}

write_stat() {
    local rc="$1" elapsed="$2" skipped="${3:-0}" a
    {
        printf 'rc=%s\n' "$rc"
        printf 'compiled=%s\n' "$D_COMPILED"
        printf 'linked=%s\n' "$D_LINKED"
        printf 'steps=%s\n' "$D_STEPS"
        printf 'cleaned=%s\n' "$D_CLEANED"
        printf 'errors=%s\n' "$D_ERRORS"
        printf 'warnings=%s\n' "$D_WARNINGS"
        printf 'elapsed=%s\n' "$elapsed"
        printf 'skipped=%s\n' "$skipped"
        printf 'firsterr=%s\n' "$D_FIRSTERR"
        for a in "${D_ARTIFACTS[@]}"; do
            printf 'artifact=%s\n' "$a"
        done
    } > "$STAT_FILE"
}

load_stat() {
    local k v
    S_rc="" S_compiled=0 S_linked=0 S_steps=0 S_cleaned=0 S_errors=0 S_warnings=0 S_elapsed=0 S_skipped=0 S_firsterr=""
    S_ARTIFACTS=()
    [[ -r "$1" ]] || return 1
    while IFS== read -r k v; do
        case "$k" in
            rc) S_rc="$v" ;;
            compiled) S_compiled="$v" ;;
            linked) S_linked="$v" ;;
            steps) S_steps="$v" ;;
            cleaned) S_cleaned="$v" ;;
            errors) S_errors="$v" ;;
            warnings) S_warnings="$v" ;;
            elapsed) S_elapsed="$v" ;;
            skipped) S_skipped="$v" ;;
            firsterr) S_firsterr="$v" ;;
            artifact) S_ARTIFACTS+=("$v") ;;
        esac
    done < "$1"
    return 0
}

finish_dir() {
    local rc="$1" elapsed="$2" raw="$3" msg l
    local -a tail_lines
    fmt_dur "$elapsed"

    if (( D_DUPS )); then
        plural "$D_DUPS" "repeated diagnostic" "repeated diagnostics"
        log_warn "$PL hidden" "$D_LABEL"
    fi

    if (( D_SKEW )); then
        plural "$D_SKEW" "clock skew warning" "clock skew warnings"
        log_warn "$PL from make, file times are ahead of the system clock" "$D_LABEL"
    fi

    if (( rc == 0 )); then
        stage_text "$D_COMPILED" "$D_LINKED" "$D_STEPS" "$D_CLEANED"
        msg="$ST_TEXT"
        if (( D_WARNINGS )); then
            plural "$D_WARNINGS" "warning" "warnings"
            msg+=", $PL"
        fi
        log_success "$msg in $FMT" "$D_LABEL"
        return
    fi

    msg="FAILED (exit $rc) after $FMT"
    if (( D_ERRORS )); then
        plural "$D_ERRORS" "error" "errors"
        msg+=", $PL"
    fi
    if (( D_WARNINGS )); then
        plural "$D_WARNINGS" "warning" "warnings"
        msg+=", $PL"
    fi
    log_error "$msg" "$D_LABEL"

    if (( ! D_ERRORS )) && [[ -s "$raw" ]]; then
        mapfile -t tail_lines < <(tail -n 15 "$raw")
        for l in "${tail_lines[@]}"; do
            log_cont 40 "$D_LABEL" "${l%$'\r'}"
        done
    fi

    [[ "$RAW_DIR" == "$LOG_DIR" ]] && log_cont 40 "$D_LABEL" "make output: $LOG_REL/${raw##*/}"
}

run_dir() {
    local dir="$1" raw started elapsed rc line
    local -a st platform_arg=()
    D_LABEL="$dir"
    D_FULL="$PROJECT_ROOT/$dir"
    if [[ -f "$ROOT/source/$dir/Makefile" ]]; then
        D_FULL="$ROOT/source/$dir"
        platform_arg=("PLATFORM=$PLATFORM")
    elif [[ "$dir" == kstuff ]]; then
        D_FULL="${KSTUFF_DIR:-$ROOT/assets/deps/ps4-kstuff}"
        platform_arg=("BUILD=$OUTPUT_ROOT" "PTRACE_DIR=${PTRACE_DIR:-$ROOT/assets/deps/lib-ptrace}")
    fi
    STAT_FILE="$RUN_DIR/$PLATFORM-$dir.stat"
    raw="$RAW_DIR/$dir.make.log"
    dir_reset
    exec 3>&-
    set +m
    shopt -s lastpipe

    if [[ ! -d "$D_FULL" ]]; then
        log_warn "Build directory '$PLATFORM/$dir' not found, skipping" "$dir"
        write_stat 0 0 1
        return 0
    fi

    if ! cd "$D_FULL"; then
        log_error "Cannot cd into $D_FULL" "$dir"
        write_stat 1 0
        return 1
    fi

    { exec 8>"$raw"; } 2>/dev/null || exec 8>/dev/null

    now_cs
    started="$LOG_NOW"

    LC_ALL=C make "${MAKE_FLAGS[@]}" "${platform_arg[@]}" "${MAKE_ARGS[@]}" 2>&1 8>&- | while IFS= read -r line || [[ -n "$line" ]]; do
        printf '%s\n' "$line" >&8
        handle_line "$line"
        :
    done
    st=("${PIPESTATUS[@]}")
    rc="${st[0]}"

    [[ -n "$D_PENDING" ]] && run_command "$D_PENDING"
    flush_inc
    exec 8>&-

    now_cs
    elapsed=$((LOG_NOW - started))
    finish_dir "$rc" "$elapsed" "$raw"
    write_stat "$rc" "$elapsed"
    return "$rc"
}

run_stage() {
    local d i verb="building"
    local -a pids=() rcs=()
    STAGE_RC=0
    [[ "$OPT" == clean ]] && verb="cleaning"

    set -m
    for d in "$@"; do
        log_line 15 "$CYAN" INFO "$verb" "$d"
        ( run_dir "$d" ) </dev/null &
        pids+=($!)
    done

    for i in "${!pids[@]}"; do
        wait "${pids[$i]}"
        rcs[$i]=$?
    done
    set +m

    for i in "${!rcs[@]}"; do
        (( rcs[i] )) && STAGE_RC=1
    done
    return "$STAGE_RC"
}

run_script() {
    local rc pid
    set -m
    bash "$@" </dev/null &
    pid=$!
    wait "$pid"
    rc=$?
    if kill -KILL -- "-$pid" 2>/dev/null; then
        { wait "$pid"; } 2>/dev/null
    fi
    set +m
    return "$rc"
}

run_prerequisites() {
    local -a mode=()

    [[ "$OPT" == "master" ]] && mode=(force)

    if ! run_script "$ROOT/tools/prerequisites.sh" "$1" "${mode[@]}"; then
        log_error "prerequisites.sh failed"
        return 1
    fi
}

delete_targets() {
    local full_target resolved_target
    local -a targets=()

    if [[ "$OPT" == "master" ]]; then
        targets=(
            "$OUTPUT_ROOT/bin"
            "$OUTPUT_ROOT/lib"
            "$ASSETS_DIR/objects"
            "$OUTPUT_ROOT/nexHEN.elf"
            "$OUTPUT_ROOT/nexHEN.bin"
            "$OUTPUT_ROOT/payload.bin"
            "$OUTPUT_ROOT/generated"
            "$OUTPUT_ROOT/obj"
        )
    fi

    for full_target in "${targets[@]}"; do
        resolved_target="$(realpath -m "$full_target")"
        case "$resolved_target" in
            "$OUTPUT_ROOT"/*|"$ASSETS_DIR"/objects) ;;
            *) log_error "Refusing to remove unexpected path: $resolved_target"; return 1 ;;
        esac
        if [[ -e "$full_target" ]]; then
            rm -rf "$full_target"
            norm_path "$full_target" "$ROOT"
            log_step CLEAN "" "$NP" "$DIM"
        fi
    done
    return 0
}

clean_orphans() {
    local obj_dir project obj depfile dep_source make_dir orphaned dropped=0

    for obj_dir in "$OUTPUT_ROOT"/obj/*/; do
        [[ -d "$obj_dir" ]] || continue

        project="$(basename "$obj_dir")"
        [[ "$project" == kstuff ]] && continue
        orphaned=false
        make_dir="$ROOT/source/$project"
        [[ -f "$make_dir/Makefile" ]] || make_dir="$PROJECT_ROOT/$project"

        while IFS= read -r -d "" obj; do
            [[ "$obj" == "${obj_dir}ptrace/"* ]] && continue

            depfile="${obj%.o}.d"
            [[ -f "$depfile" ]] || continue

            dep_source="$(sed -e ':a' -e '/\\$/N;s/\\\n//;ta' "$depfile" 2>/dev/null | head -n 1 | sed -e 's/^[^:]*: *//' | tr ' ' '\n' | grep -m1 -E '\.(c|cpp)$')"
            [[ -n "$dep_source" ]] || continue
            [[ "${dep_source:0:1}" == / ]] || dep_source="$make_dir/$dep_source"
            [[ -f "$dep_source" ]] && continue

            norm_path "$obj" "$ROOT"
            if rm -f "$obj" "$depfile" 2>/dev/null && [[ ! -e "$obj" ]]; then
                log_debug "Dropping orphaned object ($NP)"
                orphaned=true
                dropped=$((dropped + 1))
            else
                log_warn "Cannot remove orphaned object ($NP)"
            fi
        done < <(find "$obj_dir" -name "*.o" -print0 2>/dev/null)

        if $orphaned; then
            rm -f "$OUTPUT_ROOT/lib/lib$project.a"
            log_debug "Dropping stale library (output/$PLATFORM/lib/lib$project.a)"
        fi
    done

    if (( dropped )); then
        plural "$dropped" "orphaned object" "orphaned objects"
        log_step CLEAN "" "Dropped $PL"
    fi
    return 0
}

bump_build() {
    local lock="$ROOT/output/.build.lock" rc

    mkdir -p "$ROOT/output" 2>/dev/null

    if command -v flock >/dev/null 2>&1; then
        exec 9> "$lock"
        flock 9
    fi

    bump_build_locked
    rc=$?

    exec 9>&-

    return "$rc"
}

bump_build_locked() {
    local current new_build

    if [[ ! -r "$BUILD_FILE" || ! -w "$BUILD_FILE" ]]; then
        log_error "Cannot update $BUILD_REL (missing or not writable)"
        return 1
    fi

    if ! grep -q '^[[:space:]]*#define[[:space:]]\+'"$PLATFORM"'_BUILD[[:space:]]' "$BUILD_FILE"; then
        log_error "${PLATFORM}_BUILD is not defined in $BUILD_REL"
        return 1
    fi

    current=$(sed -n 's/^[[:space:]]*#define[[:space:]]\+'"$PLATFORM"'_BUILD[[:space:]]\+"\?\([0-9]\+\)"\?.*/\1/p' "$BUILD_FILE" | head -n 1)

    if [[ ! "$current" =~ ^[0-9]{1,9}$ ]]; then
        log_warn "${PLATFORM}_BUILD is not numeric, counting from 0"
        current=0
    fi

    new_build=$((10#$current + 1))

    sed -i 's|^[[:space:]]*#define[[:space:]]\+'"$PLATFORM"'_BUILD[[:space:]].*|#define '"$PLATFORM"'_BUILD "'"$new_build"'"|' "$BUILD_FILE"

    if ! grep -q '^#define '"$PLATFORM"'_BUILD "'"$new_build"'"$' "$BUILD_FILE"; then
        log_error "Could not write ${PLATFORM}_BUILD to $BUILD_REL"
        return 1
    fi

    NEW_BUILD="$new_build"
    log_info "$PLATFORM BUILD $current -> $new_build"
    return 0
}

print_summary() {
    local result="$1" dir row a size
    local -a failed_dirs=()

    now_cs
    fmt_dur $((LOG_NOW - PLAT_STARTED))
    PLAT_TIME[$PLATFORM]="$FMT"

    log_separator
    if [[ "$result" == ok ]]; then
        log_success "$PLATFORM $ACTION${NEW_BUILD:+ (build $NEW_BUILD)} complete in $FMT"
    else
        log_error "$PLATFORM $ACTION${NEW_BUILD:+ (build $NEW_BUILD)} FAILED after $FMT"
    fi

    for dir in "${ALL_DIRS[@]}"; do
        if ! load_stat "$RUN_DIR/$PLATFORM-$dir.stat"; then
            log_cont 20 "$dir" "not run"
            continue
        fi

        fmt_dur "$S_elapsed"

        if (( S_skipped )); then
            ST_TEXT="skipped, directory not found"
            row="$ST_TEXT"
        else
            if [[ "$S_rc" != 0 ]]; then
                ST_TEXT="FAILED"
                (( S_errors )) && { plural "$S_errors" "error" "errors"; ST_TEXT+=", $PL"; }
                failed_dirs+=("$dir")
            else
                stage_text "$S_compiled" "$S_linked" "$S_steps" "$S_cleaned"
            fi
            (( S_warnings )) && { plural "$S_warnings" "warning" "warnings"; ST_TEXT+=", $PL"; }
            printf -v row '%-34s %9s' "$ST_TEXT" "$FMT"
        fi

        if [[ "$S_rc" != 0 ]]; then
            log_cont 40 "$dir" "$row"
            [[ -n "$S_firsterr" ]] && log_cont 40 "$dir" "first error: $S_firsterr"
        else
            log_cont 20 "$dir" "$row"
        fi

        if [[ "$result" == ok ]]; then
            for a in "${S_ARTIFACTS[@]}"; do
                size="$(stat -c %s "$ROOT/$a" 2>/dev/null)"
                if [[ "$size" =~ ^[0-9]+$ ]]; then
                    human_size "$size"
                    log_cont 20 "artifact" "$a ($HS)"
                else
                    log_cont 20 "artifact" "$a"
                fi
            done
        fi
    done

    if [[ "$result" == ok && "$PLATFORM" == PS4 ]]; then
        for a in nexHEN.elf payload.bin; do
            [[ -f "$OUTPUT_ROOT/$a" ]] || continue
            log_cont 20 "sha256" "$a $(sha256sum "$OUTPUT_ROOT/$a" | cut -d' ' -f1)"
        done
    fi

    if [[ "$result" == ok ]]; then
        mkdir -p "$ROOT/output"
        for a in nexHEN.elf payload.bin; do
            [[ -f "$OUTPUT_ROOT/$a" ]] || continue
            export_name="STInjector-$PLATFORM.${a##*.}"
            [[ "$a" == payload.bin ]] && export_name="payload.bin"
            if cp -f "$OUTPUT_ROOT/$a" "$ROOT/output/$export_name"; then
                log_cont 20 "exported" "output/$export_name"
            fi
        done
    fi

    if [[ -n "$LOG_FILE" ]]; then
        log_cont 20 "log" "$LOG_REL/build.log"
        for dir in "${failed_dirs[@]}"; do
            log_cont 40 "$dir" "make output: $LOG_REL/$dir.make.log"
        done
    fi
}

abort_platform() {
    print_summary failed
    return 1
}

build_platform() {
    local rc

    configure_platform "$1"
    platform_log_open
    build_platform_body
    rc=$?
    platform_log_close

    return "$rc"
}

build_platform_body() {
    local failed=0 dir

    NEW_BUILD=""
    PLAT_RESULT[$PLATFORM]="failed"
    now_cs
    PLAT_STARTED="$LOG_NOW"

    log_separator
    log_info "$PLATFORM $ACTION, $JOBS jobs per directory"

    if [[ -z "${!SDK_VAR}" ]]; then
        log_error "$SDK_VAR is not set; export it in your environment"
        abort_platform
        return
    fi

    if [[ ! -d "${!SDK_VAR}" ]]; then
        log_error "$SDK_VAR points at '${!SDK_VAR}', which is not a directory"
        abort_platform
        return
    fi

    log_debug "$SDK_VAR=${!SDK_VAR}"

    if [[ -z "${NEXHEN_PREREQUISITES:-}" ]]; then
        run_prerequisites "$PLATFORM" || { abort_platform; return; }
    fi

    if [[ "$OPT" == "master" ]]; then
        run_script "$ROOT/tools/format_c_cxx.sh" "$PLATFORM" || { log_error "format_c_cxx.sh failed"; abort_platform; return; }
        log_separator
    fi

    cd "$ROOT" || { log_error "Cannot cd into $ROOT"; abort_platform; return; }

    delete_targets || { abort_platform; return; }
    clean_orphans

    if [[ "$OPT" != "clean" ]]; then
        bump_build || { abort_platform; return; }
    else
        log_info "'clean' detected, BUILD number will not be incremented"
    fi

    rm -f "$RUN_DIR/$PLATFORM"-*.stat

    if [[ -n "$LOG_FILE" ]]; then
        for dir in "${ALL_DIRS[@]}"; do
            rm -f "$LOG_DIR/$dir.make.log"
        done
    fi

    run_stage common || failed=1
    if (( ! failed )) && [[ "$PLATFORM" == PS4 ]]; then
        run_stage kstuff || failed=1
        (( failed )) || run_stage shellui daemon || failed=1
    elif (( ! failed )); then
        run_stage "${CONCURRENT_DIRS[@]}" || failed=1
    fi
    (( failed )) || run_stage bootstrapper || failed=1

    if (( failed )); then
        print_summary failed
        return 1
    fi

    print_summary ok
    PLAT_RESULT[$PLATFORM]="ok"
    return 0
}

run_platforms_parallel() {
    local platform rc cs
    local -A pids=() outs=() starts=()

    for platform in "${PLATFORMS[@]}"; do
        outs[$platform]="$RUN_DIR/$platform.out"
        starts[$platform]="$(date +%s%N)"

        (
            NEXHEN_CHILD=1 "$BASH" "$ROOT/source/build_project.sh" "${CHILD_FLAGS[@]}" "${platform,,}" "$OPT" "${EXTRA[@]}" > "${outs[$platform]}" 2>&1
            echo "$?" > "$RUN_DIR/$platform.rc"
            date +%s%N > "$RUN_DIR/$platform.end"
        ) &

        pids[$platform]=$!
    done

    for platform in "${PLATFORMS[@]}"; do
        tail -n +1 -s 0.1 --pid="${pids[$platform]}" -f "${outs[$platform]}"
        wait "${pids[$platform]}" 2>/dev/null

        rc="$(cat "$RUN_DIR/$platform.rc" 2>/dev/null)"
        cs=$(( ($(cat "$RUN_DIR/$platform.end" 2>/dev/null || date +%s%N) - starts[$platform]) / 10000000 ))
        fmt_dur "$cs"
        PLAT_TIME[$platform]="$FMT"

        if [[ "$rc" == 0 ]]; then
            PLAT_RESULT[$platform]="ok"
        else
            PLAT_RESULT[$platform]="failed"
        fi
    done
}

OVERALL=0

if (( ${#PLATFORMS[@]} > 1 )) && [[ -z "${NEXHEN_CHILD:-}" && "$OPT" == all ]]; then
    if run_prerequisites all; then
        NEXHEN_PREREQUISITES=1 run_platforms_parallel
    else
        OVERALL=1
    fi
else
    for platform in "${PLATFORMS[@]}"; do
        if (( OVERALL )); then
            PLAT_RESULT[$platform]="not run"
            continue
        fi
        build_platform "$platform" || OVERALL=1
    done
fi

for platform in "${PLATFORMS[@]}"; do
    [[ "${PLAT_RESULT[$platform]-}" == ok ]] || OVERALL=1
done

if (( ${#PLATFORMS[@]} > 1 )); then
    log_separator
    row=""
    for platform in "${PLATFORMS[@]}"; do
        row+="${row:+, }$platform ${PLAT_RESULT[$platform]}${PLAT_TIME[$platform]:+ (${PLAT_TIME[$platform]})}"
    done
    if (( OVERALL )); then
        log_error "$row"
    else
        log_success "$row"
    fi
fi

exit "$OVERALL"
