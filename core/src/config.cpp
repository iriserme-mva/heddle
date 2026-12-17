#include "heddle/config.hpp"

#include <fstream>
#include <limits>
#include <sstream>

#include "nlohmann/json.hpp"

namespace heddle {
namespace config {

using json = nlohmann::json;

namespace {
// Parse one param value: a plain number is a static value (the
// backward-compatible form); an object with a "curve" array is a time
// series. Returns false and fills err on any violation.
bool parseParamValue(const json& v, ParamSpec& spec, std::string& err) {
    if (v.is_number()) {
        spec.value = Param::clamp01(v.get<float>());
        return true;
    }
    if (v.is_object() && v.contains("curve") && v["curve"].is_array()) {
        const json& c = v["curve"];
        int64_t last = std::numeric_limits<int64_t>::min();
        for (const auto& kf : c) {
            if (!kf.is_array() || kf.size() != 2 ||
                !kf[0].is_number_integer() || !kf[1].is_number()) {
                err = "curve keyframes must be [frame:int, value:number] pairs";
                return false;
            }
            const int64_t frame = kf[0].get<int64_t>();
            if (frame < 0) {
                err = "curve keyframe frame must be >= 0";
                return false;
            }
            if (frame < last) {
                err = "curve keyframes must be sorted by ascending frame";
                return false;
            }
            last = frame;
            spec.curve.keyframes.emplace_back(frame, Param::clamp01(kf[1].get<float>()));
        }
        if (spec.curve.empty()) {
            err = "curve must have at least one keyframe";
            return false;
        }
        return true;
    }
    return false;
}

bool validateSlot(const json& s, SlotConfig& sc, std::string& err) {
    if (!s.contains("id") || !s["id"].is_string() || s["id"].get<std::string>().empty()) {
        err = "chain slot missing string 'id'";
        return false;
    }
    if (!s.contains("plugin") || !s["plugin"].is_string()) {
        err = "slot '" + sc.id + "' missing string 'plugin'";
        return false;
    }
    sc.pluginPath = s["plugin"].get<std::string>();
    if (s.contains("plugin_id") && s["plugin_id"].is_string())
        sc.pluginId = s["plugin_id"].get<std::string>();
    if (s.contains("enabled") && s["enabled"].is_boolean())
        sc.enabled = s["enabled"].get<bool>();
    if (s.contains("params")) {
        if (!s["params"].is_object()) {
            err = "slot '" + sc.id + "' 'params' must be an object";
            return false;
        }
        for (auto it = s["params"].begin(); it != s["params"].end(); ++it) {
            ParamSpec spec;
            std::string perr;
            if (!parseParamValue(it.value(), spec, perr)) {
                err = "slot '" + sc.id + "' param '" + it.key() + "': " + perr +
                      " (number or {\"curve\": [[frame, value], ...]})";
                return false;
            }
            sc.params.emplace_back(it.key(), std::move(spec));
        }
    }
    // 00044: optional slot type ("source" | "processor"); absent = inferred
    // from note_key (legacy chains keep their behavior byte-identically).
    if (s.contains("type")) {
        if (!s["type"].is_string()) {
            err = "slot '" + sc.id + "' 'type' must be a string";
            return false;
        }
        const std::string t = s["type"].get<std::string>();
        if (t != "source" && t != "processor") {
            err = "slot '" + sc.id + "' 'type' must be 'source' or 'processor'";
            return false;
        }
        sc.type = t;
    }
    // 00041: optional render-side note feed (absent = no note; serialize
    // omits the keys so legacy configs round-trip byte-identical).
    if (s.contains("note_key")) {
        if (!s["note_key"].is_number_integer()) {
            err = "slot '" + sc.id + "' 'note_key' must be an integer 0..127";
            return false;
        }
        const int k = s["note_key"].get<int>();
        if (k < 0 || k > 127) {
            err = "slot '" + sc.id + "' 'note_key' must be 0..127";
            return false;
        }
        sc.noteKey = k;
    }
    if (s.contains("note_vel") && s["note_vel"].is_number_integer()) {
        const int v = s["note_vel"].get<int>();
        sc.noteVel = v < 1 ? 1 : (v > 127 ? 127 : v);
    }
    if (s.contains("note_dur_ms") && s["note_dur_ms"].is_number_integer()) {
        const int d = s["note_dur_ms"].get<int>();
        sc.noteDurMs = d < 0 ? 0 : d;
    }
    return true;
}
}  // namespace

bool parse(const std::string& jsonText, ChainConfig& out, std::string* err) {
    auto fail = [&](const std::string& m) { if (err) *err = m; return false; };
    json j;
    try {
        j = json::parse(jsonText);
    } catch (const json::exception& e) {
        return fail(std::string("invalid JSON: ") + e.what());
    }
    if (!j.is_object()) return fail("root must be a JSON object");
    ChainConfig cfg;
    if (j.contains("sample_rate") && j["sample_rate"].is_number_integer())
        cfg.sampleRate = j["sample_rate"].get<int>();
    if (j.contains("block_size") && j["block_size"].is_number_integer())
        cfg.blockSize = j["block_size"].get<int>();
    if (j.contains("curve_resolution") && j["curve_resolution"].is_number_integer()) {
        const int r = j["curve_resolution"].get<int>();
        if (r < 0) return fail("curve_resolution must be >= 0");
        cfg.curveResolution = r;
    }
    if (j.contains("name") && j["name"].is_string())
        cfg.name = j["name"].get<std::string>();
    if (j.contains("osc") && j["osc"].is_object()) {
        const json& o = j["osc"];
        if (o.contains("port")) {
            if (!o["port"].is_number_integer())
                return fail("osc.port must be an integer");
            const int port = o["port"].get<int>();
            if (port < 0 || port > 65535)
                return fail("osc.port must be in 0..65535");
            cfg.osc.port = port;
        }
        if (o.contains("bind_host") && o["bind_host"].is_string())
            cfg.osc.bindHost = o["bind_host"].get<std::string>();
    }
    if (!j.contains("chain") || !j["chain"].is_array())
        return fail("missing array 'chain'");
    std::vector<std::string> seen;
    for (const auto& s : j["chain"]) {
        if (!s.is_object()) return fail("chain entries must be objects");
        SlotConfig sc;
        std::string e;
        // id is read inside validateSlot; give it a temp for error text
        if (s.contains("id") && s["id"].is_string()) sc.id = s["id"].get<std::string>();
        if (!validateSlot(s, sc, e)) return fail(e);
        if (std::find(seen.begin(), seen.end(), sc.id) != seen.end())
            return fail("duplicate slot id '" + sc.id + "'");
        seen.push_back(sc.id);
        cfg.slots.push_back(std::move(sc));
    }
    out = std::move(cfg);
    return true;
}

bool parseFile(const std::string& path, ChainConfig& out, std::string* err) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        if (err) *err = "cannot open '" + path + "'";
        return false;
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    return parse(ss.str(), out, err);
}

namespace {
// Serialize a ParamSpec back to JSON: static values stay plain numbers
// (byte-compatible with pre-curve configs), curves become
// {"curve": [[frame, value], ...]}.
json paramToJson(const ParamSpec& spec) {
    if (!spec.isCurve())
        return json(spec.value);
    json arr = json::array();
    for (const auto& kf : spec.curve.keyframes)
        arr.push_back(json::array({json(kf.first), json(kf.second)}));
    return json{{"curve", std::move(arr)}};
}
}  // namespace

std::string dump(const ChainConfig& cfg) {
    json j;
    j["sample_rate"] = cfg.sampleRate;
    j["block_size"] = cfg.blockSize;
    if (cfg.curveResolution > 0)
        j["curve_resolution"] = cfg.curveResolution;  // 0 = default, omitted
    if (cfg.osc.port > 0 || cfg.osc.bindHost != OscConfig{}.bindHost) {
        json o;
        o["port"] = cfg.osc.port;
        if (cfg.osc.bindHost != OscConfig{}.bindHost)
            o["bind_host"] = cfg.osc.bindHost;
        j["osc"] = o;
    }
    if (!cfg.name.empty())
        j["name"] = cfg.name;   // omitted when empty (old configs round-trip)
    j["chain"] = json::array();
    for (const auto& s : cfg.slots) {
        json slot;
        slot["id"] = s.id;
        slot["plugin"] = s.pluginPath;
        if (!s.pluginId.empty()) slot["plugin_id"] = s.pluginId;
        slot["enabled"] = s.enabled;
        json p = json::object();
        for (const auto& kv : s.params) p[kv.first] = paramToJson(kv.second);
        if (!p.empty()) slot["params"] = p;
        // 00041: note feed keys omitted when absent (legacy round-trip).
        if (s.noteKey >= 0) {
            slot["note_key"] = s.noteKey;
            slot["note_vel"] = s.noteVel;
            if (s.noteDurMs > 0) slot["note_dur_ms"] = s.noteDurMs;
        }
        // 00044: explicit type round-trips; absent (inferred) stays omitted
        // so legacy configs serialize byte-identically.
        if (!s.type.empty()) slot["type"] = s.type;
        j["chain"].push_back(slot);
    }
    return j.dump(2);
}

ChainConfig merge(const ChainConfig& base, const ChainConfig& overrideCfg) {
    ChainConfig out = base;
    out.sampleRate = overrideCfg.sampleRate > 0 ? overrideCfg.sampleRate : base.sampleRate;
    out.blockSize = overrideCfg.blockSize > 0 ? overrideCfg.blockSize : base.blockSize;
    // curve_resolution: a positive override wins; 0 in the override means
    // "not specified" — the base's resolution is kept.
    if (overrideCfg.curveResolution > 0)
        out.curveResolution = overrideCfg.curveResolution;
    // name: a non-empty override wins; empty keeps the base (same convention).
    if (!overrideCfg.name.empty()) out.name = overrideCfg.name;
    // OSC: same convention as sampleRate/blockSize — 0 / default value in the
    // override means "not specified", so the base keeps its server settings.
    if (overrideCfg.osc.port > 0) out.osc.port = overrideCfg.osc.port;
    if (overrideCfg.osc.bindHost != OscConfig{}.bindHost)
        out.osc.bindHost = overrideCfg.osc.bindHost;

    // Build result slot list: keep base order, apply overrides by id, add new.
    std::vector<SlotConfig> result;
    result.reserve(base.slots.size() + overrideCfg.slots.size());
    for (const auto& bs : base.slots) {
        SlotConfig s = bs;
        for (const auto& os : overrideCfg.slots) {
            if (os.id == bs.id) {
                s = os;
                // merge param maps: override wins per-param, base extras kept
                s.params.clear();
                for (const auto& kv : bs.params)
                    if (!os.hasParam(kv.first)) s.params.push_back(kv);
                for (const auto& kv : os.params) s.params.push_back(kv);
                break;
            }
        }
        result.push_back(std::move(s));
    }
    for (const auto& os : overrideCfg.slots) {
        if (std::find_if(result.begin(), result.end(),
                         [&](const SlotConfig& r) { return r.id == os.id; }) == result.end())
            result.push_back(os);
    }
    out.slots = std::move(result);
    return out;
}

}  // namespace config
}  // namespace heddle
