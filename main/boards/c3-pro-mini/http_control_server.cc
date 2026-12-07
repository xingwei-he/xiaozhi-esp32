#include "http_control_server.h"
#include "roboeyes_emotion.h"

#include <application.h>
#include <cJSON.h>
#include <esp_log.h>
#include <esp_http_server.h>
#include <stdio.h>

#define TAG "HttpControl"

static const char kEmotionIndexHtml[] =
    R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>XiaoZhi Emotion</title>
<style>
  body { font-family: sans-serif; background: #111; color: #eee; text-align: center; padding: 12px; }
  h2 { margin-bottom: 8px; }
  #grid { margin: 12px auto; max-width: 900px; text-align: left; display: grid; grid-template-columns: repeat(auto-fit, minmax(340px, 1fr)); gap: 12px; }
  .group { margin-bottom: 10px; }
  .group-title { font-size: 15px; color: #9cf; margin: 0 0 6px 4px; font-weight: bold; }
  .grid { display: grid; grid-template-columns: 1fr 1fr; gap: 8px; }
  button { display: block; width: 100%; padding: 10px; font-size: 14px;
           background: #2a7; color: #fff; border: none; border-radius: 8px; cursor: pointer; }
  button:active { background: #3c9; }
  #status { font-size: 14px; color: #9cf; }
</style>
</head>
<body>
<h2>XiaoZhi</h2>
<div id="grid"></div>
<p id="status">Tap an expression</p>
<script>
var GROUPS = [
  { id: 'happy',     cn: '开心',   items: [['happy', '开心'], ['laughing', '欢笑'], ['funny', '搞笑'], ['silly', '好玩'], ['winking', '眨眼']] },
  { id: 'sad',       cn: '难过',   items: [['sad', '难过'], ['crying', '流泪']] },
  { id: 'angry',     cn: '生气',   items: [['angry', '生气']] },
  { id: 'loving',    cn: '爱意',   items: [['loving', '爱意'], ['kissy', '亲吻'], ['delicious', '美味']] },
  { id: 'surprised', cn: '惊讶',   items: [['surprised', '惊讶'], ['shocked', '震惊']] },
  { id: 'think',     cn: '思考',   items: [['thinking', '思考'], ['confused', '困惑']] },
  { id: 'relax',     cn: '放松',   items: [['relaxed', '放松'], ['sleepy', '困倦'], ['cool', '酷'], ['confident', '自信']] },
  { id: 'shy',       cn: '害羞',   items: [['embarrassed', '害羞']] },
  { id: 'neutral',   cn: '中性',   items: [['neutral', '中性']] },
];
function render() {
  return fetch('/api/emotions').then(function(r) { return r.json(); }).then(function(names) {
    var grid = document.getElementById('grid');
    grid.innerHTML = '';
    GROUPS.forEach(function(g) {
      var has = g.items.some(function(it) { return names.indexOf(it[0]) >= 0; });
      if (!has) { return; }
      var sec = document.createElement('div');
      sec.className = 'group';
      var h = document.createElement('h3');
      h.className = 'group-title';
      h.textContent = g.cn;
      sec.appendChild(h);
      var d = document.createElement('div');
      d.className = 'grid';
      g.items.forEach(function(it) {
        if (names.indexOf(it[0]) < 0) { return; }
        var b = document.createElement('button');
        b.textContent = it[0] + ' / ' + it[1];
        b.onclick = (function(n) { return function() { pick(n); }; })(it[0]);
        d.appendChild(b);
      });
      sec.appendChild(d);
      grid.appendChild(sec);
    });
  });
}
function pick(n) {
  fetch('/api/emotion?expr=' + encodeURIComponent(n)).then(function(r) { return r.json(); }).then(function(j) {
    document.getElementById('status').textContent = j.ok ? 'Showing: ' + n : 'Failed: ' + (j.error || 'unknown_emotion');
  });
}
render();
</script>
</body>
</html>
)rawliteral";

HttpControlServer::HttpControlServer(RoboEyesEmotion* robo_eyes) : robo_eyes_(robo_eyes) {}

HttpControlServer::~HttpControlServer() { Stop(); }

bool HttpControlServer::Start(int port) {
    if (server_handle_ != nullptr) {
        return false;
    }
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = port;
    config.max_open_sockets = 7;
    config.ctrl_port = 32769;

    httpd_uri_t control_uri = {
        .uri = "/api/emotion",
        .method = HTTP_GET,
        .handler = &HttpControlServer::control_handler,
        .user_ctx = robo_eyes_,
    };
    httpd_uri_t control_list_uri = {
        .uri = "/api/emotions",
        .method = HTTP_GET,
        .handler = &HttpControlServer::control_list_handler,
        .user_ctx = robo_eyes_,
    };
    httpd_uri_t control_index_uri = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = &HttpControlServer::control_index_handler,
        .user_ctx = robo_eyes_,
    };

    if (httpd_start(&server_handle_, &config) != ESP_OK) {
        return false;
    }
    if (httpd_register_uri_handler(server_handle_, &control_uri) != ESP_OK) {
        Stop();
        return false;
    }
    if (httpd_register_uri_handler(server_handle_, &control_list_uri) != ESP_OK) {
        Stop();
        return false;
    }
    if (httpd_register_uri_handler(server_handle_, &control_index_uri) != ESP_OK) {
        Stop();
        return false;
    }
    ESP_LOGI(TAG, "HttpControlServer started on port %d", port);
    return true;
}

void HttpControlServer::Stop() {
    if (server_handle_ != nullptr) {
        httpd_stop(server_handle_);
        server_handle_ = nullptr;
        ESP_LOGI(TAG, "HttpControlServer stopped");
    }
}

esp_err_t HttpControlServer::control_handler(httpd_req_t* req) {
    RoboEyesEmotion* robo_eyes = static_cast<RoboEyesEmotion*>(req->user_ctx);
    const size_t query_len = httpd_req_get_url_query_len(req);
    if (query_len > 0) {
        char query[64];
        if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
            char expr[32];
            if (httpd_query_key_value(query, "expr", expr, sizeof(expr)) == ESP_OK && strlen(expr) > 0) {
                if (robo_eyes == nullptr || !robo_eyes->IsSupportedEmotion(expr)) {
                    httpd_resp_set_type(req, "application/json");
                    httpd_resp_send(req, "{\"ok\":false,\"error\":\"unknown_emotion\"}", HTTPD_RESP_USE_STRLEN);
                    return ESP_OK;
                }
                auto& app = Application::GetInstance();
                app.Schedule([robo_eyes, name = std::string(expr)]() {
                    if (robo_eyes != nullptr) {
                        robo_eyes->SetExpressionNow(name.c_str());
                    }
                });
                httpd_resp_set_type(req, "application/json");
                char body[128];
                snprintf(body, sizeof(body), "{\"ok\":true,\"emotion\":\"%s\"}", expr);
                httpd_resp_send(req, body, HTTPD_RESP_USE_STRLEN);
                return ESP_OK;
            }
        }
    }
    httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "unknown control endpoint");
    return ESP_OK;
}

esp_err_t HttpControlServer::control_list_handler(httpd_req_t* req) {
    cJSON* root = cJSON_CreateArray();
    if (root == nullptr) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "emotion list alloc failed");
        return ESP_OK;
    }
    const auto& names = RoboEyesEmotion::SupportedEmotionNames();
    for (const auto& name : names) {
        cJSON_AddItemToArray(root, cJSON_CreateString(name.c_str()));
    }
    char* json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (json == nullptr) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "emotion list print failed");
        return ESP_OK;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    cJSON_free(json);
    return ESP_OK;
}

esp_err_t HttpControlServer::control_index_handler(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/html");
    httpd_resp_send(req, kEmotionIndexHtml, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}
