#include "Personality.h"
#include "SafetyPolicy.h"
#include "VoicePolicy.h"
using namespace PersonalityPolicy;
namespace {
constexpr const char* kPath = "/personality.json";
Settings g;
fs::FS* gFs = nullptr;

String hex(uint32_t v) { char b[8]; snprintf(b, sizeof b, "#%06lX", static_cast<unsigned long>(v & 0xFFFFFF)); return b; }
String ledText(const Led& l) {
  switch (l.kind) {
    case LedKind::Off: return "off";
    case LedKind::Solid: return "solid:" + hex(l.rgb);
    case LedKind::Pulse: return "pulse:" + hex(l.rgb);
    default: return "default";
  }
}
// Apply JSON onto `s`; missing keys keep current values.
String apply(JsonVariantConst in, Settings& s) {
  auto secs = [&](const char* k, uint16_t& dst) -> bool {
    if (in[k].isNull()) return true;
    if (!in[k].is<long>() || !validSeconds(in[k].as<long>())) return false;
    dst = in[k].as<long>(); return true;
  };
  auto bright = [&](const char* k, uint8_t& dst) -> bool {
    if (in[k].isNull()) return true;
    if (!in[k].is<long>() || !validBrightness(in[k].as<long>())) return false;
    dst = in[k].as<long>(); return true;
  };
  auto flag = [&](const char* k, bool& dst) -> bool {
    if (in[k].isNull()) return true;
    if (!in[k].is<bool>()) return false;
    dst = in[k].as<bool>(); return true;
  };
  if (!secs("sleep_after_s", s.sleepAfterS) || !secs("screen_off_after_s", s.screenOffAfterS)) return "invalid_seconds";
  if (!bright("awake_brightness", s.awakeBrightness) || !bright("sleep_brightness", s.sleepBrightness)) return "invalid_brightness";
  if (!flag("sleep_face", s.sleepFace) || !flag("subtitles", s.subtitles) || !flag("listen_cue", s.listenCue) ||
      !flag("touch_menu", s.touchMenu) || !flag("nod_on_start", s.nodOnStart) ||
      !flag("status_text", s.statusText) || !flag("listening_waves", s.listeningWaves) ||
      !flag("eyebrows", s.eyebrows) || !flag("cheeks", s.cheeks) || !flag("wake_word", s.wakeWord) ||
      !flag("search_parallel_connect", s.searchParallelConnect) ||
      !flag("google_search", s.googleSearch) || !flag("live_resume", s.liveResume) ||
      !flag("wake_near_miss_log", s.wakeNearMissLog) || !flag("sd_log", s.sdLog)) return "invalid_flag";
  if (!in["wake_threshold_milli"].isNull()) {
    if (!in["wake_threshold_milli"].is<long>() || !WakeWordPolicy::validThresholdMilli(in["wake_threshold_milli"].as<long>())) return "invalid_wake_threshold";
    s.wakeThresholdMilli = in["wake_threshold_milli"].as<long>();
  }
  if (!in["wake_model"].isNull()) {  // v112 (task 28)
    const char* m = in["wake_model"].is<const char*>() ? in["wake_model"].as<const char*>() : nullptr;
    if (!m || (m[0] && !MicroWakePolicy::validName(m))) return "invalid_wake_model";
    std::snprintf(s.wakeModel, sizeof s.wakeModel, "%s", m);
  }
  if (!in["wake_cutoff_milli"].isNull()) {
    if (!in["wake_cutoff_milli"].is<long>() || !MicroWakePolicy::validCutoffMilli(in["wake_cutoff_milli"].as<long>())) return "invalid_wake_cutoff";
    s.wakeCutoffMilli = in["wake_cutoff_milli"].as<long>();
  }
  if (!in["voice"].isNull()) {  // v123: profile look key
    const char* v = in["voice"].is<const char*>() ? in["voice"].as<const char*>() : nullptr;
    if (!VoicePolicy::valid(v)) return "invalid_voice";
    std::snprintf(s.voice, sizeof s.voice, "%s", v);
  }
  if (!in["content_mode"].isNull()) {  // v123: profile look key
    if (!in["content_mode"].is<const char*>() || !SafetyPolicy::parseContentMode(in["content_mode"].as<const char*>(), s.freeContent)) return "invalid_content_mode";
  }
  if (!in["start_backlog_speed"].isNull()) {
    if (!in["start_backlog_speed"].is<long>() || !ConversationStartPolicy::validBacklogSpeed(in["start_backlog_speed"].as<long>())) return "invalid_backlog_speed";
    s.startBacklogSpeed = in["start_backlog_speed"].as<long>();
  }
  JsonVariantConst leds = in["led"], eyes = in["eye"];
  for (uint8_t i = 0; i < StateCount; ++i) {
    JsonVariantConst l = leds[kStateKeys[i]];
    if (!l.isNull() && (!l.is<const char*>() || !parseLed(l.as<const char*>(), s.led[i]))) return "invalid_led";
    JsonVariantConst e = eyes[kStateKeys[i]];
    if (!e.isNull() && (!e.is<const char*>() || !parseEye(e.as<const char*>(), s.eye[i]))) return "invalid_eye_color";
  }
  return "";
}
}  // namespace

