#!/bin/zsh
# Builds build/Longmode.app from this folder. docs/BUILDING.md explains every step and what to do when one fails.
#   scripts/build.sh            JOBS=4 scripts/build.sh uses fewer processor cores
# Nothing is installed on your Mac and no step asks for a password. Run it again after a change: it only does what is needed.
set -euo pipefail
unset PKG_CONFIG_PATH CDPATH
root=${0:A:h:h}
source=$root/Source
out=$root/build
runtime=$out/runtime
prefix=$out/prefix
downloads=$out/downloads
jobs=${JOBS:-$(sysctl -n hw.perflevel0.physicalcpu)}

step() { print -P "%B$*%b" }
stop() { print -u2 -r -- "$*"; exit 1 }

# ---- 1. Is everything here? ----

[[ $(uname -m) == arm64 ]] || stop "Longmode needs a Mac with Apple silicon."
macos=$(sw_vers -productVersion)
(( ${macos%%.*} >= 26 )) || stop "Longmode needs macOS 26 or later. This Mac has $macos."
[[ $root != *[[:space:]:]* ]] || stop "QEMU can't be built in a folder with a space or a colon in its path: $root"
xcode=$(xcodebuild -version 2>/dev/null | sed -n 's/^Xcode \([0-9]*\).*/\1/p') || true
(( ${xcode:-0} >= 26 )) || stop "Longmode needs Xcode 26 or later, not only the command line tools. If it is installed, choose it with:
  sudo xcode-select --switch /Applications/Xcode.app"
