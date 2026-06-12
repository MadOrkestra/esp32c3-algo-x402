#pragma once

#include "esp_err.h"
#include <stddef.h>

#define X402_PAYMENT_SIGNATURE_MAX 8192
#define X402_PAYMENT_RESPONSE_B64_MAX 1024

esp_err_t x402_init(const char *resource_url);
const char *x402_payment_required_b64(void);

/** Verify + settle payment. Caller frees *out_settle_json on success. */
esp_err_t x402_settle_payment(const char *payment_signature_b64, char **out_settle_json);

/** Encode settle JSON into out_b64 (NUL-terminated). */
esp_err_t x402_encode_response_b64(const char *settle_json, char *out_b64, size_t out_size);
