ARG DEBIAN_VERSION=12
FROM debian:${DEBIAN_VERSION}-slim AS runtime

# No Qt, Boost or OpenSSL development packages here: missing bundles must fail.
RUN . /etc/os-release \
    && if [ "$VERSION_ID" = 12 ]; then ALSA=libasound2; else ALSA=libasound2t64; fi \
    && apt-get -o Acquire::Retries=3 update \
    && apt-get -o Acquire::Retries=3 install -y --no-install-recommends \
        ca-certificates python3 xvfb xauth fonts-dejavu-core \
        libgl1 libegl1 libopengl0 libxkbcommon0 libxkbcommon-x11-0 \
        libxcb1 libxcb-cursor0 libxcb-icccm4 libxcb-image0 libxcb-keysyms1 \
        libxcb-randr0 libxcb-render-util0 libxcb-shape0 libxcb-sync1 \
        libxcb-xfixes0 libxcb-xkb1 libx11-xcb1 libdbus-1-3 \
        libfontconfig1 libharfbuzz0b libgpg-error0 libgmp10 libcom-err2 libuuid1 "$ALSA" \
    && rm -rf /var/lib/apt/lists/*

FROM runtime AS builder

RUN apt-get -o Acquire::Retries=3 update \
    && apt-get -o Acquire::Retries=3 install -y --no-install-recommends \
        build-essential autoconf automake libtool autotools-dev pkg-config \
        cmake ninja-build gperf bison flex python3-setuptools python3-venv perl git curl \
        file patchelf zip unzip xutils-dev bsdextrautils libattr1-dev \
        libcap-dev libseccomp-dev libssl-dev zlib1g-dev \
        libgl1-mesa-dev libegl1-mesa-dev libopengl-dev \
        libx11-dev libx11-xcb-dev libxcb1-dev libxkbcommon-dev libxkbcommon-x11-dev \
        libxcb-cursor-dev libxcb-icccm4-dev libxcb-util-dev libxcb-image0-dev \
        libxcb-keysyms1-dev libxcb-randr0-dev libxcb-render-util0-dev \
        libxcb-shm0-dev libxcb-sync-dev libxcb-xfixes0-dev libxcb-shape0-dev libxcb-xkb-dev \
        libprotobuf-dev protobuf-compiler libqrencode-dev libnss3 libgbm-dev libxkbfile-dev \
        libglib2.0-dev libudev-dev libxcb-dri3-0 libxcomposite-dev libxdamage-dev libxtst-dev libcups2-dev \
        libxfixes-dev libxrandr-dev libxrender-dev libfontconfig-dev libdbus-1-dev libzstd-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /workspace
