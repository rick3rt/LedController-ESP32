#include "protocol.h"
#include "config.h"
#include "effects.h"
#include "presets.h"
#include "settings.h"

#include <math.h>
#include <string.h>
#include <strings.h>

namespace
{
    using namespace settings;

    bool isNumber(JsonVariantConst v) { return v.is<float>() || v.is<bool>(); }
    int toInt(JsonVariantConst v) { return v.is<bool>() ? v.as<bool>() : (int)lroundf(v.as<float>()); }

    JsonObject addDef(JsonArray list, const Def &d, const char *name)
    {
        JsonObject o = list.add<JsonObject>();
        o["id"] = d.id;
        o["name"] = name;
        o["min"] = d.min;
        o["max"] = d.max;
        return o;
    }
}

namespace protocol
{
    void info(JsonDocument &doc)
    {
        doc["name"] = DEVICE_NAME;
        doc["fw"] = FW_VERSION;
        doc["proto"] = PROTOCOL_VERSION;
        doc["leds"] = NUM_LEDS;

        // Each effect lists the look settings it uses, under its own names.
        JsonArray fx = doc["effects"].to<JsonArray>();
        for (uint8_t e = 0; e < effects::COUNT; e++)
        {
            JsonObject o = fx.add<JsonObject>();
            o["id"] = effects::id(e);
            o["name"] = effects::name(e);
            o["category"] = effects::category(e);
            JsonArray params = o["params"].to<JsonArray>();
            for (uint8_t k = 0; k < LOOK_COUNT; k++)
                if (effects::uses(e, (Look)k))
                    addDef(params, LOOKS[k], effects::label(e, (Look)k));
        }

        // How each preset came: what "restore" puts back.
        JsonArray list = doc["presets"].to<JsonArray>();
        for (uint8_t p = 0; p < presets::COUNT; p++)
        {
            const presets::Preset &pre = presets::LIST[p];
            JsonObject o = list.add<JsonObject>();
            o["name"] = pre.name;
            o["effect"] = effects::id(pre.effect);
            if (pre.extra)
                o["extra"] = true;
            JsonObject look = o["look"].to<JsonObject>();
            for (uint8_t k = 0; k < LOOK_COUNT; k++)
                if (effects::uses(pre.effect, (Look)k))
                    look[LOOKS[k].id] = pre.look[k];
        }

        JsonArray mic = doc["mic"].to<JsonArray>();
        for (uint8_t i = MIC_FIRST; i < GLOBAL_COUNT; i++)
            addDef(mic, GLOBALS[i], GLOBALS[i].label)["def"] = GLOBALS[i].def;
    }

    void state(JsonDocument &doc)
    {
        int p = preset();
        uint8_t fx = presets::LIST[p].effect;
        doc["on"] = get(ON) != 0;
        doc["brightness"] = get(BRIGHTNESS);
        doc["preset"] = p;
        JsonObject look = doc["look"].to<JsonObject>();
        for (uint8_t k = 0; k < LOOK_COUNT; k++)
            if (effects::uses(fx, (Look)k))
                look[LOOKS[k].id] = get((Look)k);
        JsonObject mic = doc["mic"].to<JsonObject>();
        for (uint8_t i = MIC_FIRST; i < GLOBAL_COUNT; i++)
            mic[GLOBALS[i].id] = get((Global)i);
    }

    bool apply(JsonVariantConst in)
    {
        bool known = false;
        if (isNumber(in["on"]))
        {
            set(ON, toInt(in["on"]) != 0);
            known = true;
        }
        if (isNumber(in["brightness"]))
        {
            set(BRIGHTNESS, toInt(in["brightness"]));
            known = true;
        }

        // A preset by number, or by name for curl.
        JsonVariantConst p = in["preset"];
        if (p.is<const char *>())
        {
            for (int i = 0; i < presets::COUNT; i++)
                if (strcasecmp(presets::LIST[i].name, p.as<const char *>()) == 0)
                {
                    setPreset(i);
                    known = true;
                }
        }
        else if (isNumber(p))
        {
            setPreset(toInt(p));
            known = true;
        }
        if (in["restore"] | false)
        {
            restore();
            known = true;
        }

        uint8_t fx = presets::LIST[preset()].effect;
        for (JsonPairConst kv : in["look"].as<JsonObjectConst>())
            for (uint8_t k = 0; k < LOOK_COUNT; k++)
                if (strcmp(kv.key().c_str(), LOOKS[k].id) == 0 && effects::uses(fx, (Look)k) && isNumber(kv.value()))
                {
                    set((Look)k, toInt(kv.value()));
                    known = true;
                }
        for (JsonPairConst kv : in["mic"].as<JsonObjectConst>())
            for (uint8_t i = MIC_FIRST; i < GLOBAL_COUNT; i++)
                if (strcmp(kv.key().c_str(), GLOBALS[i].id) == 0 && isNumber(kv.value()))
                {
                    set((Global)i, toInt(kv.value()));
                    known = true;
                }
        return known;
    }
}
