#include "Reactions.h"
#include "LiveSetupMemory.h"
using namespace ReactionPolicy;
namespace {
constexpr const char* kPath = "/reactions.json";
Table g;
fs::FS* gFs = nullptr;

String parse(JsonVariantConst in, Table& t) {
  if (!in.is<JsonObjectConst>()) return "invalid_reactions";
  for (JsonPairConst kv : in.as<JsonObjectConst>()) if (eventIndex(kv.key().c_str()) < 0) return "unknown_event";
  for (uint8_t e = 0; e < EventCount; ++e) {
    JsonVariantConst r = in[kEventKeys[e]];
    t.r[e] = Reaction{};
    if (r.isNull()) continue;
    if (!r.is<JsonObjectConst>()) return "invalid_reaction";
    const int em = r["emotion"].isNull() ? 0 : emotionIndex(r["emotion"] | "");
    const int ge = r["gesture"].isNull() ? 0 : gestureIndex(r["gesture"] | "");
    const int ti = r["timing"].isNull() ? During : timingIndex(r["timing"] | "");  // v102; absent = as before
    if (em < 0) return "invalid_emotion";
    if (ti < 0) return "invalid_timing";
    if (ge < 0 || !allowed(static_cast<Event>(e), ge, ti)) return "invalid_gesture";
    t.r[e].emotion = em; t.r[e].gesture = ge; t.r[e].timing = ti;
  }
  return "";
}
void write(JsonObject o, const Table& t) {
  for (uint8_t e = 0; e < EventCount; ++e) {
    JsonObject r = o[kEventKeys[e]].to<JsonObject>();
    r["emotion"] = kEmotions[t.r[e].emotion];
    r["gesture"] = kGestures[t.r[e].gesture];
    r["timing"] = kTimings[t.r[e].timing];
  }
}
}  // namespace

namespace Reactions {
const Table& get() { return g; }

void begin(fs::FS& fs) {
  gFs = &fs;
  if (!fs.exists(kPath)) { Serial.println("Reactions: none (neutral)"); return; }
  File f = fs.open(kPath, FILE_READ);
  if (!f) return;
  LiveSetupAllocator allocator;  // PSRAM: keep internal RAM for TLS
  JsonDocument doc(&allocator);
  Table t;
  String err = deserializeJson(doc, f) ? String("invalid_json") : parse(doc.as<JsonVariantConst>(), t);
  f.close();
  if (!err.length()) g = t;
  Serial.printf("Reactions: loaded %s%s\n", err.length() ? err.c_str() : "ok", g.empty() ? " (neutral)" : "");
}

void toJson(JsonObject o) { write(o, g); }

String update(JsonVariantConst in) {
  Table t;
  String err = parse(in, t);
  if (err.length()) return err;
  if (gFs) {
    LiveSetupAllocator allocator;
    JsonDocument doc(&allocator);
    write(doc.to<JsonObject>(), t);
    File f = gFs->open(kPath, FILE_WRITE);
    if (!f) return "save_failed";
    const bool ok = serializeJson(doc, f) > 0;
    f.close();
    if (!ok) return "save_failed";
  }
  g = t;
  Serial.printf("Reactions: saved and applied%s\n", g.empty() ? " (neutral)" : "");
  return "";
}
}  // namespace Reactions
