#!/bin/sh
# Compila libmgba estatica para la New 3DS con las opciones de GBA DS (scripts/mgba-options.sh)
# y el toolchain 3DS de mGBA. Salida en deps/mgba/build-3ds-lib (lo usa 3ds/Makefile).
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
export DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM
export PATH=$DEVKITARM/bin:$DEVKITPRO/tools/bin:$PATH
M=$ROOT/deps/mgba
[ -d "$M" ] || { git clone https://github.com/mgba-emu/mgba.git "$M"; git -C "$M" checkout 143adf5; }
git -C "$M" checkout -- src/third-party/zlib/zconf.h 2>/dev/null || true
eval "$(sed -n '/^MGBA_OPTS=(/,/)$/p' "$ROOT/scripts/mgba-options.sh" | tr '\n' ' ' | sed 's/^MGBA_OPTS=(/OPTS="/; s/) *$/"/')"
# El puerto 3DS de mGBA activa color de 16 bits y un unico bufer fijo para la ROM. GBA DS lee
# pixeles de 32 bits y abre varias copias del emulador: se quitan solo mientras se compila.
trap 'git -C "$M" checkout -- src/platform/3ds/CMakeLists.txt' EXIT
sed -i '' 's/ COLOR_16_BIT COLOR_5_6_5 FIXED_ROM_BUFFER//' "$M/src/platform/3ds/CMakeLists.txt"
B=$M/build-3ds-lib
# PGO (igual para libmgba y para el port): PGO=gen recoge datos en la consola
# (/gba-ds/pgo/*.gcda), se copian a 3ds/pgo-port/ y PGO=use compila optimizando con ellos.
# -fno-profile-values: el contador de llamadas indirectas de libgcov se cae en el hilo de video.
PGOFLAGS=
case "${PGO:-}" in
gen) PGOFLAGS="-fprofile-generate=/gba-ds/pgo -fno-profile-values -fprofile-prefix-path=$B" ;;
use) PGOFLAGS="-fprofile-use=$ROOT/3ds/pgo-port -fno-profile-values -fprofile-prefix-path=$B -fprofile-partial-training -fprofile-correction -Wmissing-profile -Wno-error=coverage-mismatch" ;;
esac
rm -rf "$B"; mkdir -p "$B"; cd "$B"
# BUILD_LTO=ON despues de las opciones comunes (gana el ultimo): es lo que mas mejora la velocidad.
cmake -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_TOOLCHAIN_FILE=../src/platform/3ds/CMakeToolchain.txt \
	$OPTS -DBUILD_LTO=ON -DCMAKE_C_FLAGS_RELEASE="-O3 -DNDEBUG $PGOFLAGS" .. > cmake.log 2>&1 || { tail -20 cmake.log; exit 1; }
make -j8 mgba
# flags.h declara MINIMAL_CORE, pero los .c de la biblioteca se compilan sin el: quien incluya
# flags.h (emu.c) veria un struct mCore 8 bytes mas corto y se cae al llamar core->init.
sed -i '' '/^#define MINIMAL_CORE/d' include/mgba/flags.h
echo "Listo: $B"
