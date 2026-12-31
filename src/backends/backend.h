/* Upscaler backend selection: QSSR (base PS5 + Pro) and PSSR (PS5 Pro). */
#pragma once
#include <stdint.h>

enum upscaler_backend {
    UPSCALER_BACKEND_AUTO = 0, /* PSSR on PS5 Pro if supported by title, else QSSR */
    UPSCALER_BACKEND_QSSR = 1, /* Force libScePsmlMfsr2b.prx (compute-based, base PS5 + Pro) */
    UPSCALER_BACKEND_PSSR = 2, /* Force libScePsmlMfsr*.prx (ML hardware, PS5 Pro only) */
};

static inline const char *upscaler_backend_name(enum upscaler_backend b) {
    switch (b) {
    case UPSCALER_BACKEND_QSSR: return "QSSR";
    case UPSCALER_BACKEND_PSSR: return "PSSR";
    default: return "Auto";
    }
}
