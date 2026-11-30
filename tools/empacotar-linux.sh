#!/usr/bin/env bash
# Gera o AppImage e o pacote .deb do Kixenia a partir do build Release.
#
#   tools/empacotar-linux.sh            # usa build/bin/Linux/Release/xenia_edge
#
# Variáveis opcionais:
#   VERSAO       versão dos pacotes (padrão: AAAA.MM.DD+git<hash>)
#   MANTENEDOR   campo Maintainer do .deb
#   LINUXDEPLOY  pasta com linuxdeploy e linuxdeploy-plugin-appimage
#
# Saída: build/pacotes/
set -euo pipefail

# Roda os AppImages do linuxdeploy sem FUSE.
export APPIMAGE_EXTRACT_AND_RUN=1

raiz=$(cd "$(dirname "$0")/.." && pwd)
cd "$raiz"

bin_dir=build/bin/Linux/Release
binario=$bin_dir/xenia_edge
ld_dir=${LINUXDEPLOY:-$HOME/linuxdeploy}
saida=$raiz/build/pacotes
trab=$raiz/build/empacotar

hash=$(git rev-parse --short=7 HEAD)
versao=${VERSAO:-$(date +%Y.%m.%d)+git$hash}
mantenedor=${MANTENEDOR:-"davicarlos <davicarlos@users.noreply.github.com>"}

[ -x "$binario" ] || { echo "falta $binario (compile o Release)"; exit 1; }
[ -x "$ld_dir/linuxdeploy" ] || { echo "falta $ld_dir/linuxdeploy"; exit 1; }

rm -rf "$trab"
mkdir -p "$trab" "$saida"

# patchelf vem dentro do linuxdeploy.
(cd "$trab" && "$ld_dir/linuxdeploy" --appimage-extract >/dev/null)
patchelf=$trab/squashfs-root/usr/bin/patchelf

# Binário sem símbolos de depuração e com RUNPATH relativo, em vez do
# caminho absoluto da pasta de build.
mkdir -p "$trab/bin"
cp "$binario" "$trab/bin/xenia_edge"
cp -L "$bin_dir/libSDL3.so.0" "$trab/bin/libSDL3.so.0"
strip --strip-unneeded "$trab/bin/xenia_edge" "$trab/bin/libSDL3.so.0"
"$patchelf" --set-rpath '$ORIGIN' "$trab/bin/xenia_edge"

desktop() {  # $1 = linha Exec
  cat <<EOF
[Desktop Entry]
Type=Application
Name=Kixenia
GenericName=Xbox 360 Emulator
Comment=Xbox 360 Research Emulator
Exec=$1
Icon=kixenia
Terminal=false
Categories=Game;Emulator;
MimeType=application/x-xbox360-executable;application/x-xbox360-iso;
StartupNotify=true
StartupWMClass=xenia_edge
EOF
}

# ---------------------------------------------------------------- AppImage
app=$trab/AppDir
mkdir -p "$app/usr/bin" "$app/usr/lib"
for t in 16 32 48 64 128 256 512 1024; do
  mkdir -p "$app/usr/share/icons/hicolor/${t}x${t}/apps"
  cp "assets/icon/$t.png" "$app/usr/share/icons/hicolor/${t}x${t}/apps/kixenia.png"
done
cp "$trab/bin/libSDL3.so.0" "$app/usr/lib/"
desktop "xenia_edge %f" > "$trab/kixenia.desktop"
cp assets/icon/256.png "$trab/kixenia.png"

(
  cd "$trab"
  export PATH="$ld_dir:$PATH"
  export OUTPUT="Kixenia-$versao-x86_64.AppImage"
  export NO_STRIP=1
  "$ld_dir/linuxdeploy" --appdir "$app" \
    --executable "$trab/bin/xenia_edge" \
    --library "$app/usr/lib/libSDL3.so.0" \
    --desktop-file "$trab/kixenia.desktop" \
    --icon-file "$trab/kixenia.png" \
    --output appimage
  mv "$OUTPUT" "$saida/"
)
chmod +x "$saida/Kixenia-$versao-x86_64.AppImage"

# --------------------------------------------------------------------- .deb
deb=$trab/deb
opt=$deb/opt/kixenia
mkdir -p "$opt/assets" "$deb/usr/bin" "$deb/usr/share/applications" \
  "$deb/usr/share/doc/kixenia" "$deb/DEBIAN"
cp "$trab/bin/xenia_edge" "$trab/bin/libSDL3.so.0" "$opt/"
cp -r assets/font "$opt/assets/"
ln -s /opt/kixenia/xenia_edge "$deb/usr/bin/kixenia"
desktop "kixenia %f" > "$deb/usr/share/applications/kixenia.desktop"
for t in 16 32 48 64 128 256 512 1024; do
  mkdir -p "$deb/usr/share/icons/hicolor/${t}x${t}/apps"
  cp "assets/icon/$t.png" "$deb/usr/share/icons/hicolor/${t}x${t}/apps/kixenia.png"
done
cp LICENSE "$deb/usr/share/doc/kixenia/copyright"

# Dependências a partir das bibliotecas que o binário realmente usa.
mkdir -p "$trab/shlib/debian"
printf 'Source: kixenia\n\nPackage: kixenia\nArchitecture: amd64\n' \
  > "$trab/shlib/debian/control"
deps=$(cd "$trab/shlib" && dpkg-shlibdeps -O \
  -l"$opt" "$opt/xenia_edge" 2>/dev/null | sed -n 's/^shlibs:Depends=//p')

tamanho=$(du -sk --exclude=DEBIAN "$deb" | cut -f1)
cat > "$deb/DEBIAN/control" <<EOF
Package: kixenia
Version: $versao
Architecture: amd64
Maintainer: $mantenedor
Installed-Size: $tamanho
Depends: $deps
Section: games
Priority: optional
Homepage: https://github.com/davicarlos/kixenia
Description: Xbox 360 research emulator
 Kixenia, emulador de Xbox 360 baseado no Xenia Edge.
EOF

fakeroot dpkg-deb --build -Zxz "$deb" "$saida/kixenia_${versao}_amd64.deb" >/dev/null

(cd "$saida" && sha256sum "Kixenia-$versao-x86_64.AppImage" \
  "kixenia_${versao}_amd64.deb" > "SHA256SUMS-$versao")
rm -rf "$trab"
ls -la "$saida"
