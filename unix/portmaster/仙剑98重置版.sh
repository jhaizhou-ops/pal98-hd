#!/bin/bash
set -eu
ports=$(cd "$(dirname "$0")" && pwd)
root="${PAL_PORT_DIR:-$ports/pal98hd_linux}"
cd "$root"
exec 9>运行锁
flock -n 9 || exit 1
# TrimUI A523 prepends SD-card EGL/DRM shims that crash native SDL3.
# Use the firmware Mali stack only when that path is actually inherited.
if [[ ":${LD_LIBRARY_PATH:-}:" == *:/mnt/SDCARD/System/lib:* && -r /proc/device-tree/compatible ]] &&
   tr '\0' '\n' < /proc/device-tree/compatible | grep -Fxq 'allwinner,a523'; then
    LD_LIBRARY_PATH=/usr/lib:/lib
fi
export LD_LIBRARY_PATH="$root/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
unset PAL98PAK PAL_DIRECT_PAK
shopt -s nullglob nocaseglob
files=("$root"/data/*.pal98pak)
# A partial loose install must not hide a usable archive. Without an
# archive, keep supporting older loose installs that create their own cfg.
loose_ready() {
    [[ -f data/game/sss.mkf && -f data/game/hd2d/glyphs.tsv ]] || return 1
    (( ${#files[@]} )) || return 0
    local file
    for file in sdlpal.cfg {data,fbp,mgo,ball,f,fire,rgm,abc,map}.mkf; do
        [[ -f data/game/$file ]] || return 1
    done
}
if loose_ready; then
    cd data/game
    exec "$root/sdlpal-direct" >> "$root/直读.log" 2>&1
fi
if [[ ${#files[@]} != 1 || ! -f "${files[0]}" ]]; then
    echo '请在 ports/pal98hd_linux/data/ 放入一份原始 .pal98pak，并保留原包。' | tee -a 直读.log >&2
    exit 1
fi
mkdir -p data/direct-save
cd data/direct-save
export PAL98PAK="${files[0]}"
if [[ ! -e sdlpal.cfg ]]; then
    # Keep save files and logs off the read-only package.
    cat > sdlpal.cfg.tmp <<'CFG'
MessageFileName=pal98_chs.msg
LogFileName=sdlpal.log
LogLevel=1
CD=OGG
Music=RIX
EnableGPU=1
KeepAspectRatio=1
FullScreen=1
LaunchSetting=0
GamePath=./pak/game/
SavePath=./
CFG
    mv sdlpal.cfg.tmp sdlpal.cfg
fi
export PAL_DIRECT_PAK=./pak/hd2d_pack
exec "$root/sdlpal-direct" >> "$root/直读.log" 2>&1
