# Imagen base Ubuntu 24.04 LTS (incluye Qt 6.4+, OpenCV 4.6+ y Python 3.12 en repositorios oficiales)
FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

# Instalar herramientas de compilación C++, Qt 6 (Widgets + SQLite), OpenCV (incl. cv::dnn) y Python 3
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    clang \
    clangd \
    cmake \
    ninja-build \
    gdb \
    gdbserver \
    git \
    pkg-config \
    rsync \
    openssh-client \
    locales \
    ca-certificates \
    # Python 3 para scripts de dataset, entrenamiento e inferencia ONNX Runtime
    python3 \
    python3-pip \
    python3-venv \
    python3-numpy \
    python3-pil \
    python3-opencv \
    # Qt 6 paquetes de desarrollo y plugins SQL/GUI
    qt6-base-dev \
    qt6-base-dev-tools \
    qt6-tools-dev \
    qt6-tools-dev-tools \
    qt6-l10n-tools \
    qmake6 \
    libqt6sql6-sqlite \
    libgl1-mesa-dev \
    libxkbcommon-x11-0 \
    libxcb-cursor0 \
    libxcb-icccm4 \
    libxcb-image0 \
    libxcb-keysyms1 \
    libxcb-randr0 \
    libxcb-render-util0 \
    libxcb-shape0 \
    libxcb-sync1 \
    libxcb-xfixes0 \
    libxcb-xinerama0 \
    libxcb-xkb1 \
    # OpenCV completo C++ (core, imgproc, calib3d, dnn)
    libopencv-dev \
    # SQLite CLI
    sqlite3 \
    libsqlite3-dev \
    && ln -sf /usr/bin/qmake6 /usr/bin/qmake \
    && locale-gen en_US.UTF-8 \
    && python3 -m pip install --no-cache-dir --break-system-packages onnxruntime \
    && rm -rf /var/lib/apt/lists/*

ENV LANG=en_US.UTF-8
ENV LANGUAGE=en_US:en
ENV LC_ALL=en_US.UTF-8

WORKDIR /workspace

CMD ["sleep", "infinity"]
