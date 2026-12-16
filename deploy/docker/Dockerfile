FROM node:24.14.1-trixie-slim AS frontend
WORKDIR /src
COPY frontend/package.json frontend/package-lock.json ./
RUN npm ci
COPY frontend/tsconfig.json frontend/vite.config.ts frontend/index.html ./
COPY frontend/src/ ./src/
COPY frontend/public/ ./public/
RUN npm run build

FROM gcc:14.3.0-trixie AS backend
RUN apt-get update && apt-get install -y --no-install-recommends \
    cmake git pkg-config libsodium-dev libcurl4-openssl-dev libjsoncpp-dev libpq-dev libssl-dev ninja-build uuid-dev zlib1g-dev \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY CMakeLists.txt CMakePresets.json ./
COPY db/migrations/ ./db/migrations/
COPY backend/src/ ./backend/src/
RUN cmake --preset release && cmake --build --preset release --parallel 2

FROM debian:trixie-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates curl libsodium23 libjsoncpp26 libpq5 libssl3t64 libstdc++6 libuuid1 zlib1g \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY --from=backend /src/build/release/reject_api /usr/local/bin/reject_api
COPY --from=backend /src/build/release/follow_agent /usr/local/bin/follow_agent
COPY --from=frontend /src/dist ./public
RUN install -d -o 65534 -g 65534 /app/uploads
USER 65534:65534
EXPOSE 8080
ENTRYPOINT ["reject_api"]