namespace Personality {
const Settings& get() { return g; }

void begin(fs::FS& fs) {
  gFs = &fs;
  if (!fs.exists(kPath)) return;
  File f = fs.open(kPath, FILE_READ);
  if (!f) return;
  JsonDocument doc;
  if (deserializeJson(doc, f) == DeserializationError::Ok) {
    Settings s = g;
    String err = apply(doc.as<JsonVariantConst>(), s);
    if (!err.length()) g = s;
    Serial.printf("Personality: loaded %s\n", err.length() ? err.c_str() : "ok");
  }
  f.close();
}

void toJson(JsonObject o) {
  o["sleep_after_s"] = g.sleepAfterS;
  o["screen_off_after_s"] = g.screenOffAfterS;
  o["sleep_face"] = g.sleepFace;
  o["awake_brightness"] = g.awakeBrightness;
  o["sleep_brightness"] = g.sleepBrightness;
  o["subtitles"] = g.subtitles;
  o["listen_cue"] = g.listenCue;
  o["touch_menu"] = g.touchMenu;
  o["nod_on_start"] = g.nodOnStart;
  o["status_text"] = g.statusText;
  o["listening_waves"] = g.listeningWaves;
  o["eyebrows"] = g.eyebrows;
  o["cheeks"] = g.cheeks;
  o["wake_word"] = g.wakeWord;
  o["wake_threshold_milli"] = g.wakeThresholdMilli;
  o["wake_near_miss_log"] = g.wakeNearMissLog;
  o["wake_model"] = static_cast<const char*>(g.wakeModel);
  o["wake_cutoff_milli"] = g.wakeCutoffMilli;
  o["start_backlog_speed"] = g.startBacklogSpeed;
  o["search_parallel_connect"] = g.searchParallelConnect;
  o["google_search"] = g.googleSearch;
  o["live_resume"] = g.liveResume;
  o["sd_log"] = g.sdLog;
  o["voice"] = static_cast<const char*>(g.voice);
  o["content_mode"] = g.freeContent ? SafetyPolicy::kFree : SafetyPolicy::kStandard;
  JsonObject led = o["led"].to<JsonObject>();
  JsonObject eye = o["eye"].to<JsonObject>();
  for (uint8_t i = 0; i < StateCount; ++i) {
    led[kStateKeys[i]] = ledText(g.led[i]);
    eye[kStateKeys[i]] = g.eye[i] == kNoColor ? String("default") : hex(g.eye[i]);
  }
}

String update(JsonVariantConst in) {
  Settings s = g;
  String err = apply(in, s);
  if (err.length()) return err;
  if (gFs) {
    JsonDocument doc;
    Settings old = g; g = s; toJson(doc.to<JsonObject>()); g = old;
    File f = gFs->open(kPath, FILE_WRITE);
    if (!f) return "save_failed";
    bool ok = serializeJson(doc, f) > 0;
    f.close();
    if (!ok) return "save_failed";
  }
  g = s;
  Serial.println("Personality: saved and applied");
  return "";
}
}  // namespace Personality
