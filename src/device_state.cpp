#include "device_state.h"
#include "config.h"

#include <Preferences.h>
#include <mutex>

namespace
{
    DeviceState current;
    std::mutex lock;
    bool dirty = false;
    uint32_t dirtySince = 0;
    Preferences prefs;

    void markDirty()
    {
        dirty = true;
        dirtySince = millis();
    }

    void setDefaults(uint8_t fx)
    {
        for (uint8_t k = 0; k < MAX_PARAMS; k++)
            current.params[fx][k] = EFFECTS[fx].params[k].id ? EFFECTS[fx].params[k].def : 0;
    }

    void save()
    {
        DeviceState s;
        {
            std::lock_guard<std::mutex> g(lock);
            s = current;
            dirty = false;
        }
        prefs.putBool("on", s.on);
        prefs.putUChar("bri", s.brightness);
        prefs.putUInt("col", (s.color.r << 16) | (s.color.g << 8) | s.color.b);
        prefs.putString("fx", EFFECTS[s.effect].id);
        for (uint8_t i = 0; i < NUM_EFFECTS; i++)
            prefs.putBytes(EFFECTS[i].id, s.params[i], MAX_PARAMS);
    }
}

namespace state
{
    void begin(bool safeBrightness)
    {
        prefs.begin("led", false);
        std::lock_guard<std::mutex> g(lock);
        current.on = prefs.getBool("on", current.on);
        current.brightness = prefs.getUChar("bri", current.brightness);
        uint32_t col = prefs.getUInt("col", (current.color.r << 16) | (current.color.g << 8) | current.color.b);
        current.color = CRGB(col >> 16, col >> 8, col);
        int fx = findEffect(prefs.getString("fx", EFFECTS[0].id).c_str());
        current.effect = fx < 0 ? 0 : fx;

        for (uint8_t i = 0; i < NUM_EFFECTS; i++)
        {
            setDefaults(i);
            uint8_t stored[MAX_PARAMS];
            if (prefs.getBytes(EFFECTS[i].id, stored, MAX_PARAMS) != MAX_PARAMS)
                continue;
            // Params may have changed between firmware versions: keep only values still in range.
            for (uint8_t k = 0; k < EFFECTS[i].numParams(); k++)
            {
                const ParamDef &p = EFFECTS[i].params[k];
                if (stored[k] >= p.min && stored[k] <= p.max)
                    current.params[i][k] = stored[k];
            }
        }

        if (safeBrightness && current.brightness > DeviceState{}.brightness)
        {
            current.brightness = DeviceState{}.brightness;
            markDirty(); // so a later power cycle doesn't bring the old value back
        }
    }

    DeviceState snapshot()
    {
        std::lock_guard<std::mutex> g(lock);
        return current;
    }

    bool apply(JsonVariantConst patch)
    {
        std::lock_guard<std::mutex> g(lock);
        DeviceState before = current;

        if (patch["on"].is<bool>())
            current.on = patch["on"];
        if (patch["brightness"].is<int>())
            current.brightness = constrain(patch["brightness"].as<int>(), 0, 255);

        JsonArrayConst col = patch["color"];
        if (col.size() == 3)
            current.color = CRGB(constrain(col[0].as<int>(), 0, 255),
                                 constrain(col[1].as<int>(), 0, 255),
                                 constrain(col[2].as<int>(), 0, 255));

        int fx = findEffect(patch["effect"].as<const char *>());
        if (fx >= 0)
        {
            current.effect = fx;
            current.streaming = false;
        }

        // Params always belong to the (possibly just selected) current effect.
        const EffectDef &def = EFFECTS[current.effect];
        for (JsonPairConst kv : patch["params"].as<JsonObjectConst>())
        {
            for (uint8_t k = 0; k < def.numParams(); k++)
            {
                const ParamDef &p = def.params[k];
                if (strcmp(p.id, kv.key().c_str()) == 0 && kv.value().is<int>())
                    current.params[current.effect][k] = constrain(kv.value().as<int>(), p.min, p.max);
            }
        }

        bool changed = memcmp(&before, &current, sizeof(DeviceState)) != 0;
        if (changed)
            markDirty();
        return changed;
    }

    void toJson(JsonObject out)
    {
        std::lock_guard<std::mutex> g(lock);
        const EffectDef &def = EFFECTS[current.effect];
        out["on"] = current.on;
        out["brightness"] = current.brightness;
        JsonArray col = out["color"].to<JsonArray>();
        col.add(current.color.r);
        col.add(current.color.g);
        col.add(current.color.b);
        out["effect"] = current.streaming ? "stream" : def.id;
        JsonObject params = out["params"].to<JsonObject>();
        if (!current.streaming)
            for (uint8_t k = 0; k < def.numParams(); k++)
                params[def.params[k].id] = current.params[current.effect][k];
    }

    bool effectUpdate(uint8_t effect, const uint8_t *before, const uint8_t *after)
    {
        std::lock_guard<std::mutex> g(lock);
        bool changed = false;
        for (uint8_t k = 0; k < MAX_PARAMS; k++)
        {
            if (after[k] == before[k] || current.params[effect][k] != before[k])
                continue;
            current.params[effect][k] = after[k];
            changed = true;
        }
        return changed && effect == current.effect && !current.streaming;
    }

    bool setStreaming(bool streaming)
    {
        std::lock_guard<std::mutex> g(lock);
        if (current.streaming == streaming)
            return false;
        current.streaming = streaming;
        return true;
    }

    void loop(uint32_t now)
    {
        if (dirty && now - dirtySince >= STATE_SAVE_DELAY_MS)
            save();
    }
}
