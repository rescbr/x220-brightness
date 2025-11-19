/*
 * x220-brightness-libusb.c
 * * Features:
 * - Help menu (no args)
 * - Read current brightness (-r, --read)
 * - Increment/Decrement (inc, dec)
 * - Set by percentage (0-100)
 * - Daemon mode: Watch system backlight changes and sync hardware (-d)
 * - Hardcoded to monitor: /sys/class/backlight/intel_backlight/
 * * Compile: gcc x220-brightness-libusb.c -o x220-brightness -lusb-1.0
 */

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <errno.h>
#include <signal.h>
#include <ctype.h>
#include <libusb-1.0/libusb.h>

// Device Constants
#define VENDOR_ID       0x10C4
#define PRODUCT_ID      0x83CE
#define INTERFACE_NUM   0
#define MULTIPLIER      16

// HID Report Constants
#define REPORT_ID_READ  0x04
#define REPORT_ID_WRITE 0x06

#define HID_GET_REPORT  0x01
#define HID_SET_REPORT  0x09
#define HID_REPORT_TYPE_OUTPUT  0x02
#define HID_REPORT_TYPE_FEATURE 0x03

// Hardcoded paths for Intel GPU backlight
const char *BACKLIGHT_PATH = "/sys/class/backlight/intel_backlight/actual_brightness";
const char *MAX_BRIGHTNESS_PATH = "/sys/class/backlight/intel_backlight/max_brightness";

// Global flag for daemon loop
volatile sig_atomic_t keep_running = 1;

void handle_sigterm(int signum) {
    keep_running = 0;
}

void cleanup(libusb_device_handle *handle, libusb_context *ctx) {
    if (handle) {
        libusb_release_interface(handle, INTERFACE_NUM);
        libusb_close(handle);
    }
    if (ctx) {
        libusb_exit(ctx);
    }
}

void print_help(const char *prog_name) {
    printf("\nUsage: sudo %s [OPTION]\n\n", prog_name);
    printf("Options:\n");
    printf("  -d, --daemon   Run in background, syncing system brightness to hardware.\n");
    printf("  -r, --read     Read current brightness level from device.\n");
    printf("  inc            Increase brightness by 1 level.\n");
    printf("  dec            Decrease brightness by 1 level.\n");
    printf("  0-100          Set brightness as a percentage (0%% to 100%%).\n");
    printf("\nExamples:\n");
    printf("  %s 50          Set brightness to 50%%.\n", prog_name);
    printf("  %s inc         Brighten screen.\n", prog_name);
    printf("\n");
}

// Helper to read integer from a system file
int read_sysfs_int(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    int val = 0;
    if (fscanf(f, "%d", &val) != 1) val = -1;
    fclose(f);
    return val;
}

// Core function to send brightness to USB
// Takes LOGICAL LEVEL (0-15) as parameter
// Performs scaling internally.
int set_usb_brightness_level(libusb_device_handle *handle, uint8_t level) {
    // Safety cap
    if (level > 15) level = 15;

    unsigned char buf[2];
    buf[0] = REPORT_ID_WRITE; // 0x06

    // Calculate hardware value (0, 16, 32 ... 240)
    buf[1] = level * MULTIPLIER;

    int res = libusb_control_transfer(handle,
        LIBUSB_REQUEST_TYPE_CLASS | LIBUSB_RECIPIENT_INTERFACE | LIBUSB_ENDPOINT_OUT,
        HID_SET_REPORT,
        (HID_REPORT_TYPE_OUTPUT << 8) | REPORT_ID_WRITE,
        INTERFACE_NUM,
        buf,
        2,
        1000);

    if (res < 0) {
        fprintf(stderr, "USB Write Error: %s\n", libusb_error_name(res));
        return -1;
    }
    return 0;
}

// Core function to read brightness from USB
// Returns the UNSCALED Level (0-15), or -1 on error
int get_usb_brightness_level(libusb_device_handle *handle) {
    unsigned char buf[2] = {0};

    int res = libusb_control_transfer(handle,
        LIBUSB_REQUEST_TYPE_CLASS | LIBUSB_RECIPIENT_INTERFACE | LIBUSB_ENDPOINT_IN,
        HID_GET_REPORT,
        (HID_REPORT_TYPE_FEATURE << 8) | REPORT_ID_READ,
        INTERFACE_NUM,
        buf,
        2,
        1000);

    if (res < 0) {
        fprintf(stderr, "USB Read Error: %s\n", libusb_error_name(res));
        return -1;
    }

    // Firmware returns the level (0-15) directly in buf[1]
    return buf[1];
}

// Logic to calculate LOGICAL LEVEL (0-15) from sysfs input
uint8_t calculate_brightness_level(int input, int max_input) {
    if (input <= 0) return 0;
    if (input >= max_input) return 15;

    // Map 0..max_input to 0..15 using rounding
    int step = (input * 15 + (max_input / 2)) / max_input;
    return (uint8_t)step;
}

