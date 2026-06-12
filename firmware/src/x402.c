#include "x402.h"

#include "config.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "mbedtls/base64.h"

static const char *TAG = "x402";

static const char *NETWORK = "algorand:SGO1GKSzyE7IEPItTxCByw9x8FmnrCDexi9/cOUJOiI=";
static const char *USDC_ASA = "10458941";

#ifndef X402_FEE_PAYER
#define X402_FEE_PAYER "ZMFK2OI7ZBD2U27ISERZC4S6LKM6WMFJPZQ4MYNJDZ2VNBNMBA67RA22AA"
#endif

#define PAYMENT_REQUIRED_B64_MAX 2048
#define PAYMENT_REQUIREMENTS_JSON_MAX 768
#define FACILITATOR_RESPONSE_MAX 2048

static char s_payment_required_b64[PAYMENT_REQUIRED_B64_MAX];
static char s_payment_requirements_json[PAYMENT_REQUIREMENTS_JSON_MAX];

static bool valid_pay_to(const char *addr)
{
    if (addr == NULL || strlen(addr) != 58) {
        return false;
    }
    for (int i = 0; i < 58; i++) {
        char c = addr[i];
        if ((c >= 'A' && c <= 'Z') || (c >= '2' && c <= '7')) {
            continue;
        }
        return false;
    }
    return true;
}

static esp_err_t b64_encode(const uint8_t *in, size_t in_len, char *out, size_t out_size)
{
    size_t len = 0;
    int ret = mbedtls_base64_encode((unsigned char *)out, out_size, &len, in, in_len);
    if (ret != 0) {
        return ESP_FAIL;
    }
    out[len] = '\0';
    return ESP_OK;
}

typedef struct {
    char *buffer;
    size_t len;
    size_t cap;
} response_buf_t;

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    response_buf_t *rb = evt->user_data;
    if (evt->event_id == HTTP_EVENT_ON_DATA && rb != NULL && evt->data_len > 0) {
        if (rb->len + evt->data_len + 1 > rb->cap) {
            return ESP_FAIL;
        }
        memcpy(rb->buffer + rb->len, evt->data, evt->data_len);
        rb->len += evt->data_len;
        rb->buffer[rb->len] = '\0';
    }
    return ESP_OK;
}

static esp_err_t facilitator_post(const char *path, const char *body, size_t body_len, char **out_response, bool *out_ok)
{
    char url[160];
    snprintf(url, sizeof(url), "%s%s", X402_FACILITATOR_URL, path);

    response_buf_t rb = { .buffer = malloc(FACILITATOR_RESPONSE_MAX), .cap = FACILITATOR_RESPONSE_MAX };
    if (rb.buffer == NULL) {
        return ESP_ERR_NO_MEM;
    }

    esp_http_client_config_t cfg = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 30000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .tls_version = ESP_HTTP_CLIENT_TLS_VER_TLS_1_3,
        .user_data = &rb,
        .event_handler = http_event_handler,
    };

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (client == NULL) {
        free(rb.buffer);
        return ESP_FAIL;
    }

    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, body, body_len);

    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    if (err != ESP_OK || status < 200 || status >= 300) {
        ESP_LOGE(TAG, "%s failed: err=%s status=%d", path, esp_err_to_name(err), status);
        free(rb.buffer);
        return ESP_FAIL;
    }

    cJSON *root = cJSON_Parse(rb.buffer);
    if (root == NULL) {
        free(rb.buffer);
        return ESP_FAIL;
    }
    cJSON *flag = cJSON_GetObjectItem(root, strcmp(path, "/verify") == 0 ? "isValid" : "success");
    *out_ok = cJSON_IsTrue(flag);
    cJSON_Delete(root);

    ESP_LOGI(TAG, "%s ok=%s", path, *out_ok ? "true" : "false");
    if (!*out_ok) {
        ESP_LOGW(TAG, "%s", rb.buffer);
        free(rb.buffer);
        return ESP_FAIL;
    }

    *out_response = rb.buffer;
    return ESP_OK;
}

