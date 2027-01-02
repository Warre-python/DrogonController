# syntax=docker/dockerfile:1

# ==========================================
# Stage 1: Build Drogon + C++ Controller
# ==========================================
FROM ubuntu:24.04 AS builder

ENV DEBIAN_FRONTEND=noninteractive
WORKDIR /src

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential cmake ninja-build git \
    libjsoncpp-dev uuid-dev zlib1g-dev libssl-dev \
    libcurl4-openssl-dev libsqlite3-dev libyaml-cpp-dev \
    ca-certificates \
    && rm -rf /var/lib/apt/lists/*

# Build and install Drogon
RUN git clone --depth 1 --recurse-submodules --shallow-submodules \
    https://github.com/drogonframework/drogon.git /tmp/drogon \
    && cmake -S /tmp/drogon -B /tmp/drogon/build -G Ninja \
       -DCMAKE_BUILD_TYPE=Release \
       -DBUILD_CTL=ON \
       -DBUILD_EXAMPLES=OFF \
    && cmake --build /tmp/drogon/build -j2 \
    && cmake --install /tmp/drogon/build \
    && rm -rf /tmp/drogon

# Install ccache in its own layer so the cached Drogon build is preserved
RUN apt-get update && apt-get install -y --no-install-recommends ccache \
    && rm -rf /var/lib/apt/lists/*

# Copy project source and compile with BuildKit ccache mount
COPY . /src
RUN --mount=type=cache,target=/root/.ccache \
    cmake -S /src -B /build -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER_LAUNCHER=ccache \
    -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
    && cmake --build /build -j2


# ==========================================
# Stage 2: Runtime Container (Panel + Java)
# ==========================================
FROM ubuntu:24.04 AS runtime

ENV DEBIAN_FRONTEND=noninteractive
WORKDIR /app

RUN apt-get update && apt-get install -y --no-install-recommends \
    libjsoncpp25 libcurl4t64 libssl3t64 libsqlite3-0 libyaml-cpp0.8 \
    ca-certificates curl gnupg \
    && rm -rf /var/lib/apt/lists/*

# Install Adoptium Temurin JDKs (8, 17, 21, 25) for Minecraft servers
RUN install -d -m 0755 /etc/apt/keyrings \
    && curl -fsSL https://packages.adoptium.net/artifactory/api/gpg/key/public \
       | gpg --dearmor -o /etc/apt/keyrings/adoptium.gpg \
    && echo "deb [signed-by=/etc/apt/keyrings/adoptium.gpg] https://packages.adoptium.net/artifactory/deb noble main" \
       > /etc/apt/sources.list.d/adoptium.list \
    && apt-get update && apt-get install -y --no-install-recommends \
       temurin-8-jdk temurin-17-jdk temurin-21-jdk temurin-25-jdk \
    && rm -rf /var/lib/apt/lists/*

# Copy Drogon shared libraries and your compiled app binary
COPY --from=builder /usr/local/lib/ /usr/local/lib/
COPY --from=builder /usr/local/include/ /usr/local/include/
COPY --from=builder /build/DrogonController /app/DrogonController
COPY --from=builder /build/config.json /app/config.json
COPY --from=builder /build/static/ /app/static/
RUN mkdir -p /data && sed -i 's|"filename": "shop.db"|"filename": "/data/shop.db"|' /app/config.json
RUN ldconfig

ENV DATA_DIR=/data
VOLUME ["/data"]
EXPOSE 8080 25565

CMD ["/app/DrogonController"]