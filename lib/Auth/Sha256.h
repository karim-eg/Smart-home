#pragma once

#include <stddef.h>
#include <stdint.h>

// Minimal SHA-256, used only for the admin password check.
// Kept in-tree so the firmware needs no extra library for one hash.
void sha256(const uint8_t* data, size_t length, uint8_t out[32]);
