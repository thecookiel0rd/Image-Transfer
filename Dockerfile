FROM debian:bookworm-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates cmake g++ make \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY CMakeLists.txt ./
COPY common/ common/
COPY server/ server/
RUN cmake -S . -B /build -DBUILD_CLIENT=OFF -DCMAKE_BUILD_TYPE=Release \
    && cmake --build /build --target server --parallel

FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends libstdc++6 \
    && rm -rf /var/lib/apt/lists/* && mkdir /data
COPY --from=build /build/server /usr/local/bin/server
ENV PORT=3307
WORKDIR /data
VOLUME ["/data"]
EXPOSE 3307/tcp
ENTRYPOINT ["/usr/local/bin/server"]
