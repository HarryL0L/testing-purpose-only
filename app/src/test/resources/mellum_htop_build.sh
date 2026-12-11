#!/data/data/com.termux/files/usr/bin/bash
# Termux package build script for htop

TERMUX_PKG_HOMEPAGE="https://htop.dev"
TERMUX_PKG_DESCRIPTION="Interactive process viewer"
TERMUX_PKG_LICENSE="GPL-2.0"
TERMUX_PKG_MAINTAINER="@termux"
TERMUX_PKG_VERSION="3.5.3"
TERMUX_PKG_SRCURL="https://github.com/htop-dev/htop/archive/refs/tags/v${TERMUX_PKG_VERSION}.tar.gz"
TERMUX_PKG_SHA256="TODO"
TERMUX_PKG_DEPENDS="ncurses"

termux_step_pre_configure() {
    ./configure --prefix=$PREFIX
}

termux_step_make() {
    make
}

termux_step_make_install() {
    make install DESTDIR=$PKG_PREFIX
}

