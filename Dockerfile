# Build environment for DriftDenialNX.
# Base: devkitPro's official image (Debian-based, ships devkitA64 + dkp-pacman).
FROM devkitpro/devkita64:latest

# Atmosphere ref to build against. Pinned to a release tag: the module checks at startup that the
# running firmware is not newer than the one libstratosphere knows (major.minor), and aborts if it is.
# So when Atmosphere adds support for a newer firmware (e.g. 1.12.3 = firmware 23.6.0), bump this and
# rebuild the image with --no-cache, e.g.
#   docker build --no-cache --build-arg AMS_REF=1.12.3 -t driftdenialnx-build .
ARG AMS_REF=1.12.3
# libnx ref to install over devkitPro's packaged copy (see below).
ARG LIBNX_REF=master

ENV DEVKITPRO=/opt/devkitpro \
    DEVKITARM=/opt/devkitpro/devkitARM \
    DEVKITPPC=/opt/devkitpro/devkitPPC \
    PATH=/opt/devkitpro/tools/bin:/opt/devkitpro/devkitA64/bin:$PATH

# Host tools Atmosphere's build scripts need.
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
        git ca-certificates make python3 python3-pip python3-lz4 zip unzip xz-utils \
 && rm -rf /var/lib/apt/lists/*

# Switch dev group: libnx, devkitA64, switch-tools, ... (a no-op if already present).
RUN dkp-pacman -Syu --noconfirm switch-dev \
 && dkp-pacman -Scc --noconfirm

# Atmosphere master tracks libnx master and uses APIs (e.g. FsStorageForBatchRead) that
# devkitPro's packaged libnx may not have yet, so install libnx from source over it.
# If you pin AMS_REF to a release, set LIBNX_REF to a matching libnx tag/commit.
RUN git clone https://github.com/switchbrew/libnx.git /tmp/libnx \
 && cd /tmp/libnx \
 && git checkout "${LIBNX_REF}" \
 && make -j"$(nproc)" install \
 && rm -rf /tmp/libnx

# Atmosphere sources + prebuilt libraries (libstratosphere etc.), so each project
# build only compiles our own few files.
RUN git clone https://github.com/Atmosphere-NX/Atmosphere.git /opt/atmosphere \
 && cd /opt/atmosphere \
 && git checkout "${AMS_REF}" \
 && make -C libraries/libstratosphere -j"$(nproc)" \
 && chmod -R a+rwX /opt/atmosphere

# The container runs as your uid, not the owner of /opt/atmosphere: let git trust it
# (silences "dubious ownership" in interactive shells; the build script also sets it).
RUN git config --system --add safe.directory /opt/atmosphere

COPY docker/build.sh /usr/local/bin/build-driftdenialnx
RUN chmod +x /usr/local/bin/build-driftdenialnx

# Project is bind-mounted here; output lands in /work/dist.
WORKDIR /work
ENV AMS_DIR=/opt/atmosphere HOME=/tmp
CMD ["build-driftdenialnx"]
