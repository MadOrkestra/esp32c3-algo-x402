#include "http_server.h"

#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "sensor.h"
#include "x402.h"

static const char *TAG = "http_server";

static esp_err_t send_402(httpd_req_t *req)
{
    httpd_resp_set_status(req, "402 Payment Required");
    httpd_resp_set_hdr(req, "PAYMENT-REQUIRED", x402_payment_required_b64());
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, "{\"error\":\"payment required\"}", HTTPD_RESP_USE_STRLEN);
}

static esp_err_t send_503_unavailable(httpd_req_t *req)
{
    httpd_resp_set_status(req, "503 Service Unavailable");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, "{\"error\":\"sensor not available\"}", HTTPD_RESP_USE_STRLEN);
}

static esp_err_t sensor_handler(httpd_req_t *req)
{
    if (!sensor_is_available()) {
        return send_503_unavailable(req);
    }

    size_t sig_len = httpd_req_get_hdr_value_len(req, "PAYMENT-SIGNATURE");
    if (sig_len == 0 || sig_len >= X402_PAYMENT_SIGNATURE_MAX) {
        return send_402(req);
    }

    char *signature = malloc(sig_len + 1);
    if (signature == NULL || httpd_req_get_hdr_value_str(req, "PAYMENT-SIGNATURE", signature, sig_len + 1) != ESP_OK) {
        free(signature);
        return send_402(req);
    }

    char *settle = NULL;
    if (x402_settle_payment(signature, &settle) != ESP_OK) {
        free(signature);
        return send_402(req);
    }
    free(signature);

    char payment_response[X402_PAYMENT_RESPONSE_B64_MAX];
    if (x402_encode_response_b64(settle, payment_response, sizeof(payment_response)) != ESP_OK) {
        free(settle);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "encode failed");
        return ESP_FAIL;
    }
    free(settle);

    sensor_reading_t reading = {0};
    if (sensor_read(&reading) != ESP_OK) {
        return send_503_unavailable(req);
    }

    char json[64];
    snprintf(
        json,
        sizeof(json),
        "{\"temperature\":%.1f,\"humidity\":%.1f}",
        reading.temperature_c,
        reading.humidity_pct);

    httpd_resp_set_status(req, "200 OK");
    httpd_resp_set_hdr(req, "PAYMENT-RESPONSE", payment_response);
    httpd_resp_set_type(req, "application/json");
    ESP_LOGI(TAG, "OK %s", json);
    return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

esp_err_t http_server_start(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = HTTP_SERVER_PORT;
    config.lru_purge_enable = true;
    config.stack_size = 12288;

    httpd_handle_t server;
    if (httpd_start(&server, &config) != ESP_OK) {
        return ESP_FAIL;
    }

    httpd_uri_t uri = { .uri = "/sensor", .method = HTTP_GET, .handler = sensor_handler };
    httpd_register_uri_handler(server, &uri);
    ESP_LOGI(TAG, "port %d", HTTP_SERVER_PORT);
    return ESP_OK;
}
