# Contexto de construccion: mk1/ (el protocolo se comparte con la app).
FROM alpine:3.22 AS build
RUN apk add --no-cache build-base cmake pkgconf boost-dev openssl-dev sqlite-dev
COPY protocol /src/protocol
COPY server /src/server
RUN cmake -S /src/server -B /build -DCMAKE_BUILD_TYPE=Release \
 && cmake --build /build -j2 \
 && ctest --test-dir /build --output-on-failure \
 && strip /build/crusader_server

FROM alpine:3.22
RUN apk add --no-cache libstdc++ libssl3 libcrypto3 sqlite-libs \
 && adduser -D -H -u 10001 crusader \
 && install -d -o crusader -g crusader -m 700 /data
COPY --from=build /build/crusader_server /usr/local/bin/crusader_server
USER crusader
ENV CRUSADER_DATA_DIR=/data
VOLUME /data
EXPOSE 8443
HEALTHCHECK --interval=60s --timeout=5s --start-period=5s CMD nc -z 127.0.0.1 8443
ENTRYPOINT ["crusader_server"]
CMD ["serve"]
