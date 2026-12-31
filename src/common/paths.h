#pragma once

/* Shared data root for OpenQSSR. */
#ifndef OPENQSSR_DATA_DIR
#define OPENQSSR_DATA_DIR "/data/OpenQSSR"
#endif
#define OPENQSSR_LOG_PATH OPENQSSR_DATA_DIR "/payload.log"

/* QSSR (PSML 2b, base PS5 + Pro) module paths. */
#define QS_DATA_DIR OPENQSSR_DATA_DIR
#define QS_LOG_PATH OPENQSSR_LOG_PATH

#define QS_MODULE_NAME "libScePsmlMfsr2b"
#define QS_MODULE QS_MODULE_NAME ".prx"
#define QS_MODULE_PATH OPENQSSR_DATA_DIR "/" QS_MODULE
#define QS_ALT_DIR "/data/QSSR"
#define QS_ALT_MODULE_PATH QS_ALT_DIR "/" QS_MODULE

/* PSSR (PS5 Pro ML upscaler) module path for titles without native PSSR. */
#define PSSR_MODULE_NAME "libScePsmlMfsr"
#define PSSR_MODULE PSSR_MODULE_NAME ".prx"
#define PSSR_MODULE_PATH OPENQSSR_DATA_DIR "/" PSSR_MODULE
