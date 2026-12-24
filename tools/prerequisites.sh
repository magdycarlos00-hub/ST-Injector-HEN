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

set -o pipefail

export GIT_TERMINAL_PROMPT=0

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 1

source "$ROOT/tools/log_handler.sh"

case "${1,,}" in
    ps4) PLATFORMS=(PS4) ;;
    ps5) PLATFORMS=(PS5) ;;
    deps) PLATFORMS=() ;;
    ""|all) PLATFORMS=(PS4 PS5) ;;
    *) log_error "Unknown system '$1', expected ps4, ps5, deps or all"; exit 1 ;;
esac

case "${2,,}" in
    "") FORCE=0 ;;
    force) FORCE=1 ;;
    *) log_error "Unknown option '$2', expected force"; exit 1 ;;
esac

for platform in "${PLATFORMS[@]}"; do
    sdk_var="${platform}_PAYLOAD_SDK"
    if [ -z "${!sdk_var}" ] || [ ! -d "${!sdk_var}" ]; then
        log_error "$sdk_var is not set to a directory; export it in your environment"
        exit 1
    fi
    export "$sdk_var"
done

log_progress() { log_step INFO "" "$1" "$CYAN"; }

DEPS="$ROOT/assets/deps"
DEPS_HOST="${DEPS_HOST:-https://github.com}"
PTRACE_REPO="${PTRACE_REPO:-$DEPS_HOST/ps-payload-dev/lib-ptrace.git}"
KSTUFF_REPO="${KSTUFF_REPO:-$DEPS_HOST/ps-payload-dev/ps4-kstuff.git}"
NINES_REPO="${NINES_REPO:-$DEPS_HOST/ps-payload-dev/NineS.git}"
ELFLDR_REPO="${ELFLDR_REPO:-$DEPS_HOST/ps-payload-dev/elfldr.git}"
JSON_URL="https://github.com/nlohmann/json/releases/download/v3.11.3/json.hpp"
JSON_SHA256="9bea4c8066ef4a1c206b2be5a36302f8926f7fdc6087af5d20b417d0cf103ea6"
TINYXML2_REPO="https://github.com/leethomason/tinyxml2.git"
TINYXML2_REV="9148bdf719e997d1f474be6bcc7943881046dba1"
XZ_REPO="https://github.com/tukaani-project/xz-embedded.git"
XZ_REV="ae63ae3a36ed01724674e8f3d750dc47bf125410"
MINHOOK_REPO="https://github.com/TsudaKageyu/minhook.git"
MINHOOK_REV="8af6b4acae5a9388fd742b56fa79ece89d96f823"
TINYAES_REPO="https://github.com/kokke/tiny-AES-c.git"
TINYAES_REV="23856752fbd139da0b8ca6e471a13d5bcc99a08d"
BINLDR_REPO="${BINLDR_REPO:-ps-payload-dev/binldr}"
FTPSRV_REPO="${FTPSRV_REPO:-ps-payload-dev/ftpsrv}"
KLOGSRV_REPO="${KLOGSRV_REPO:-ps-payload-dev/klogsrv}"
GDBSRV_REPO="${GDBSRV_REPO:-ps-payload-dev/gdbsrv}"
WEBSRV_REPO="${WEBSRV_REPO:-ps-payload-dev/websrv}"
SHSRV_REPO="${SHSRV_REPO:-ps-payload-dev/shsrv}"
RPCSRV_REPO="${RPCSRV_REPO:-ps-payload-dev/rpcsrv}"
KSTUFF_NG_REPO="EchoStretch/kstuff-ng"

HOST_STATE=""
REMOTE_HEAD=""

