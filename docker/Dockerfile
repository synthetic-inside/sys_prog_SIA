FROM ubuntu:22.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    make \
    gcc \
    libc6-dev \
    gcc-arm-none-eabi \
    binutils-arm-none-eabi \
    libnewlib-arm-none-eabi \
    libstdc++-arm-none-eabi-newlib \
    srecord \
    python3 \
    git \
    ca-certificates \
    lcov \
    sigrok-cli \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /workspace
