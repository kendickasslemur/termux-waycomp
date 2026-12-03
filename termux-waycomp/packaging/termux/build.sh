TERMUX_PKG_HOMEPAGE=https://github.com/termux-waycomp/termux-waycomp
TERMUX_PKG_DESCRIPTION="Universal hardware-accelerated Wayland host and proot compositor bridge for Termux"
TERMUX_PKG_LICENSE="MIT"
TERMUX_PKG_MAINTAINER="@termux-waycomp"
TERMUX_PKG_VERSION=0.1.0
TERMUX_PKG_SRCURL=https://github.com/termux-waycomp/termux-waycomp/archive/v${TERMUX_PKG_VERSION}.tar.gz
TERMUX_PKG_DEPENDS="wayland, libxkbcommon, vulkan-loader-android, mesa-vulkan-icd-freedreno"
TERMUX_PKG_BUILD_DEPENDS="wayland-protocols, wayland"
TERMUX_PKG_EXTRA_CONFIGURE_ARGS="-DCMAKE_BUILD_TYPE=Release"
