# syntax=docker/dockerfile:1

FROM ubuntu:24.04 AS zephyr-builder

ARG ZEPHYR_SDK_VERSION=1.0.1
ARG ZEPHYR_REF=main

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    git \
    cmake \
    ninja-build \
    gperf \
    ccache \
    dfu-util \
    device-tree-compiler \
    wget \
    curl \
    xz-utils \
    python3 \
    python3-venv \
    python3-pip \
    file \
    make \
    gcc \
    ca-certificates \
    && rm -rf /var/lib/apt/lists/*

RUN python3 -m venv /opt/zephyr/.venv
ENV PATH="/opt/zephyr/.venv/bin:${PATH}"

RUN pip install --no-cache-dir --upgrade pip \
    && pip install --no-cache-dir west pyserial esptool pyelftools

RUN wget -q "https://github.com/zephyrproject-rtos/sdk-ng/releases/download/v${ZEPHYR_SDK_VERSION}/zephyr-sdk-${ZEPHYR_SDK_VERSION}_linux-x86_64_minimal.tar.xz" -O /tmp/zephyr-sdk.tar.xz \
    && mkdir -p /opt \
    && tar -xf /tmp/zephyr-sdk.tar.xz -C /opt \
    && rm -f /tmp/zephyr-sdk.tar.xz \
    && cd "/opt/zephyr-sdk-${ZEPHYR_SDK_VERSION}" \
    && ./setup.sh -t xtensa-espressif_esp32s3_zephyr-elf -h -c

RUN git clone --depth=1 --branch "${ZEPHYR_REF}" https://github.com/zephyrproject-rtos/zephyr /opt/zephyrproject/zephyr \
    && west init -l /opt/zephyrproject/zephyr \
    && cd /opt/zephyrproject \
    && west update --narrow -o=--depth=1 hal_espressif hal_xtensa picolibc mbedtls cmsis cmsis_6

RUN cd /opt/zephyrproject \
    && pip install --no-cache-dir -r /opt/zephyrproject/zephyr/scripts/requirements-base.txt \
    && west blobs fetch hal_espressif \
    && west zephyr-export

ENV ZEPHYR_BASE=/opt/zephyrproject/zephyr \
    ZEPHYR_SDK_INSTALL_DIR=/opt/zephyr-sdk-${ZEPHYR_SDK_VERSION} \
    ZEPHYR_TOOLCHAIN_VARIANT=zephyr \
    CCACHE_DIR=/root/.cache/ccache

WORKDIR /workspace
CMD ["bash"]

FROM python:3.12-slim AS log-collector

ENV PYTHONUNBUFFERED=1

RUN pip install --no-cache-dir pyserial

WORKDIR /workspace
ENTRYPOINT ["python", "firmware/encoder/sourcepy/collect_logs.py"]

FROM python:3.12-slim AS arduino-builder

ENV DEBIAN_FRONTEND=noninteractive \
    PLATFORMIO_CORE_DIR=/opt/platformio \
    PYTHONUNBUFFERED=1

RUN apt-get update && apt-get install -y --no-install-recommends \
    git \
    curl \
    g++ \
    make \
    ca-certificates \
    && rm -rf /var/lib/apt/lists/*

RUN pip install --no-cache-dir --upgrade pip \
    && pip install --no-cache-dir platformio pyserial esptool

COPY firmware/ESP-Channel/platformio.ini /tmp/pio-warmup/platformio.ini
RUN pio pkg install -d /tmp/pio-warmup \
    && rm -rf /tmp/pio-warmup

WORKDIR /workspace/firmware/ESP-Channel
CMD ["bash"]
