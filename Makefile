# Compiler settings
CC = gcc
CFLAGS = -Wall -O2
LIBS = -lusb-1.0

# Target names and paths
TARGET = x220-brightness
SRC = x220-brightness-libusb.c
SERVICE = x220-brightness.service

# Installation paths
BIN_DIR = /usr/local/bin
SERVICE_DIR = /etc/systemd/system

# Default target
all: $(TARGET)

# Build the binary
$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -o $(TARGET) $(SRC) $(LIBS)

# Install binary and service, then start the daemon
install: $(TARGET)
	@echo "Installing binary to $(BIN_DIR)..."
	install -m 755 $(TARGET) $(BIN_DIR)/$(TARGET)

	@echo "Installing service to $(SERVICE_DIR)..."
	install -m 644 $(SERVICE) $(SERVICE_DIR)/$(SERVICE)

	@echo "Reloading systemd and enabling service..."
	systemctl daemon-reload
	systemctl enable $(SERVICE)
	systemctl restart $(SERVICE)

	@echo "Installation complete. Daemon is running."

# Stop service and remove files
uninstall:
	@echo "Stopping and disabling service..."
	-systemctl stop $(SERVICE)
	-systemctl disable $(SERVICE)

	@echo "Removing files..."
	rm -f $(BIN_DIR)/$(TARGET)
	rm -f $(SERVICE_DIR)/$(SERVICE)

	@echo "Reloading systemd..."
	systemctl daemon-reload
	@echo "Uninstall complete."

# Clean build artifacts
clean:
	rm -f $(TARGET)

.PHONY: all install uninstall clean
