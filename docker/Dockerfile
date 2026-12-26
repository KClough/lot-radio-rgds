FROM ubuntu:24.04
RUN apt-get update && apt-get install -y --no-install-recommends build-essential git libssl-dev cmake ninja-build pkg-config python3 openssl curl ca-certificates xz-utils bzip2 file patch \
  libfreetype-dev zlib1g-dev libgles-dev libegl-dev libgbm-dev libgl1-mesa-dri libegl-mesa0 ffmpeg && rm -rf /var/lib/apt/lists/*
