#!/bin/bash
# Le bâti du bac à sable de LuciformResearch, à luciepc et sans root, sous `poste cpu` (tools/poste de rag3db) :
#   luciform/batir.sh firecracker   le binaire, cible musl, avec la politique seccomp de l'amont
#   luciform/batir.sh noyau <dossier des sources de Linux, signées et vérifiées>   le vmlinux de la micro-VM
#   luciform/batir.sh image <sortie>   l'image outillée (racine ext4), son init, et son manifeste de paquets
# Rien ne demande sudo. La cible musl veut musl-gcc (paquet musl) et des en-têtes du noyau sans ceux de glibc ; le noyau
# veut bc ; l'image se bâtit depuis les paquets de l'hôte, que son manifeste nomme avec leur version.
set -euo pipefail
ICI=$(cd "$(dirname "$0")" && pwd); RACINE_FC=$(dirname "$ICI")
case "${1:-}" in
  firecracker)
    K=$(mktemp -d); for d in linux asm asm-generic; do ln -s /usr/include/$d $K/$d; done; trap 'rm -rf "$K"' EXIT
    cd "$RACINE_FC"
    CC_x86_64_unknown_linux_musl=musl-gcc CFLAGS_x86_64_unknown_linux_musl="-idirafter $K" BINDGEN_EXTRA_CLANG_ARGS_x86_64_unknown_linux_musl="-idirafter $K" \
      cargo build --release --target x86_64-unknown-linux-musl -p firecracker -p jailer
    ! grep -q unimplemented.json "${CARGO_TARGET_DIR:-target}/x86_64-unknown-linux-musl/release/build/firecracker-"*/output 2>/dev/null || { echo "la politique seccomp n'est pas celle de musl" >&2; exit 1; } ;;
  noyau)
    S=${2:?le dossier des sources de Linux}; cp "$ICI/../resources/guest_configs/microvm-kernel-ci-x86_64-6.1.config" "$S/.config"
    make -C "$S" olddefconfig; make -C "$S" -j "${POSTE_FILS:-8}" vmlinux ;;
  image)
    O=${2:?la sortie}; rm -rf "$O/racine"; mkdir -p "$O"
    python3 -I "$ICI/batir_racine.py" "$O/racine"
    musl-gcc -static -O2 -o "$O/racine/sbin/init" "$ICI/init.c"
    T=$(du -sm "$O/racine" | cut -f1); rm -f "$O/racine.ext4"; truncate -s $((T + T / 4 + 64))M "$O/racine.ext4"
    mke2fs -q -t ext4 -E root_owner=0:0 -d "$O/racine" "$O/racine.ext4"
    sha256sum "$O/racine.ext4" | cut -d' ' -f1 > "$O/racine.ext4.sha256"; echo "image : $O/racine.ext4, $(cat "$O/racine.ext4.sha256")" ;;
  *) sed -n '2,8p' "$0"; exit 2 ;;
esac