deps_host_up() {
    local rest host port

    if [ -z "$HOST_STATE" ]; then
        rest="${DEPS_HOST#*://}"
        rest="${rest%%/*}"
        host="${rest%%:*}"
        port="${rest##*:}"

        if [ "$port" = "$rest" ]; then
            [[ "$DEPS_HOST" == https://* ]] && port=443 || port=80
        fi

        timeout 3 bash -c "exec 3<>/dev/tcp/$host/$port" 2> /dev/null
        HOST_STATE=$?

        (( HOST_STATE == 0 )) || log_warn "Could not reach $DEPS_HOST; keeping what is already here"
    fi

    return "$HOST_STATE"
}

remote_head() {
    REMOTE_HEAD=""

    if [[ "$1" == "$DEPS_HOST"/* ]] && ! deps_host_up; then
        return 1
    fi

    REMOTE_HEAD="$(timeout 20 git ls-remote "$1" HEAD 2> /dev/null | cut -f1)"
    [ -n "$REMOTE_HEAD" ]
}

keep_existing() {
    local asset="$1" reason="$2"

    if (( ! FORCE )) && [ -s "$asset" ]; then
        log_warn "$reason; keeping the existing $asset"
        return 0
    fi

    log_error "$reason"
    return 1
}

stamp_path() {
    printf '%s/%s.rev' "$STAMP_DIR" "$(basename "$1")"
}

deps_state() {
    local dir state=""

    for dir in "${PTRACE_DIR:-$DEPS/lib-ptrace}" "${ELFLDR_DIR:-$DEPS/elfldr}" "${NINES_DIR:-$DEPS/NineS}"; do
        state+="$(git -C "$dir" rev-parse --short HEAD 2> /dev/null) "
    done

    printf '%s' "$state"
}

asset_current() {
    local asset="$1" state="$2" sdk="$3" stamp

    stamp="$(stamp_path "$asset")"

    (( ! FORCE )) && [ -s "$asset" ] && [ -f "$stamp" ] && [ "$(cat "$stamp")" = "$state" ] &&
        { [ -z "$sdk" ] || [ -z "$(find "$sdk" -type f -newer "$stamp" -print -quit 2> /dev/null)" ]; }
}

write_stamp() {
    local stamp

    stamp="$(stamp_path "$1")"
    mkdir -p "$(dirname "$stamp")" && printf '%s\n' "$2" > "$stamp"
}

install_asset() {
    local source="$1" destination="$2"

    if [ -f "$destination" ] && cmp -s "$source" "$destination"; then
        return 0
    fi

    mkdir -p "$(dirname "$destination")" &&
        cp "$source" "$destination.tmp" &&
        mv "$destination.tmp" "$destination"
}

fetch_pinned() {
    local name="$1" repo="$2" rev="$3" check="$4"
    local dir="$DEPS/$name" tmp

    if [ -f "$dir/$check" ] && [ "$(git -C "$dir" rev-parse HEAD 2>/dev/null)" = "$rev" ]; then
        log_info "$name ${rev:0:12} is up to date"
        return 0
    fi

    log_progress "Downloading $name ${rev:0:12}..."
    mkdir -p "$DEPS" || return 1
    tmp="$(mktemp -d "$DEPS/.$name.XXXXXX")" || return 1

    if ! { git -C "$tmp" init --quiet &&
           git -C "$tmp" fetch --quiet --depth 1 "$repo" "$rev" &&
           git -C "$tmp" checkout --quiet FETCH_HEAD; }; then
        rm -rf -- "$tmp"
        log_error "Failed to download $name from $repo"
        return 1
    fi

    if [ "$(git -C "$tmp" rev-parse HEAD)" != "$rev" ] || [ ! -f "$tmp/$check" ]; then
        rm -rf -- "$tmp"
        log_error "Unexpected content while downloading $name"
        return 1
    fi

    rm -rf -- "$dir"
    mv -- "$tmp" "$dir" || return 1
    log_success "$name ${rev:0:12}"
}

fetch_json() {
    local dir="$DEPS/json" file="$DEPS/json/json.h"

    if [ -f "$file" ] && [ "$(sha256sum "$file" | awk '{print $1}')" = "$JSON_SHA256" ]; then
        log_info "nlohmann json 3.11.3 is up to date"
        return 0
    fi

    log_progress "Downloading nlohmann json 3.11.3..."
    mkdir -p "$dir" || return 1

    if ! curl -fsSL --connect-timeout 20 --max-time 300 --retry 3 -o "$file.part" "$JSON_URL"; then
        rm -f "$file.part"
        log_error "Failed to download $JSON_URL"
        return 1
    fi

    if [ "$(sha256sum "$file.part" | awk '{print $1}')" != "$JSON_SHA256" ]; then
        rm -f "$file.part"
        log_error "Checksum mismatch for nlohmann json"
        return 1
    fi

    mv -f "$file.part" "$file" || return 1
    log_success "nlohmann json 3.11.3"
}

sync_checkout() {
    local name="$1" dir="$2" lock="$DEPS/.$1.lock" backup

    (
        if command -v flock >/dev/null 2>&1; then
            flock 9 || exit 1
        fi

        if [ -n "$(git -C "$dir" status --porcelain --untracked-files=no 2>/dev/null)" ]; then
            backup="$ROOT/output/dep-backups"
            mkdir -p "$backup" || exit 1
            git -C "$dir" diff HEAD > "$backup/$name.$(date +%Y%m%d-%H%M%S).patch" 2>/dev/null
            git -C "$dir" reset --quiet --hard || exit 1
        fi

        git -C "$dir" fetch --quiet --depth 1 origin HEAD || exit 1
        git -C "$dir" reset --quiet --hard FETCH_HEAD || exit 1
    ) 9>"$lock"
}

replace_checkout() {
    local name="$1" repo="$2" check="$3"
    local dir="$DEPS/$name" tmp backup

    tmp="$(mktemp -d "$DEPS/.$name.XXXXXX")" || return 1
    rmdir "$tmp" || return 1

    if ! git clone --quiet --depth 1 "$repo" "$tmp" || [ ! -f "$tmp/$check" ]; then
        rm -rf -- "$tmp"
        log_error "Failed to download a usable $name from $repo"
        return 1
    fi

    backup="$dir.old.$$"

    if ! mv -- "$dir" "$backup" || ! mv -- "$tmp" "$dir"; then
        [ ! -d "$backup" ] || mv -- "$backup" "$dir"
        rm -rf -- "$tmp"
        log_error "Could not replace the $name checkout"
        return 1
    fi

    rm -rf -- "$backup"
}

fetch_latest() {
    local name="$1" repo="$2" check="$3" override="${4-}"
    local dir="$DEPS/$name" head

    if [ -n "$override" ]; then
        log_info "Using $name from $override"
        return 0
    fi

    mkdir -p "$DEPS" || return 1

    if [ ! -d "$dir/.git" ]; then
        if [ -f "$dir/$check" ]; then
            log_info "Using the existing $name in $dir"
            return 0
        fi

        log_progress "Downloading $name..."

        if ! git clone --quiet --depth 1 "$repo" "$dir"; then
            log_error "Failed to download $repo"
            return 1
        fi
    else
        head="$(git -C "$dir" rev-parse HEAD 2> /dev/null)"

        if [ "$(git -C "$dir" remote get-url origin 2> /dev/null)" != "$repo" ]; then
            log_progress "Replacing the $name checkout with $repo..."
            replace_checkout "$name" "$repo" "$check" || return 1
        elif ! remote_head "$repo"; then
            if [ ! -f "$dir/$check" ]; then
                log_error "Could not reach $repo and no usable $name exists"
                return 1
            fi

            log_warn "Could not check $name against $repo; keeping ${head:0:12}"
            return 0
        elif [ "$REMOTE_HEAD" = "$head" ] && [ -f "$dir/$check" ]; then
            log_info "$name ${head:0:12} is up to date"
            return 0
        elif (( ! FORCE )) && [ -n "$(git -C "$dir" status --porcelain --untracked-files=no 2> /dev/null)" ]; then
            log_warn "$name ${head:0:12} is behind $repo but has local changes; left as it is"
            return 0
        else
            log_progress "Updating $name from $repo..."

            if ! sync_checkout "$name" "$dir"; then
                if [ ! -f "$dir/$check" ]; then
                    log_error "Failed to update $name and no usable copy exists"
                    return 1
                fi

                log_warn "Could not update $name; keeping ${head:0:12}"
                return 0
            fi
        fi
    fi

    log_success "$name $(git -C "$dir" rev-parse --short HEAD 2> /dev/null)"
}

fetch_hde() {
    local dir="$DEPS/minhook"
    local patch="$ROOT/tools/hde64.patch"

    fetch_pinned minhook "$MINHOOK_REPO" "$MINHOOK_REV" src/hde/hde64.c || return 1

    if git -C "$dir" apply --ignore-whitespace --check "$patch" 2> /dev/null; then
        git -C "$dir" apply --ignore-whitespace "$patch" || {
            log_error "Failed to apply tools/hde64.patch to MinHook"
            return 1
        }
    elif ! git -C "$dir" apply --ignore-whitespace --reverse --check "$patch" 2> /dev/null; then
        log_error "tools/hde64.patch no longer applies to MinHook ${MINHOOK_REV:0:12}"
        return 1
    fi
}

fetch_elfldr() {
    fetch_latest elfldr "$ELFLDR_REPO" headers/notify.h "${ELFLDR_DIR-}" || return 1

    if [ -n "${ELFLDR_LOCAL_DIR-}" ]; then
        log_info "Copying the local elfldr from $ELFLDR_LOCAL_DIR"
        (cd "$ELFLDR_LOCAL_DIR" && tar --exclude=.git --exclude=build --exclude=deps --exclude=stress-test -cf - .) |
            (cd "$DEPS/elfldr" && tar -xmf -) || return 1
        rm -rf "$DEPS/elfldr/build"
        find "$DEPS/elfldr" -type f \( -name '*.c' -o -name '*.h' -o -name 'Makefile*' \) -not -path '*/.git/*' -exec sed -i 's/\r$//' {} +
    fi
}

fetch_deps() {
    fetch_latest lib-ptrace "$PTRACE_REPO" headers/ptrace.h "${PTRACE_DIR-}" &&
        fetch_latest ps4-kstuff "$KSTUFF_REPO" Makefile "${KSTUFF_DIR-}" &&
        fetch_latest NineS "$NINES_REPO" headers/nineS.hpp "${NINES_DIR-}" &&
        fetch_json &&
        fetch_hde &&
        fetch_pinned tinyxml2 "$TINYXML2_REPO" "$TINYXML2_REV" tinyxml2.h &&
        fetch_pinned tiny-aes "$TINYAES_REPO" "$TINYAES_REV" aes.c &&
        fetch_pinned xz-embedded "$XZ_REPO" "$XZ_REV" linux/lib/xz/xz_private.h &&
        fetch_elfldr
}

local_revision() {
    {
        git -C "$1" rev-parse HEAD
        git -C "$1" diff HEAD
        git -C "$1" status --porcelain
    } 2> /dev/null | sha256sum | cut -c1-12
}

patch_service_notifications() {
    local dir="$1"
    python3 - "$dir" <<'PYEOF'
import os, re, sys

root = sys.argv[1]
icon_uri = "file:///user/data/STInjector/assets/icons/logo_small.png"

new_struct = """typedef struct notify_request {
  int type;
  int req_id;
  int priority;
  int msg_id;
  int target_id;
  int user_id;
  int unk1;
  int unk2;
  int app_id;
  int error_num;
  int unk3;
  unsigned char use_icon_uri;
  char message[1024];
  char icon_uri[1024];
  char reserved[1024];
} notify_request_t;"""

for r, _, files in os.walk(root):
    if ".git" in r.split(os.sep):
        continue
    for fn in files:
        if not fn.endswith((".c", ".cpp", ".h")):
            continue
        p = os.path.join(r, fn)
        txt = open(p, "r", encoding="utf-8", errors="replace").read()
        orig = txt

        txt = re.sub(
            r"typedef\s+struct\s+notify_request\s*\{[^}]*char\s+useless1?\s*\[\s*45\s*\]\s*;[^}]*\}\s*notify_request_t\s*;",
            new_struct,
            txt,
            flags=re.S,
        )
        if "req.use_icon_uri = 1;" not in txt:
            txt = re.sub(
                r"((?:bzero\s*\(\s*&req\s*,\s*sizeof\s*\(?req\)?\s*\)|notify_request_t\s+req\s*=\s*\{0\})\s*;)",
                f'\\1\n  req.target_id = -1;\n  req.use_icon_uri = 1;\n  strncpy(req.icon_uri, "{icon_uri}", sizeof(req.icon_uri) - 1);',
                txt,
            )
        txt = txt.replace(
            'notify("Serving BIN loader server on %s:%u (%s)", address, port, name);',
            'notify("BIN Loader Ready (%s:%u)", address, port);',
        )
        txt = txt.replace(
            'notify("Serving FTP on %s:%d (%s)", ip, port, ifa->ifa_name);',
            'notify("FTP Server Ready (%s:%d)", ip, port);',
        )
        txt = txt.replace(
            'notify("Serving /dev/klog on %s:%d (%s)", ip, port, ifname);',
            'notify("Klog Server Ready (%s:%d)", ip, port);',
        )
        txt = txt.replace(
            'notify("Serving shell on %s:%d (%s)", ip, port, ifname);',
            'notify("Shell Server Ready (%s:%d)", ip, port);',
        )
        txt = txt.replace("Serving Discord RPC on %s", "Discord RPC Ready (%s)")
        txt = txt.replace("Serving GDB on %s", "GDB Server Ready (%s)")
        if fn == "main.c" and ("Serving /dev/klog" in orig or "klogsrv" in root):
            txt = txt.replace("int notify_user = 1;", "int notify_user = 0;")

        if txt != orig:
            open(p, "w", encoding="utf-8", newline="\n").write(txt)
PYEOF
}

make_service() (
    name="$1"; url="$2"; makefile="$3"; goal="$4"; destination="$PWD/$5"; source_dir="$6"; deps_mode="$7"
    temp_dir="$(mktemp -d)" || exit 1
    trap 'rm -rf -- "$temp_dir"' EXIT

    if [ -n "$source_dir" ]; then
        mkdir -p "$temp_dir/source" || exit 1
        (cd "$source_dir" && tar --exclude=.git --exclude=build --exclude=deps -cf - .) |
            (cd "$temp_dir/source" && tar -xf -) || exit 1
        find "$temp_dir/source" -type f \( -name '*.c' -o -name '*.h' -o -name 'Makefile*' \) -exec sed -i 's/\r$//' {} +
        git -C "$temp_dir/source" init -q &&
            git -C "$temp_dir/source" add -A > /dev/null &&
            git -C "$temp_dir/source" -c user.name=build -c user.email=build@localhost commit -q -m "local source" || exit 1
    elif ! git clone --quiet --depth 1 "$url" "$temp_dir/source"; then
        log_error "Could not download $url"
        exit 1
    fi

    if [ -n "$deps_mode" ] || [ -d "$DEPS/elfldr" ]; then
        patch_service_notifications "$DEPS/elfldr"
    fi
    patch_service_notifications "$temp_dir/source"

    make_env=()
    make_args=()

    case "$deps_mode" in
        env) make_env=("DEPS_DIR=$DEPS") ;;
        arg) make_args=("DEPS_DIR=$DEPS") ;;
    esac

    env -u MAKEFLAGS -u MFLAGS -u MAKELEVEL "${make_env[@]}" \
        make -C "$temp_dir/source" -f "$makefile" -j"$(nproc)" "${make_args[@]}" "$goal" > "$temp_dir/make.log" 2>&1 || {
        log_error "make failed while building $name"
        tail -n 20 "$temp_dir/make.log" | sed 's/^/    /'
        exit 1
    }

    install_asset "$temp_dir/source/$goal" "$destination" || {
        log_error "Could not install $5"
        exit 1
    }
)

build_service() {
    local name="$1" repo="$2" makefile="$3" goal="$4" source_dir="${5-}" deps_mode="${6-}"
    local asset="$ASSET_DIR/$name.elf" url="$DEPS_HOST/$repo.git" revision state

    if [ -n "$source_dir" ]; then
        revision="local-$(local_revision "$source_dir")"
    elif remote_head "$url"; then
        revision="$REMOTE_HEAD"
    else
        keep_existing "$asset" "Could not check $name against $url"
        return
    fi

    state="$revision $(deps_state)"

    if asset_current "$asset" "$state" "$SDK_DIR"; then
        log_info "$name ${revision:0:12} is up to date"
        return 0
    fi

    log_progress "Building $name ${revision:0:12}${source_dir:+ from $source_dir}..."

    if ! make_service "$name" "$url" "$makefile" "$goal" "$asset" "$source_dir" "$deps_mode"; then
        keep_existing "$asset" "Could not build $name"
        return
    fi

    write_stamp "$asset" "$state"
    log_success "Installed $asset"
}

build_services() {
    local console="$1"
    local suffix="-$console"
    if [ "$console" = "ps4" ]; then
        suffix="_nxg-$console"
    fi

    build_service ftpsrv "$FTPSRV_REPO" "Makefile.$console" "build/$console/ftpsrv${suffix}.elf" &&
        build_service klogsrv "$KLOGSRV_REPO" "Makefile.$console" "build/$console/klogsrv${suffix}.elf" &&
        build_service websrv "$WEBSRV_REPO" "Makefile.$console" "build/$console/websrv${suffix}.elf" "" env &&
        build_service shsrv "$SHSRV_REPO" "Makefile.$console" "build/$console/shsrv${suffix}.elf" "${SHSRV_LOCAL_DIR-}" env &&
        build_service rpcsrv "$RPCSRV_REPO" "Makefile.$console" "build/$console/rpcsrv-$console.elf" &&
        build_service gdbsrv "$GDBSRV_REPO" "Makefile.$console" "build/$console/gdbsrv${suffix}.elf"
}

build_elfldr() {
    local console="$1" elfldr_dir ptrace_dir make_log entry artifact destination
    shift

    elfldr_dir="$(cd "${ELFLDR_DIR:-$DEPS/elfldr}" && pwd)" || return 1
    ptrace_dir="$(cd "${PTRACE_DIR:-$DEPS/lib-ptrace}" && pwd)" || return 1
    make_log="$(mktemp)" || return 1
    patch_service_notifications "$elfldr_dir"

    if (( FORCE )) && [ -z "${ELFLDR_DIR-}" ]; then
        rm -rf -- "$elfldr_dir/build/$console"
    fi

    if ! make -C "$elfldr_dir" -j"$(nproc)" "PLATFORM=$console" "PTRACE_DIR=$ptrace_dir" all > "$make_log" 2>&1; then
        tail -n 20 "$make_log" | sed 's/^/    /'
        rm -f -- "$make_log"
        keep_existing "$ASSET_DIR/${1#*:}" "make failed while building the $console ELF loader"
        return
    fi

    rm -f -- "$make_log"

    for entry in "$@"; do
        artifact="$elfldr_dir/${entry%%:*}"
        destination="$ASSET_DIR/${entry#*:}"

        if [ -f "$destination" ] && cmp -s "$artifact" "$destination"; then
            log_info "${entry#*:} is up to date"
        elif install_asset "$artifact" "$destination"; then
            log_success "Installed $destination"
        else
            log_error "Could not install $artifact as $destination"
            return 1
        fi
    done
}

fetch_release() {
    local repo="$1" asset_re="$2" out_path="$3" tag asset_url

    tag="$(curl -fsSI --connect-timeout 10 --max-time 30 -o /dev/null -w '%{redirect_url}' "https://github.com/$repo/releases/latest" 2> /dev/null)"
    tag="${tag##*/}"

    if [ -z "$tag" ]; then
        keep_existing "$out_path" "Could not check the latest $repo release"
        return
    fi

    if asset_current "$out_path" "$tag" ""; then
        log_info "$repo $tag is up to date"
        return 0
    fi

    log_progress "Downloading $repo $tag..."

    asset_url="$(curl -fsSL --connect-timeout 20 --max-time 120 "https://api.github.com/repos/$repo/releases/tags/$tag" 2> /dev/null |
        grep -oE '"browser_download_url": "[^"]+"' |
        sed 's/.*: "//;s/"$//' |
        grep -E "$asset_re" |
        head -n1)"

    if [ -z "$asset_url" ]; then
        keep_existing "$out_path" "No asset matching '$asset_re' in $repo $tag"
        return
    fi

    mkdir -p "$(dirname "$out_path")" || return 1

    if ! curl -fsSL --connect-timeout 20 --max-time 600 --retry 3 -o "$out_path.part" "$asset_url" || [ ! -s "$out_path.part" ]; then
        rm -f "$out_path.part"
        keep_existing "$out_path" "Failed to download $asset_url"
        return
    fi

    mv -f "$out_path.part" "$out_path" || return 1
    write_stamp "$out_path" "$tag"
    log_success "Installed $out_path"
}

require_assets() {
    local file missing=0

    for file in "$@"; do
        if [ ! -s "$ASSET_DIR/$file" ]; then
            log_error "Missing prebuilt asset: $ROOT/$ASSET_DIR/$file"
            missing=1
        fi
    done

    return "$missing"
}

prerequisites_ps4() {
    build_elfldr ps4 build/ps4/elfldr_nxg-ps4.bin:elfldr-ps4.bin build/ps4/elfldr_nxg-ps4.elf:elfldr-ps4.elf &&
        build_service binldr "$BINLDR_REPO" Makefile.ps4 build/binldr.elf "" arg &&
        build_services ps4 &&
        require_assets elfldr-ps4.bin elfldr-ps4.elf binldr.elf ftpsrv.elf klogsrv.elf websrv.elf shsrv.elf \
            rpcsrv.elf gdbsrv.elf
}

prerequisites_ps5() {
    build_elfldr ps5 build/ps5/elfldr-ps5.elf:elfldr-ps5.elf &&
        build_services ps5 &&
        FORCE=0 fetch_release "$KSTUFF_NG_REPO" kstuff.elf "$ASSET_DIR/kstuff-ng.elf" &&
        require_assets elfldr-ps5.elf ftpsrv.elf klogsrv.elf websrv.elf shsrv.elf rpcsrv.elf gdbsrv.elf \
            kstuff-ng.elf
}

fetch_deps || exit 1

for platform in "${PLATFORMS[@]}"; do
    log_separator

    if (( FORCE )); then
        log_info "Rebuilding the $platform prerequisites..."
    else
        log_info "Checking the $platform prerequisites..."
    fi

    log_blank

    ASSET_DIR="assets/$platform"
    STAMP_DIR="$ROOT/output/$platform/prerequisites"
    sdk_var="${platform}_PAYLOAD_SDK"
    SDK_DIR="${!sdk_var}"

    "prerequisites_${platform,,}" || exit 1
done

log_separator
