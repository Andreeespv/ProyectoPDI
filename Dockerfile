# Imagen base Ubuntu 24.04 LTS (incluye Qt 6.4+ y OpenCV 4.6+ en repositorios oficiales)
FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

# Instalar herramientas de compilación, Qt 6 (Base, Widgets, SQL + SQLite), OpenCV y herramientas de depuración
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
    # OpenCV completo C++
    libopencv-dev \
    # SQLite CLI para inspección opcional
    sqlite3 \
    libsqlite3-dev \
    && ln -sf /usr/bin/qmake6 /usr/bin/qmake \
    && locale-gen en_US.UTF-8 \
    && rm -rf /var/lib/apt/lists/*

ENV LANG=en_US.UTF-8
ENV LANGUAGE=en_US:en
ENV LC_ALL=en_US.UTF-8

# Directorio de trabajo donde se montará el proyecto
WORKDIR /workspace

# Mantener el contenedor disponible si se levanta con docker compose
CMD ["sleep", "infinity"]