command -v brew > /dev/null || stop "Homebrew is missing: https://brew.sh"
homebrew=$(brew --prefix)
missing=()
for p in glib libusb ninja pixman sdl2-compat; do [[ -d $homebrew/opt/$p ]] || missing+=($p); done
(( $#missing == 0 )) || stop "Some parts are missing. Install them and start this script again:
  brew install $missing"
pgrep -qf "$out/Longmode.app/Contents/" && stop "Quit Longmode first."
mkdir -p $downloads

# ---- 2. What isn't ours: downloads, each with a fixed checksum or commit ----

fetch() { # URL SHA-256 FILE
  local file=$downloads/$3
  [[ -f $file ]] && print -r -- "$2  $file" | shasum -a 256 -c --status && return
  step "Downloading $3"
  curl -fL --retry 4 --connect-timeout 20 --progress-bar -o $file.part $1
  print -r -- "$2  $file.part" | shasum -a 256 -c --status || { rm $file.part; stop "$1 isn't the file it should be, so it was thrown away." }
  mv $file.part $file
}

checkout() { # NAME URL COMMIT [FOLDER ...]: one commit, and only the folders named
  local at=$out/sources/$1
  [[ -f $at/.commit && $(<$at/.commit) == $3 ]] && return
  step "Fetching the source of $1"
  rm -rf $at
  git init -q $at
  git -C $at remote add origin $2
  (( $# == 3 )) || git -C $at sparse-checkout set --cone ${@:4}
  git -C $at fetch -q --depth 1 --filter=tree:0 origin $3
  git -C $at checkout -q --detach FETCH_HEAD
  print -r -- $3 > $at/.commit
}

pinned() { # NAME: its URL and commit in upstream-sources.json
  python3 -I -c 'import json, sys; s = json.load(open(sys.argv[1]))[sys.argv[2]]; print(s["url"], s["commit"])' $source/vendor/upstream-sources.json $1
}

releases=https://github.com/HongyuS/VirtualAeroGlassOnAppleSilicon/releases/download
fetch $releases/v3.0.0-beta.1/VirtualAeroGlass.zip 41e2f67b2c1b7f9a8e4d0c47cd0fe90bdf2b3ab99735683c36e66510c07b35d7 VirtualAeroGlass-3.0.0-beta.1.zip
# The graphics layer of that release has shaders for macOS 27. macOS 26 refuses them, and Windows stands there with a frozen picture. This older release has the same layer for macOS 26.
[[ $macos == 26.* ]] && fetch $releases/v2.3-alpha.5/VirtualAeroGlass.zip 0763d07909a722b3ae5d6bb83d9a3fe83806732733027077162afaa25f4c913a VirtualAeroGlass-2.3-alpha.5.zip
checkout epoxy $(pinned libepoxy)
checkout virglrenderer $(pinned virglrenderer) src
checkout angle $(pinned webkit_angle) Source/ThirdParty/ANGLE/include
checkout slirp https://gitlab.freedesktop.org/slirp/libslirp.git 73e7e5f592966de8cda3479869328c3dd7a13ef8 # v4.9.8, as in the runtime

# ---- 3. The runtime: the libraries, the firmware and the tools for Windows that Virtual Aero Glass ships ----

replace() { # NEW NAME: put another build of a library in the place of the one called NAME
  local to=$runtime/lib/$2.dylib dep changes=(-id @rpath/$2.dylib)
  cp -f $1 $to.new
  chmod u+w $to.new
  for dep in $(otool -L $1 | tail -n +3 | awk '{ print $1 }'); do
    [[ $dep == (/usr/lib/|/System/|@rpath/)* ]] && continue
    [[ -e $runtime/lib/${dep:t} ]] || stop "$1 needs ${dep:t}, which Longmode doesn't have."
    changes+=(-change $dep @rpath/${dep:t})
  done
  otool -l $1 | grep -q 'path @loader_path ' || changes+=(-add_rpath @loader_path)
  install_name_tool $changes $to.new 2> /dev/null
  codesign --force --sign - $to.new 2> /dev/null
  mv -f $to.new $to
}

unzipped() { # ZIP FOLDER
  [[ -d $out/$2 ]] || { ditto -x -k $downloads/$1 $out/$2.new && mv $out/$2.new $out/$2 }
}

glib=$(cd $homebrew/opt/glib && pwd -P) libusb=$(cd $homebrew/opt/libusb && pwd -P)
state="$macos $glib $libusb"
if [[ ! -f $runtime/.state || $(<$runtime/.state) != $state ]]; then
  step "Preparing the runtime for macOS $macos"
  unzipped VirtualAeroGlass-3.0.0-beta.1.zip original
  rm -rf $runtime
  cp -Rc "$out/original/Virtual Aero Glass.app/Contents/Resources/Runtime" $runtime
  # The original's copies need a function that only macOS 27 has. Homebrew's are made for the macOS they are installed on.
  for n in libglib-2.0.0 libgobject-2.0.0 libgmodule-2.0.0 libgio-2.0.0; do replace $glib/lib/$n.dylib $n; done
  replace $libusb/lib/libusb-1.0.0.dylib libusb-1.0.0
  if [[ $macos == 26.* ]]; then
    unzipped VirtualAeroGlass-2.3-alpha.5.zip original-26
    for n in libEGL libGLESv2; do replace "$out/original-26/Virtual Aero Glass.app/Contents/Resources/Runtime/lib/$n.dylib" $n; done
  fi
  # Its programs only take libraries with the original's signature, and those above have none. The virtual TPM wouldn't start, and Windows 11 not without it.
  for f in bin/qemu-img libexec/swtpm libexec/virgl_render_server; do codesign --force --sign - --identifier dev.longmode.${f:t} $runtime/$f 2> /dev/null; done
  python3 -I $root/scripts/check-runtime.py $runtime $macos
  print -r -- $state > $runtime/.state
fi

# ---- 4. The engine ----

step "Building the engine"
log=$out/engine.log
VIM_SOURCE_ROOT=$source zsh $source/HybridHypervisor/build.sh release --library-only > $log 2>&1 || { tail -30 $log; stop "The engine wasn't built. The whole log: $log" }

# ---- 5. QEMU, with the engine inside ----

pc() { # NAME VERSION CFLAGS LIBS: what pkg-config says about a library
  print -r -- "Name: $1
Description: $1
Version: $2
Cflags: $3
Libs: -L$prefix/lib $4" > $prefix/lib/pkgconfig/$1.pc
}
version() { sed -n 's/^Version: //p' $homebrew/opt/$1/lib/pkgconfig/$2.pc }

if [[ ! -f $prefix/.state || $(<$prefix/.state) != $state ]]; then
  step "Preparing QEMU's build"
  rm -rf $prefix $out/qemu
  mkdir -p $prefix/{lib/pkgconfig,include/{epoxy,slirp,virgl}}
  python3 -m venv $prefix/python
  $prefix/python/bin/pip -q --disable-pip-version-check install pkgconf==3.0.7.post0
  # Headers from the pinned sources, libraries from the runtime
  cp $out/sources/epoxy/include/epoxy/*.h $prefix/include/epoxy/
  for r in gl egl egl_angle_ext; do
    python3 -I $out/sources/epoxy/src/gen_dispatch.py --header --no-source --outputdir=$prefix/include/epoxy $out/sources/epoxy/registry/$r.xml
  done
  cp $out/sources/virglrenderer/src/virglrenderer.h $prefix/include/virgl/
  virgl=$(sed -n "s/.*version: '\([0-9.]*\)'.*/\1/p" $out/sources/virglrenderer/meson.build | head -1)
  v=(${(s:.:)virgl})
  sed "s/@VIRGL_MAJOR_VERSION@/$v[1]/;s/@VIRGL_MINOR_VERSION@/$v[2]/;s/@VIRGL_MICRO_VERSION@/$v[3]/" $out/sources/virglrenderer/src/virgl-version.h.meson > $prefix/include/virgl/virgl-version.h
  cp $out/sources/slirp/src/libslirp.h $prefix/include/slirp/
  sed 's/@SLIRP_MAJOR_VERSION@/4/;s/@SLIRP_MINOR_VERSION@/9/;s/@SLIRP_MICRO_VERSION@/8/;s/@SLIRP_VERSION_STRING@/"4.9.8"/' $out/sources/slirp/src/libslirp-version.h.in > $prefix/include/slirp/libslirp-version.h
  for pair in epoxy.0:epoxy slirp.0:slirp virglrenderer.1:virglrenderer glib-2.0.0:glib-2.0 intl.8:intl pixman-1.0:pixman-1 usb-1.0.0:usb-1.0 SDL2-2.0.0:SDL2; do
    ln -s $runtime/lib/lib${pair%:*}.dylib $prefix/lib/lib${pair#*:}.dylib
  done
  opt=$homebrew/opt
  g=$(version glib glib-2.0)
  pc glib-2.0 $g "-I$opt/glib/include/glib-2.0 -I$opt/glib/lib/glib-2.0/include -I$opt/gettext/include" "-lglib-2.0 -lintl"
  for n in gthread-2.0 gmodule-export-2.0 gmodule-no-export-2.0; do pc $n $g "" -lglib-2.0; done
  pc pixman-1 $(version pixman pixman-1) -I$opt/pixman/include/pixman-1 -lpixman-1
  pc slirp 4.9.8 -I$prefix/include/slirp -lslirp
  pc epoxy 1.5.11 -I$prefix/include -lepoxy
  print -l epoxy_has_glx=0 epoxy_has_egl=1 epoxy_has_wgl=0 >> $prefix/lib/pkgconfig/epoxy.pc
  pc virglrenderer $virgl -I$prefix/include/virgl -lvirglrenderer
  pc libusb-1.0 $(version libusb libusb-1.0) -I$opt/libusb/include/libusb-1.0 -lusb-1.0
  pc sdl2 $(version sdl2-compat sdl2) "-I$opt/sdl2-compat/include/SDL2 -I$opt/sdl2-compat/include -D_THREAD_SAFE" -lSDL2
  print -r -- $state > $prefix/.state
fi

mkdir -p $out/qemu
log=$out/qemu.log
export PKG_CONFIG=$prefix/python/bin/pkgconf PKG_CONFIG_LIBDIR=$prefix/lib/pkgconfig
if [[ ! -f $out/qemu/build.ninja ]]; then
  step "Configuring QEMU"
  (cd $out/qemu && $source/vendor/qemu/configure --target-list=x86_64-softmmu --without-default-features --enable-tcg --disable-hvf --disable-pvg \
    --enable-pixman --enable-slirp --enable-sdl --enable-coreaudio --enable-libusb --enable-tpm --enable-tools --enable-hmp --enable-cocoa --enable-opengl --enable-virglrenderer \
    --disable-docs --disable-guest-agent --disable-werror --disable-rust --disable-plugins --enable-download \
    -Dhvdbt_engine=$source/HybridHypervisor \
    --extra-cflags=-I$out/sources/angle/Source/ThirdParty/ANGLE/include \
    --extra-ldflags="-L$prefix/lib -Wl,-rpath,@executable_path/../lib") > $log 2>&1 || { rm -f $out/qemu/build.ninja; tail -30 $log; stop "QEMU's build can't start. The whole log: $log" }
fi
step "Building QEMU"
nice ninja -C $out/qemu -j $jobs qemu-system-x86_64 > $log 2>&1 || { grep -A8 -m3 -E 'error:|FAILED' $log || tail -30 $log; stop "QEMU wasn't built. The whole log: $log" }

# ---- 6. The app ----

step "Building the app"
python3 $source/scripts/build-app --ui-only --configuration Release --output $out/app/Longmode.app

# ---- 7. All together, signed for this Mac only ----

step "Putting it together"
new=$out/Longmode.app.new
rm -rf $new
cp -Rc $out/app/Longmode.app $new
cp -Rc $runtime $new/Contents/Resources/Runtime
rm $new/Contents/Resources/Runtime/.state
qemu=$new/Contents/Resources/Runtime/bin/qemu-system-x86_64
cp -f $out/qemu/qemu-system-x86_64 $qemu
codesign --force --sign - --identifier dev.longmode.qemu --entitlements $source/support/QEMU.entitlements $qemu 2> /dev/null
codesign --force --sign - $new 2> /dev/null
codesign --verify --deep --strict $new
$qemu --version | head -1
rm -rf $out/Longmode.app
mv $new $out/Longmode.app
step "Done: $out/Longmode.app"
