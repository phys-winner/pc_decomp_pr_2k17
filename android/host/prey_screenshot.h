#pragma once
#include <stddef.h>
#include <stdint.h>
/* One request owns the pipeline until Java reports publication (or failure). */
int prey_screenshot_request(void);
int prey_screenshot_trigger(int hooked);
uint32_t prey_screenshot_take(void);
int prey_screenshot_valid(uint32_t id);
void prey_screenshot_pixels(uint32_t id, const unsigned char *data, size_t bytes, unsigned w, unsigned h, unsigned channels, const char *metadata);
uint32_t prey_screenshot_write(const void *rgb, size_t bytes, unsigned w, unsigned h);
uint32_t prey_screenshot_import(const char *path);
void prey_screenshot_complete(uint32_t id, int success);
void prey_screenshot_active(int active);
int prey_screenshot_busy(void);
void prey_screenshot_drain(unsigned timeout_ms);
void prey_steam_screenshot_event(unsigned id, unsigned handle, int result);
