#include "api.h"
#include "audio.h"
#include "config.h"
#include "protocol.h"

#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <AsyncJson.h>
#include <algorithm>
#include <mutex>
#include <vector>

namespace
{
    constexpr uint32_t AUDIO_MS = 40; // 25 a second, to the apps that asked

    AsyncWebServer server(80);
    AsyncWebSocket ws("/ws");

    std::mutex lock; // guards audioClients
    std::vector<uint32_t> audioClients;

    // WebSocket messages can arrive in pieces; reassemble small ones here.
    // All WS events run on the async_tcp task, so this needs no lock.
    uint8_t rxBuf[1024];
    uint32_t rxClient = 0;

    // The same JSON goes out over HTTP and the WebSocket; on the WebSocket it
    // has a "t" for its type.
    String toJson(void (*fill)(JsonDocument &), const char *t)
    {
        JsonDocument doc;
        if (t)
            doc["t"] = t;
        fill(doc);
        String out;
        serializeJson(doc, out);
        return out;
    }
    String infoJson(bool wsMessage) { return toJson(protocol::info, wsMessage ? "info" : nullptr); }
    String stateJson(bool wsMessage) { return toJson(protocol::state, wsMessage ? "state" : nullptr); }

    String audioJson(bool wsMessage)
    {
        audio::Features f = audio::peek();
        audio::Status st = audio::status();
        char buf[260];
        snprintf(buf, sizeof(buf),
                 "{%s\"level\":%.2f,\"bass\":%.2f,\"mid\":%.2f,\"treble\":%.2f,\"beats\":%u,\"hits\":%u,"
                 "\"db\":%.1f,\"rate\":%.0f,\"min\":%u,\"max\":%u,\"swapped\":%s,\"bands\":[",
                 wsMessage ? "\"t\":\"audio\"," : "", f.level, f.bass, f.mid, f.treble, (unsigned)f.beats,
                 (unsigned)f.hits, f.inputDb, st.sampleRate, (unsigned)st.rawMin, (unsigned)st.rawMax,
                 st.swapped ? "true" : "false");
        String s = buf;
        for (int b = 0; b < audio::NUM_BANDS; b++)
        {
            snprintf(buf, sizeof(buf), "%s%.2f", b ? "," : "", f.bands[b]);
            s += buf;
        }
        s += "]}";
        return s;
    }

    void broadcastState()
    {
        ws.textAll(stateJson(true));
    }

    void listenAudio(uint32_t id, bool on)
    {
        std::lock_guard<std::mutex> g(lock);
        auto it = std::find(audioClients.begin(), audioClients.end(), id);
        if (on && it == audioClients.end())
            audioClients.push_back(id);
        else if (!on && it != audioClients.end())
            audioClients.erase(it);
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
            if (protocol::apply(doc.as<JsonVariantConst>()))
                broadcastState();
            else
                client->text("{\"t\":\"error\",\"msg\":\"nothing to set\"}");
        }
        else if (strcmp(t, "audio") == 0)
            listenAudio(client->id(), doc["on"] | false);
        else if (strcmp(t, "ping") == 0)
            client->text("{\"t\":\"pong\"}");
        else
            client->text("{\"t\":\"error\",\"msg\":\"unknown message\"}");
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
            listenAudio(client->id(), false);
            break;
        case WS_EVT_DATA:
        {
            AwsFrameInfo *info = (AwsFrameInfo *)arg;
            if (!info->final || info->num != 0 || info->len > sizeof(rxBuf) || info->opcode != WS_TEXT)
                return; // fragmented, too large or binary: not part of the protocol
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
            handleText(client, msg, info->len);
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
        // The app runs from the desktop / phone, not from this device.
        DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");
        DefaultHeaders::Instance().addHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
        DefaultHeaders::Instance().addHeader("Access-Control-Allow-Headers", "Content-Type");
        DefaultHeaders::Instance().addHeader("Access-Control-Allow-Private-Network", "true");

        ws.onEvent(onWsEvent);
        server.addHandler(&ws);

        server.on("/", HTTP_GET, [](AsyncWebServerRequest *req)
                  { req->send(200, "text/plain", DEVICE_NAME " " FW_VERSION "\nAPI: /api/info, /api/state, /api/audio, ws://<host>/ws\n"); });
        server.on("/api/info", HTTP_GET, [](AsyncWebServerRequest *req)
                  { req->send(200, "application/json", infoJson(false)); });
        server.on("/api/state", HTTP_GET, [](AsyncWebServerRequest *req)
                  { req->send(200, "application/json", stateJson(false)); });
        server.on("/api/audio", HTTP_GET, [](AsyncWebServerRequest *req)
                  { req->send(200, "application/json", audioJson(false)); });

        auto *post = new AsyncCallbackJsonWebHandler("/api/state", [](AsyncWebServerRequest *req, JsonVariant &json)
                                                     {
            if (protocol::apply(json))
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

    void loop(uint32_t now)
    {
        static uint32_t lastAudio = 0, lastCleanup = 0;

        if (now - lastCleanup >= 1000)
        {
            lastCleanup = now;
            ws.cleanupClients();
        }

        if (now - lastAudio < AUDIO_MS)
            return;
        lastAudio = now;

        std::vector<uint32_t> clients;
        {
            std::lock_guard<std::mutex> g(lock);
            clients = audioClients;
        }
        if (clients.empty())
            return;
        String msg = audioJson(true);
        for (uint32_t id : clients)
            if (ws.availableForWrite(id)) // skip apps that are falling behind
                ws.text(id, msg);
    }
}