esp_err_t x402_init(const char *resource_url)
{
    if (!valid_pay_to(X402_PAY_TO)) {
        ESP_LOGE(TAG, "invalid X402_PAY_TO: %s", X402_PAY_TO);
        return ESP_ERR_INVALID_ARG;
    }

    cJSON *req = cJSON_CreateObject();
    cJSON *accepts = cJSON_CreateArray();
    cJSON *item = cJSON_CreateObject();
    cJSON *extra = cJSON_CreateObject();
    cJSON *resource = cJSON_CreateObject();

    cJSON_AddNumberToObject(req, "x402Version", 2);
    cJSON_AddStringToObject(req, "error", "PAYMENT-SIGNATURE header is required");
    cJSON_AddStringToObject(resource, "url", resource_url);
    cJSON_AddStringToObject(resource, "description", "HTU21D temperature and humidity");
    cJSON_AddStringToObject(resource, "mimeType", "application/json");
    cJSON_AddItemToObject(req, "resource", resource);

    cJSON_AddStringToObject(item, "scheme", "exact");
    cJSON_AddStringToObject(item, "network", NETWORK);
    cJSON_AddStringToObject(item, "amount", X402_AMOUNT);
    cJSON_AddStringToObject(item, "asset", USDC_ASA);
    cJSON_AddStringToObject(item, "payTo", X402_PAY_TO);
    cJSON_AddNumberToObject(item, "maxTimeoutSeconds", 60);
    cJSON_AddStringToObject(extra, "asset", USDC_ASA);
    cJSON_AddNumberToObject(extra, "decimals", 6);
    cJSON_AddStringToObject(extra, "feePayer", X402_FEE_PAYER);
    cJSON_AddItemToObject(item, "extra", extra);
    cJSON_AddItemToArray(accepts, item);
    cJSON_AddItemToObject(req, "accepts", accepts);
    cJSON_AddObjectToObject(req, "extensions");

    char *json = cJSON_PrintUnformatted(req);
    cJSON_Delete(req);
    if (json == NULL) {
        return ESP_ERR_NO_MEM;
    }

    if (b64_encode((const uint8_t *)json, strlen(json), s_payment_required_b64, sizeof(s_payment_required_b64)) != ESP_OK) {
        free(json);
        return ESP_FAIL;
    }

    cJSON *parsed = cJSON_Parse(json);
    cJSON *first = cJSON_GetArrayItem(cJSON_GetObjectItem(parsed, "accepts"), 0);
    char *req_only = cJSON_PrintUnformatted(first);
    cJSON_Delete(parsed);
    free(json);

    if (req_only == NULL) {
        return ESP_ERR_NO_MEM;
    }
    strncpy(s_payment_requirements_json, req_only, sizeof(s_payment_requirements_json) - 1);
    s_payment_requirements_json[sizeof(s_payment_requirements_json) - 1] = '\0';
    free(req_only);

    ESP_LOGI(TAG, "ready payTo=%s amount=%s", X402_PAY_TO, X402_AMOUNT);
    return ESP_OK;
}

const char *x402_payment_required_b64(void)
{
    return s_payment_required_b64;
}

esp_err_t x402_settle_payment(const char *payment_signature_b64, char **out_settle_json)
{
    size_t needed = 0;
    if (mbedtls_base64_decode(NULL, 0, &needed, (const unsigned char *)payment_signature_b64, strlen(payment_signature_b64)) != MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL) {
        return ESP_FAIL;
    }

    uint8_t *payload = malloc(needed + 1);
    if (payload == NULL) {
        return ESP_ERR_NO_MEM;
    }
    if (mbedtls_base64_decode(payload, needed, &needed, (const unsigned char *)payment_signature_b64, strlen(payment_signature_b64)) != 0) {
        free(payload);
        return ESP_FAIL;
    }
    payload[needed] = '\0';

    size_t body_cap = needed + strlen(s_payment_requirements_json) + 64;
    char *body = malloc(body_cap);
    if (body == NULL) {
        free(payload);
        return ESP_ERR_NO_MEM;
    }

    int n = snprintf(body, body_cap, "{\"paymentPayload\":%s,\"paymentRequirements\":%s}", (char *)payload, s_payment_requirements_json);
    free(payload);
    if (n < 0 || (size_t)n >= body_cap) {
        free(body);
        return ESP_ERR_NO_MEM;
    }

    char *verify_resp = NULL;
    bool ok = false;
    esp_err_t err = facilitator_post("/verify", body, (size_t)n, &verify_resp, &ok);
    free(verify_resp);
    if (err != ESP_OK) {
        free(body);
        return err;
    }

    char *settle_resp = NULL;
    err = facilitator_post("/settle", body, (size_t)n, &settle_resp, &ok);
    free(body);
    if (err != ESP_OK) {
        return err;
    }

    *out_settle_json = settle_resp;
    return ESP_OK;
}

esp_err_t x402_encode_response_b64(const char *settle_json, char *out_b64, size_t out_size)
{
    return b64_encode((const uint8_t *)settle_json, strlen(settle_json), out_b64, out_size);
}
