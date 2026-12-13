#include "api.h"
#include "config.h"
#include "device_state.h"
#include "effects.h"
#include "layout.h"

#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <AsyncJson.h>
#include <algorithm>
#include <mutex>
#include <vector>

namespace
{
    constexpr uint8_t BIN_FRAME = 0x01;  // device -> app: live LED buffer
    constexpr uint8_t BIN_STREAM = 0x02; // app -> device: frame to display

    AsyncWebServer server(80);
    AsyncWebSocket ws("/ws");

    std::mutex lock; // guards everything below
    std::vector<uint32_t> previewClients;
    uint8_t streamBuf[NUM_LEDS * 3];
    uint32_t lastStreamAt = 0;
    bool streamReceived = false;

    // WebSocket messages can arrive in pieces; reassemble small ones here.
    // All WS events run on the async_tcp task, so this needs no lock.
    uint8_t rxBuf[512];
    uint32_t rxClient = 0;

    // The same JSON goes out over REST and WebSocket; WS messages add a "t" type key.
    String infoJson(bool ws)
    {
        JsonDocument doc;
        JsonObject o = doc.to<JsonObject>();
        if (ws)
            o["t"] = "info";
        o["name"] = DEVICE_NAME;
        o["fw"] = FW_VERSION;
        o["proto"] = PROTOCOL_VERSION;
        o["leds"] = NUM_LEDS;
        layout::toJson(o["layout"].to<JsonObject>());
        effectsToJson(o["effects"].to<JsonArray>());
        String out;
        serializeJson(doc, out);
        return out;
    }

    String stateJson(bool ws)
    {
        JsonDocument doc;
        JsonObject o = doc.to<JsonObject>();
        if (ws)
            o["t"] = "state";
        state::toJson(o);
        String out;
        serializeJson(doc, out);
        return out;
    }

    void setPreview(uint32_t id, bool on)
    {
        std::lock_guard<std::mutex> g(lock);
        auto it = std::find(previewClients.begin(), previewClients.end(), id);
        if (on && it == previewClients.end())
            previewClients.push_back(id);
        else if (!on && it != previewClients.end())
            previewClients.erase(it);
    }

    void handleText(AsyncWebSocketClient *client, const uint8_t *data, size_t len)
    {
        JsonDocument doc;
        if (deserializeJson(doc, data, len))
        {
            client->text("{\"t\":\"error\",\"msg\":\"invalid json\"}");
            return;
        }
        const char *t = doc["t"] | "";
        if (strcmp(t, "set") == 0)
        {
            if (state::apply(doc.as<JsonVariantConst>()))
                api::broadcastState();
        }
        else if (strcmp(t, "preview") == 0)
            setPreview(client->id(), doc["on"] | false);
        else if (strcmp(t, "ping") == 0)
            client->text("{\"t\":\"pong\"}");
        else
            client->text("{\"t\":\"error\",\"msg\":\"unknown message\"}");
    }

    void handleBinary(const uint8_t *data, size_t len)
    {
        if (len != NUM_LEDS * 3 + 1 || data[0] != BIN_STREAM)
            return;
        {
            std::lock_guard<std::mutex> g(lock);
            memcpy(streamBuf, data + 1, NUM_LEDS * 3);
            lastStreamAt = millis();
            streamReceived = true;
        }
        if (state::setStreaming(true))
            api::broadcastState();
    }

    void onWsEvent(AsyncWebSocket *, AsyncWebSocketClient *client, AwsEventType type, void *arg, uint8_t *data, size_t len)
    {
        switch (type)
        {
        case WS_EVT_CONNECT:
            client->text(infoJson(true));
            client->text(stateJson(true));
            break;
        case WS_EVT_DISCONNECT:
            setPreview(client->id(), false);
            break;
        case WS_EVT_DATA:
        {
            AwsFrameInfo *info = (AwsFrameInfo *)arg;
            if (!info->final || info->num != 0 || info->len > sizeof(rxBuf))
                return; // fragmented or too large: not part of the protocol
            const uint8_t *msg = data;
            if (info->index != 0 || len != info->len)
            {
                // Partial frame: collect until complete.
                if (info->index == 0)
                    rxClient = client->id();
                else if (rxClient != client->id())
                    return;
                memcpy(rxBuf + info->index, data, len);
                if (info->index + len < info->len)
                    return;
                msg = rxBuf;
            }
            if (info->opcode == WS_TEXT)
                handleText(client, msg, info->len);
            else if (info->opcode == WS_BINARY)
                handleBinary(msg, info->len);
            break;
        }
        default:
            break;
        }
    }
}

namespace api
{
    void begin()
    {
        // The web app runs from the desktop / phone, not from this device.
        DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");
        DefaultHeaders::Instance().addHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
        DefaultHeaders::Instance().addHeader("Access-Control-Allow-Headers", "Content-Type");
        DefaultHeaders::Instance().addHeader("Access-Control-Allow-Private-Network", "true");

        ws.onEvent(onWsEvent);
        server.addHandler(&ws);

        server.on("/", HTTP_GET, [](AsyncWebServerRequest *req)
                  { req->send(200, "text/plain", DEVICE_NAME " " FW_VERSION "\nAPI: /api/info, /api/state, ws://<host>/ws\n"); });
        server.on("/api/info", HTTP_GET, [](AsyncWebServerRequest *req)
                  { req->send(200, "application/json", infoJson(false)); });
        server.on("/api/state", HTTP_GET, [](AsyncWebServerRequest *req)
                  { req->send(200, "application/json", stateJson(false)); });

        auto *post = new AsyncCallbackJsonWebHandler("/api/state", [](AsyncWebServerRequest *req, JsonVariant &json)
                                                     {
            if (state::apply(json))
                broadcastState();
            req->send(200, "application/json", stateJson(false)); });
        post->setMethod(HTTP_POST);
        server.addHandler(post);

        server.onNotFound([](AsyncWebServerRequest *req)
                          {
            if (req->method() == HTTP_OPTIONS)
                req->send(204); // CORS preflight
            else
                req->send(404, "text/plain", "Not found"); });

        server.begin();
    }

    void broadcastState()
    {
        ws.textAll(stateJson(true));
    }

    void loop(const CRGB *leds, uint16_t n, uint32_t now)
    {
        static uint32_t lastPreview = 0, lastCleanup = 0;

        if (now - lastCleanup >= 1000)
        {
            lastCleanup = now;
            ws.cleanupClients();
            if (!streamActive(now) && state::setStreaming(false))
                broadcastState();
        }

        if (now - lastPreview < 1000 / PREVIEW_FPS)
            return;
        lastPreview = now;

        std::vector<uint32_t> clients;
        {
            std::lock_guard<std::mutex> g(lock);
            clients = previewClients;
        }
        if (clients.empty())
            return;

        static uint8_t frame[NUM_LEDS * 3 + 1];
        frame[0] = BIN_FRAME;
        memcpy(frame + 1, leds, n * 3);
        for (uint32_t id : clients)
            if (ws.availableForWrite(id)) // skip clients that are falling behind
                ws.binary(id, frame, n * 3 + 1);
    }

    bool streamActive(uint32_t now)
    {
        std::lock_guard<std::mutex> g(lock);
        return streamReceived && now - lastStreamAt < STREAM_TIMEOUT_MS;
    }

    void copyStream(CRGB *leds, uint16_t n)
    {
        std::lock_guard<std::mutex> g(lock);
        memcpy(leds, streamBuf, n * 3);
    }
}
