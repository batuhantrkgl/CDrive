FROM alpine:3.20 AS builder
RUN apk add --no-cache gcc musl-dev make pkgconf curl-dev json-c-dev
WORKDIR /src
COPY . .
RUN make clean && make CFLAGS="-Wall -Wextra -Werror -std=c99 -O2"

FROM alpine:3.20
RUN apk add --no-cache libcurl json-c ca-certificates
COPY --from=builder /src/out/dist/cdrive /usr/local/bin/cdrive
ENTRYPOINT ["cdrive"]
