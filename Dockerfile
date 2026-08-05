# syntax=docker/dockerfile:1

FROM ubuntu:24.04 AS builder

ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
       ca-certificates \
       cmake \
       g++ \
       git \
       ninja-build \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY . .

RUN cmake --preset release \
        -DBUILD_TESTING=OFF \
        -DCELLSIM_ENABLE_GTEST=OFF \
        -DCELLSIM_ENABLE_GUI=OFF \
    && cmake --build --preset release -j

FROM ubuntu:24.04 AS runtime

ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update \
    && apt-get install -y --no-install-recommends libstdc++6 \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY --from=builder /src/build/release/cell-sim /usr/local/bin/cell-sim
COPY configs /app/configs
RUN mkdir -p /app/results && chown -R 65532:65532 /app/results

USER 65532:65532
ENTRYPOINT ["cell-sim"]
CMD ["--help"]
