# Build environment for DriftDenialNX.
# Base: devkitPro's official image (Debian-based, ships devkitA64 + dkp-pacman).
FROM devkitpro/devkita64:latest

# Atmosphere ref to build against, pinned to a release tag for reproducible builds. Stock libstratosphere
# aborts at startup when the firmware's major.minor is newer than the one it was built for; the build
# patches that check to major-only (tools/patch_atmosphere.sh), so a build keeps working across minor
# firmware / Atmosphere updates. Still bump this now and then, e.g.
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
# (A release tag leaves git in "detached HEAD", and Atmosphere's makefiles then print "fatal: ref HEAD is not
# a symbolic ref" on every build: the extra `checkout -B` puts the checkout on a local branch instead.)
# tools/patch_atmosphere.sh relaxes the startup firmware check (minor versions) before libstratosphere is built.
COPY tools/patch_atmosphere.sh /usr/local/bin/patch-atmosphere
RUN chmod +x /usr/local/bin/patch-atmosphere \
 && git clone https://github.com/Atmosphere-NX/Atmosphere.git /opt/atmosphere \
 && cd /opt/atmosphere \
 && git checkout "${AMS_REF}" \
 && git checkout -B driftdenialnx-build \
 && patch-atmosphere /opt/atmosphere \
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
