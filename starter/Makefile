CC := gcc
CFLAGS := -std=c17 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wpedantic -O2

.PHONY: all build clean

all: build

build: network udp_server udp_client

network: network.c
	$(CC) $(CFLAGS) network.c -o network

udp_server: udp_server.c protocol.c socket.c protocol.h socket.h
	$(CC) $(CFLAGS) udp_server.c protocol.c socket.c -o udp_server

udp_client: udp_client.c protocol.c socket.c protocol.h socket.h
	$(CC) $(CFLAGS) udp_client.c protocol.c socket.c -o udp_client

clean:
	rm -f network udp_server udp_client