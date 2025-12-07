# Makefile for Remote File System

CC = gcc
CFLAGS = -Wall -Wextra -pthread -g
LDFLAGS = -pthread

# Target files
SERVER = rfserver
CLIENT = rfs

# Source files
SERVER_SRC = rfserver.c utils.c
CLIENT_SRC = rfs.c utils.c

# Object files
SERVER_OBJ = $(SERVER_SRC:.c=.o)
CLIENT_OBJ = $(CLIENT_SRC:.c=.o)

# Default target
all: $(SERVER) $(CLIENT)

# Server
$(SERVER): $(SERVER_OBJ)
	$(CC) $(LDFLAGS) -o $@ $^
	@echo "Server built successfully!"

# Client
$(CLIENT): $(CLIENT_OBJ)
	$(CC) $(LDFLAGS) -o $@ $^
	@echo "Client built successfully!"

# Compile rules
%.o: %.c protocol.h
	$(CC) $(CFLAGS) -c $< -o $@

# Clean
clean:
	rm -f $(SERVER) $(CLIENT) *.o
	@echo "Cleaned build files"

# Clean including storage directory
cleanall: clean
	rm -rf storage/
	@echo "Cleaned storage directory"

# Create test directory structure
setup:
	mkdir -p storage/.versions
	mkdir -p test_data
	@echo "Setup complete"

# Test
test: all setup
	@echo "Starting server in background..."
	./$(SERVER) &
	@sleep 1
	@echo "\nCreating test file..."
	echo "Hello, World!" > test_data/test.txt
	@echo "\nUploading file..."
	./$(CLIENT) WRITE test_data/test.txt remote/test.txt
	@echo "\nDownloading file..."
	./$(CLIENT) GET remote/test.txt test_data/downloaded.txt
	@echo "\nListing versions..."
	./$(CLIENT) LS remote/test.txt
	@echo "\nTest complete!"
	@echo "Remember to stop the server with: killall $(SERVER)"

# Help
help:
	@echo "Available targets:"
	@echo "  make          - Build both server and client"
	@echo "  make server   - Build server only"
	@echo "  make client   - Build client only"
	@echo "  make clean    - Remove build files"
	@echo "  make cleanall - Remove build files and storage"
	@echo "  make setup    - Create necessary directories"
	@echo "  make test     - Run basic tests"
	@echo "  make help     - Show this help"

.PHONY: all clean cleanall setup test help