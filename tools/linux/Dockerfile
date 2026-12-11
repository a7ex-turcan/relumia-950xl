FROM debian:trixie

RUN dpkg --add-architecture arm64 && \
    apt-get update && \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        build-essential \
        gcc-aarch64-linux-gnu \
        binutils-aarch64-linux-gnu \
        bc \
        bison \
        flex \
        libssl-dev \
        libelf-dev \
        kmod \
        cpio \
        zstd \
        xz-utils \
        gzip \
        bsdextrautils \
        file \
        rsync \
        python3 \
        device-tree-compiler \
        mtools \
        acpica-tools \
        ca-certificates \
        curl \
        busybox-static:arm64 \
        systemd-boot-efi:arm64 && \
    rm -rf /var/lib/apt/lists/*

WORKDIR /work