void run_daemon() {
    printf("Starting brightness sync daemon...\n");
    printf("Monitoring: %s\n", BACKLIGHT_PATH);

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_sigterm;
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);

    libusb_context *ctx = NULL;
    libusb_device_handle *handle = NULL;
    libusb_init(&ctx);

    int fd = open(BACKLIGHT_PATH, O_RDONLY);
    if (fd < 0) {
        perror("Failed to open backlight file (Check if intel_backlight exists!)");
        return;
    }

    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = POLLPRI | POLLERR;

    int max_brightness = read_sysfs_int(MAX_BRIGHTNESS_PATH);
    if (max_brightness <= 0) {
        fprintf(stderr, "Warning: Could not read max_brightness. Defaulting to 100.\n");
        max_brightness = 100;
    }
    printf("Detected Max Brightness: %d\n", max_brightness);

    char read_buf[16];

    while (keep_running) {
        if (!handle) {
            handle = libusb_open_device_with_vid_pid(ctx, VENDOR_ID, PRODUCT_ID);
            if (handle) {
                if (libusb_kernel_driver_active(handle, INTERFACE_NUM)) {
                    libusb_detach_kernel_driver(handle, INTERFACE_NUM);
                }
                libusb_claim_interface(handle, INTERFACE_NUM);
                printf("USB Device Connected\n");

                // Force initial sync
                lseek(fd, 0, SEEK_SET);
                int len = read(fd, read_buf, sizeof(read_buf) - 1);
                if (len > 0) {
                    read_buf[len] = '\0';
                    int current = atoi(read_buf);

                    // Calculate 0-15
                    uint8_t level = calculate_brightness_level(current, max_brightness);
                    // Set 0-15 (internally scaled to 0-240)
                    set_usb_brightness_level(handle, level);
                }
            } else {
                sleep(2);
                continue;
            }
        }

        int ret = poll(&pfd, 1, 2000);

        if (ret > 0) {
            if (pfd.revents & (POLLPRI | POLLERR)) {
                lseek(fd, 0, SEEK_SET);
                int len = read(fd, read_buf, sizeof(read_buf) - 1);

                if (len > 0) {
                    read_buf[len] = '\0';
                    int current_acpi = atoi(read_buf);

                    // Calculate 0-15
                    uint8_t level = calculate_brightness_level(current_acpi, max_brightness);

                    if (set_usb_brightness_level(handle, level) < 0) {
                        libusb_close(handle);
                        handle = NULL;
                    }
                }
            }
        }
    }

    printf("Daemon stopping...\n");
    close(fd);
    cleanup(handle, ctx);
}

// Check if string is a number
int is_number(const char *str) {
    while (*str) {
        if (!isdigit(*str)) return 0;
        str++;
    }
    return 1;
}

int main(int argc, char *argv[])
{
    // 1. Handle Help (No args)
    if (argc < 2) {
        print_help(argv[0]);
        return 0;
    }

    // 2. Handle Daemon
    if (strcmp(argv[1], "-d") == 0 || strcmp(argv[1], "--daemon") == 0) {
        run_daemon();
        return 0;
    }

    // Setup LibUSB for standalone commands
    libusb_context *ctx = NULL;
    libusb_device_handle *handle = NULL;
    int res;

    res = libusb_init(&ctx);
    handle = libusb_open_device_with_vid_pid(ctx, VENDOR_ID, PRODUCT_ID);
    if (!handle) {
        fprintf(stderr, "Error: Unable to open device. (Did you run with sudo?)\n");
        libusb_exit(ctx);
        return 1;
    }

    if (libusb_kernel_driver_active(handle, INTERFACE_NUM))
        libusb_detach_kernel_driver(handle, INTERFACE_NUM);
    libusb_claim_interface(handle, INTERFACE_NUM);

    // 3. Handle Read
    if (strcmp(argv[1], "-r") == 0 || strcmp(argv[1], "--read") == 0) {
        int level = get_usb_brightness_level(handle);
        if (level >= 0) {
            printf("Level: %d/15 (Raw: %d)\n", level, level * MULTIPLIER);
        }
    }
    // 4. Handle Increment
    else if (strcmp(argv[1], "inc") == 0) {
        int level = get_usb_brightness_level(handle);
        if (level >= 0) {
            if (level < 15) {
                level++;
                set_usb_brightness_level(handle, level);
                printf("Increased to level %d\n", level);
            } else {
                printf("Already at max brightness.\n");
            }
        }
    }
    // 5. Handle Decrement
    else if (strcmp(argv[1], "dec") == 0) {
        int level = get_usb_brightness_level(handle);
        if (level >= 0) {
            if (level > 0) {
                level--;
                set_usb_brightness_level(handle, level);
                printf("Decreased to level %d\n", level);
            } else {
                printf("Already at min brightness.\n");
            }
        }
    }
    // 6. Handle Percentage (0-100)
    else if (is_number(argv[1])) {
        int percent = atoi(argv[1]);
        if (percent < 0) percent = 0;
        if (percent > 100) percent = 100;

        // Map 0-100% to 0-15 levels
        int level = (percent * 15 + 50) / 100;

        set_usb_brightness_level(handle, level);
        printf("Set to %d%% (Level %d)\n", percent, level);
    }
    else {
        printf("Unknown argument: %s\n", argv[1]);
        print_help(argv[0]);
    }

    cleanup(handle, ctx);
    return 0;
}
