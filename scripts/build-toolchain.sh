#!/bin/bash
# Compila e instala el toolchain m68k-elf de Betawise (make toolchain).
# Instalacion (binarios y librerias): ~/.local en la eMMC.
# Fuentes (src/), compilacion (build/) y logs: en la SD.
set -u

REPO=/mnt/sd/projects/betawise
LOGDIR=/mnt/sd/projects/_logs
LOG=$LOGDIR/toolchain.log
STATUS=$LOGDIR/toolchain.status
export PATH="$HOME/.local/bin:$PATH"

mkdir -p "$LOGDIR"
: > "$LOG"
exec >>"$LOG" 2>&1
st() { echo "$1 $(date '+%F %T')" > "$STATUS"; echo "[status] $1"; }

st START
echo "host: $(uname -m), cores: $(nproc)"

# 1) Dependencias (mismas que el CI + herramientas de compilacion)
PKGS="build-essential wget xz-utils libgmp-dev libmpfr-dev libmpc-dev python3-pil"
MISSING=""
for p in $PKGS; do dpkg -s "$p" >/dev/null 2>&1 || MISSING="$MISSING $p"; done
if [ -n "$MISSING" ]; then
  echo "faltan paquetes:$MISSING"
  if sudo -n true 2>/dev/null; then
    sudo -n apt-get install -y $MISSING || { st FAILED_APT; exit 2; }
  else
    echo "sin sudo sin contrasena; instalar manualmente: sudo apt-get install$MISSING"
    st FAILED_SUDO; exit 2
  fi
fi
which g++ make wget >/dev/null || { st FAILED_TOOLS; exit 2; }

# 2) Fuentes por HTTPS (mismos tarballs que usa el Makefile) en m68k-elf/src (SD)
cd "$REPO/m68k-elf" || { st FAILED_CD; exit 2; }
mkdir -p src
fetch() { # $1=dir $2=url $3=tar flag
  [ -f "src/$1/configure" ] && { echo "ya existe src/$1"; return 0; }
  echo "descargando $2"
  ( cd src && wget -nv "$2" -O - | tar "$3" ) || return 1
  [ -f "src/$1/configure" ]
}
fetch binutils-2.46.1 https://ftp.gnu.org/pub/gnu/binutils/binutils-2.46.1.tar.xz xJ || { st FAILED_FETCH_BINUTILS; exit 3; }
fetch gcc-16.1.0 https://ftp.gnu.org/pub/gnu/gcc/gcc-16.1.0/gcc-16.1.0.tar.xz xJ || { st FAILED_FETCH_GCC; exit 3; }
fetch newlib-4.6.0.20260123 https://sourceware.org/pub/newlib/newlib-4.6.0.20260123.tar.gz xz || { st FAILED_FETCH_NEWLIB; exit 3; }

# 3) Compilar e instalar (PREFIX por defecto = ~/.local)
st BUILDING
cd "$REPO" && make toolchain MAKEINFO=true || { st FAILED_BUILD; exit 4; }

# 4) PATH permanente y prueba
for f in "$HOME/.profile" "$HOME/.bashrc"; do
  grep -q 'HOME/.local/bin' "$f" 2>/dev/null || echo 'export PATH="$HOME/.local/bin:$PATH"' >> "$f"
done
m68k-elf-gcc --version | head -1 || { st FAILED_VERIFY; exit 5; }
st DONE
