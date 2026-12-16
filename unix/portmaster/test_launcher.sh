#!/bin/bash
set -eu
src=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
root="$tmp/ports with spaces/pal98hd_linux"
mkdir -p "$root/data"
entry="$tmp/ports with spaces/仙剑98重置版.sh"
cp "$src/仙剑98重置版.sh" "$entry"
export TEST_ROOT="$root"
cat > "$root/sdlpal-direct" <<'STUB'
#!/bin/bash
set -eu
if [[ -n ${EXPECT_LIBS:-} ]]; then
    [[ $LD_LIBRARY_PATH == "$TEST_ROOT/lib:$EXPECT_LIBS" ]]
fi
if [[ $PWD == "$TEST_ROOT/data/game" ]]; then
    [[ -z ${PAL98PAK:-} && -z ${PAL_DIRECT_PAK:-} ]]
    touch loose
    exit
fi
[[ "$PWD" == "$TEST_ROOT/data/direct-save" ]]
[[ "$PAL98PAK" == "$TEST_ROOT/data/原始 包.PAL98PAK" ]]
[[ -f "$PAL98PAK" && -f sdlpal.cfg && ! -e pak ]]
touch ready
STUB
chmod +x "$root/sdlpal-direct"
if "$entry"; then exit 1; fi
grep -q 'pal98hd_linux/data' "$root/直读.log"
touch "$root/data/原始 包.PAL98PAK"
"$entry"
test -f "$root/data/direct-save/ready"
# Fixture for the NUL-separated device tree on non-ARM CI hosts.
sed 's|/proc/device-tree/compatible|./compatible|g' "$entry" > "$tmp/fixture.sh"
shim=/mnt/SDCARD/System/lib:/usr/trimui/lib
printf 'board\0allwinner,a523\0' > "$root/compatible"
PAL_PORT_DIR="$root" LD_LIBRARY_PATH="$shim" EXPECT_LIBS=/usr/lib:/lib bash "$tmp/fixture.sh"
PAL_PORT_DIR="$root" LD_LIBRARY_PATH=/custom EXPECT_LIBS=/custom bash "$tmp/fixture.sh"
printf 'allwinner,a5230\0' > "$root/compatible"
PAL_PORT_DIR="$root" LD_LIBRARY_PATH="$shim" EXPECT_LIBS="$shim" bash "$tmp/fixture.sh"
echo '# user' >> "$root/data/direct-save/sdlpal.cfg"
"$entry"
grep -q '# user' "$root/data/direct-save/sdlpal.cfg"
touch "$root/data/second.pal98pak"
if "$entry"; then exit 1; fi
mkdir -p "$root/data/game/hd2d"
touch "$root/data/game/sss.mkf" "$root/data/game/hd2d/glyphs.tsv"
rm "$root/data/second.pal98pak" "$root/data/direct-save/ready"
"$entry"
test -f "$root/data/direct-save/ready"
test ! -e "$root/data/game/loose"
touch "$root/data/game/sdlpal.cfg" "$root/data/game/"{data,fbp,mgo,ball,f,fire,rgm,abc,map}.mkf
PAL98PAK=stale PAL_DIRECT_PAK=stale "$entry"
test -f "$root/data/game/loose"
mv "$root" "$tmp/alternate port"
export TEST_ROOT="$tmp/alternate port"
rm "$TEST_ROOT/data/game/loose"
PAL_PORT_DIR="$TEST_ROOT" "$entry"
test -f "$TEST_ROOT/data/game/loose"
echo "PortMaster launcher OK"
