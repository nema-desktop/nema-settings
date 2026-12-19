# Maintainer: Helwan Linux
pkgname=nema-settings
pkgver=0.2.0
pkgrel=1
pkgdesc="Settings for the Nema desktop: standalone, no dependency on any other desktop environment"
arch=('x86_64' 'aarch64')
license=('GPL3')
depends=('gtk3' 'glib2' 'libx11' 'pango' 'gdk-pixbuf2' 'xorg-xrdb')
optdepends=('xorg-xinput: mouse and touchpad options'
            'brightnessctl: screen brightness'
            'wireplumber: volume (wpctl)'
            'redshift: night light'
            'feh: live wallpaper change without restarting the window manager'
            'networkmanager: Wi-Fi switch'
            'bluez-utils: Bluetooth switch'
            'icewm: window and workspace options'
            'nema-panel: panel options')
makedepends=('pkgconf')
source=()

build() { cd "$startdir" && make; }
check() { cd "$startdir" && make check; }
package() { cd "$startdir" && make DESTDIR="$pkgdir" PREFIX=/usr install; }
