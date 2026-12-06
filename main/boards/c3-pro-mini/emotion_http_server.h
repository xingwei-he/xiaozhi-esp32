#ifndef EMOTION_HTTP_SERVER_H
#define EMOTION_HTTP_SERVER_H

#include <esp_http_server.h>

class RoboEyesEmotion;

/**
 * HTTP server that lets the user pick a RoboEyes expression on the OLED
 * screen through a button (browser UI on the device hotspot, or a plain
 * GET /api/emotion?expr=<name> call).
 *
 *   GET /             -> small HTML page with one button per expression
 *   GET /api/emotions -> JSON array of supported expression names
 *   GET /api/emotion?expr=<name> -> apply the named expression
 */
class EmotionHttpServer {
public:
    explicit EmotionHttpServer(RoboEyesEmotion* robo_eyes);
    ~EmotionHttpServer();

    bool Start(int port = 8080);
    void Stop();

    static esp_err_t emotion_handler(httpd_req_t* req);
    static esp_err_t emotion_list_handler(httpd_req_t* req);
    static esp_err_t index_handler(httpd_req_t* req);

private:
    RoboEyesEmotion* robo_eyes_ = nullptr;
    httpd_handle_t server_handle_ = nullptr;
};

#endif  // EMOTION_HTTP_SERVER_H
