# Makefile for MAC Address Changer - build artifacts go into directory "spoof/"

# Compiler settings
CXX = g++
CXXFLAGS = -std=c++11 -Wall -Wextra -O2
LDFLAGS = 

# Build directory (where objects and the final binary live)
BUILD_DIR = spoof

# Target executable name (binary will be $(BUILD_DIR)/$(TARGET))
TARGET = spoof
TARGET_BIN = $(BUILD_DIR)/$(TARGET)

# Source files (in repo root)
SOURCES = spoof.cpp

# Object files (placed in BUILD_DIR)
OBJECTS = $(patsubst %.cpp,$(BUILD_DIR)/%.o,$(SOURCES))

# Installation directory
PREFIX = /usr/local
BINDIR = $(PREFIX)/bin
SERVICE_DIR = /etc/systemd/system

# Colors for output
GREEN = \033[0;32m
YELLOW = \033[0;33m
RED = \033[0;31m
NC = \033[0m # No Color

# Default target
.PHONY: all
all: $(TARGET_BIN)
	@echo "$(GREEN)Build complete!$(NC)"
	@echo "$(YELLOW)Run with: sudo ./$(TARGET_BIN)$(NC)"
	@echo ""
	@echo "$(GREEN)Quick start:$(NC)"
	@echo "  sudo ./$(TARGET_BIN)              # Interactive mode"
	@echo "  sudo ./$(TARGET_BIN) -h           # Show all options"
	@echo "  sudo ./$(TARGET_BIN) -a wlp5s0    # Auto-spoof mode"

# Ensure build directory exists
$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

# Build the executable (link)
$(TARGET_BIN): $(OBJECTS) | $(BUILD_DIR)
	@echo "$(GREEN)Linking $(TARGET_BIN)...$(NC)"
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

# Compile source files to object files, placing objects into BUILD_DIR
# Pattern: spoof/filename.o depends on filename.cpp
$(BUILD_DIR)/%.o: %.cpp | $(BUILD_DIR)
	@echo "$(GREEN)Compiling $< -> $@...$(NC)"
	$(CXX) $(CXXFLAGS) -c $< -o $@

# Install the program
.PHONY: install
install: $(TARGET_BIN)
	@echo "$(GREEN)Installing $(TARGET) to $(BINDIR)...$(NC)"
	@install -d $(BINDIR)
	@install -m 755 $(TARGET_BIN) $(BINDIR)/$(TARGET)
	@echo "$(GREEN)Installation complete!$(NC)"
	@echo "$(YELLOW)You can now run: sudo $(TARGET)$(NC)"
	@echo ""
	@echo "$(GREEN)Command-line options:$(NC)"
	@echo "  sudo $(TARGET) -h                    # Show help"
	@echo "  sudo $(TARGET) -a wlp5s0             # Auto-spoof any network"
	@echo "  sudo $(TARGET) -a wlp5s0 -s \"SSID\"   # Auto-spoof specific network"
	@echo "  sudo $(TARGET) -m wlp5s0             # Manual one-time change"
	@echo ""
	@echo "$(GREEN)To enable auto-start on boot:$(NC)"
	@echo "  1. Create/edit $(SERVICE_DIR)/macchanger.service"
	@echo "  2. sudo make install-service"

# Install systemd service
.PHONY: install-service
install-service:
	@echo "$(GREEN)Installing systemd service...$(NC)"
	@if [ ! -f macchanger.service ]; then \
		echo "$(RED)Error: macchanger.service file not found$(NC)"; \
		echo "$(YELLOW)Create one with:$(NC)"; \
		echo ""; \
		echo "[Unit]"; \
		echo "Description=MAC Address Auto-Spoofer"; \
		echo "After=network.target"; \
		echo ""; \
		echo "[Service]"; \
		echo "Type=simple"; \
		echo "User=root"; \
		echo "ExecStart=$(BINDIR)/$(TARGET) -a wlp5s0 -s \"YourSSID\""; \
		echo "Restart=always"; \
		echo "RestartSec=10"; \
		echo ""; \
		echo "[Install]"; \
		echo "WantedBy=multi-user.target"; \
		exit 1; \
	fi
	@install -m 644 macchanger.service $(SERVICE_DIR)/macchanger.service
	@systemctl daemon-reload
	@echo "$(GREEN)Service installed!$(NC)"
	@echo ""
	@echo "$(YELLOW)To enable and start the service:$(NC)"
	@echo "  sudo systemctl enable macchanger"
	@echo "  sudo systemctl start macchanger"
	@echo ""
	@echo "$(YELLOW)To check status:$(NC)"
	@echo "  sudo systemctl status macchanger"
	@echo ""
	@echo "$(YELLOW)To view logs:$(NC)"
	@echo "  sudo journalctl -u macchanger -f"

# Uninstall the program
.PHONY: uninstall
uninstall:
	@echo "$(YELLOW)Removing $(TARGET) from $(BINDIR)...$(NC)"
	@rm -f $(BINDIR)/$(TARGET)
	@if [ -f $(SERVICE_DIR)/macchanger.service ]; then \
		echo "$(YELLOW)Stopping and removing service...$(NC)"; \
		systemctl stop macchanger 2>/dev/null || true; \
		systemctl disable macchanger 2>/dev/null || true; \
		rm -f $(SERVICE_DIR)/macchanger.service; \
		systemctl daemon-reload; \
	fi
	@echo "$(GREEN)Uninstallation complete!$(NC)"

# Clean build artifacts (removes the whole build directory)
.PHONY: clean
clean:
	@echo "$(YELLOW)Cleaning build artifacts (removing $(BUILD_DIR)/)...$(NC)"
	@rm -rf $(BUILD_DIR)
	@echo "$(GREEN)Clean complete!$(NC)"

# Debug build with debugging symbols
.PHONY: debug
debug: CXXFLAGS += -g -DDEBUG
debug: clean $(TARGET_BIN)
	@echo "$(GREEN)Debug build complete!$(NC)"

# Run the program (requires sudo)
.PHONY: run
run: $(TARGET_BIN)
	@echo "$(YELLOW)Running $(TARGET_BIN) (requires root)...$(NC)"
	@sudo $(TARGET_BIN)

# Run in auto-spoof mode with example parameters
.PHONY: run-auto
run-auto: $(TARGET_BIN)
	@echo "$(YELLOW)Running auto-spoof mode (requires root)...$(NC)"
	@echo "$(YELLOW)Edit Makefile to customize interface and SSID$(NC)"
	@sudo $(TARGET_BIN) -a wlp5s0

# Display help information
.PHONY: help
help:
	@echo "$(GREEN)MAC Address Changer - Makefile Help$(NC)"
	@echo ""
	@echo "Available targets:"
	@echo "  $(YELLOW)make$(NC)                - Build the program (default)"
	@echo "  $(YELLOW)make clean$(NC)          - Remove build artifacts (removes $(BUILD_DIR)/)"
	@echo "  $(YELLOW)make install$(NC)        - Install to $(BINDIR) (requires sudo)"
	@echo "  $(YELLOW)make install-service$(NC) - Install systemd service (requires sudo)"
	@echo "  $(YELLOW)make uninstall$(NC)      - Remove program and service (requires sudo)"
	@echo "  $(YELLOW)make debug$(NC)          - Build with debugging symbols"
	@echo "  $(YELLOW)make run$(NC)            - Build and run interactive mode (requires sudo)"
	@echo "  $(YELLOW)make run-auto$(NC)       - Build and run auto-spoof mode (requires sudo)"
	@echo "  $(YELLOW)make help$(NC)           - Show this help message"
	@echo ""
	@echo "$(GREEN)Usage examples:$(NC)"
	@echo "  make                              # Build the program"
	@echo "  sudo make install                 # Install system-wide"
	@echo "  sudo $(TARGET) -h                      # Show command-line options"
	@echo "  sudo $(TARGET) -a wlp5s0               # Auto-spoof any network"
	@echo "  sudo $(TARGET) -a wlp5s0 -s \"Coffee\"   # Auto-spoof specific SSID"
	@echo "  make clean                        # Clean up build directory"
	@echo ""
	@echo "$(GREEN)Command-line arguments:$(NC)"
	@echo "  -i, --interactive              Interactive menu (default)"
	@echo "  -a, --auto <interface>         Auto-spoof mode"
	@echo "  -m, --manual <interface>       Manual one-time MAC change"
	@echo "  -s, --ssid <ssid>              Lock to specific SSID"
	@echo "  -t, --interval <seconds>       Check interval (default: 5)"
	@echo "  -n, --no-notifications         Disable desktop notifications"
	@echo "  -q, --quiet                    Quiet mode (minimal output)"
	@echo "  -h, --help                     Show help message"
	@echo ""
	@echo "$(GREEN)Notes:$(NC)"
	@echo "  - Build products are placed in ./$(BUILD_DIR)/"
	@echo "  - Binary location: ./$(TARGET_BIN)"
	@echo "  - Requires root/sudo to run"

# Prevent make from deleting intermediate files
.PRECIOUS: $(OBJECTS)
