#include "../src/SmartHomePolicy.h"
#include <cassert>
#include <cstdio>
using namespace SmartHomePolicy;
int main() {
  assert(stringToSign("GET", emptyBodySha256, "/v1.0/token?grant_type=1") ==
         std::string("GET\n") + emptyBodySha256 + "\n\n/v1.0/token?grant_type=1");
  assert(signPayload("cid", "", "1700000000000", "", "S") == "cid1700000000000S");
  assert(signPayload("cid", "tok", "1", "n", "S") == "cidtok1nS");
  assert(validClientId("wrf5kxxeewp8qw5a9ywv") && !validClientId("short") && !validClientId("wrf5kxxeewp8qw5a9yw!"));
  assert(validClientSecret(std::string(32, 'a')) && !validClientSecret("abc"));
  assert(normalize("Living Room  Table!") == "living room table");
  assert(normalize("Släck KÖKET") == "slack koket");

  std::vector<Device> d = {
    {"a", "Living Room Table", "dj"}, {"b", "Living Room Desk Light", "dj"}, {"c", "Kitchen LED", "dd"},
    {"d", "Kitchen Corner", "dj"}, {"e", "Outdoor Remote Socket GP120", "cz"}, {"f", "Living Room Reading Light", "dj"},
  };
  assert(selectTargets(d, "Living Room Table").size() == 1);           // exact name only
  assert(selectTargets(d, "living room").size() == 3);
  assert(selectTargets(d, "kitchen lights").size() == 2);
  assert(selectTargets(d, "all").size() == 6);                          // everything incl. sockets
  assert(selectTargets(d, "alla lamporna").size() == 5);                // lights only
  assert(selectTargets(d, "lights").size() == 5);
  assert(selectTargets(d, "garage").empty());
  assert(selectTargets(d, "").empty());
  assert(selectTargets(d, "outdoor").size() == 1);
  // v90: whole-house targets need the user's own words to mention lamps or "all".
  assert(broadTarget("lights") && broadTarget("all") && broadTarget("alla lamporna") && broadTarget("the lights"));
  assert(!broadTarget("Kitchen LED") && !broadTarget("living room") && !broadTarget(""));
  assert(!mentionsLightsOrAll("listening Babbo Sarabanda"));             // the v88 reboot noise
  assert(!mentionsLightsOrAll("Ändra färgen till gul"));
  assert(mentionsLightsOrAll("Sätt alla lampor på 10%") && mentionsLightsOrAll("tänd lamporna"));
  // v94: scenes need their name (or lights) in the user's own latest words.
  assert(!sceneMentioned("dans ma ville", "Hallamporna på"));
  assert(sceneMentioned("kör hallamporna", "Hallamporna på") && sceneMentioned("hallampan tack", "Hallamporna på"));
  assert(!sceneMentioned("", "Hallamporna på") && !sceneMentioned("på", "Hallamporna på"));
  assert(mentionsLightsOrAll("släck") && mentionsLightsOrAll("skru på alle lysene") && mentionsLightsOrAll("turn on the lights"));
  // v90: Tuya job time budget.
  { auto t = timeoutsFor(10000); assert(!t.skip && t.retry && t.connectMs == 8000 && t.readMs == 10000 && t.handshakeS == 8); }
  { auto t = timeoutsFor(2500); assert(!t.skip && !t.retry && t.connectMs == 2500 && t.handshakeS == 2); }
  { auto t = timeoutsFor(60000); assert(t.connectMs == 8000 && t.readMs == 12000); }
  assert(timeoutsFor(1000).skip);

  assert(std::string(switchCode("dj")) == "switch_led" && std::string(switchCode("cz")) == "switch_1");
  assert(std::string(switchCode("cz", true)) == "switch_led");
  assert(commandBody("on", "dj", 0, "") == "{\"commands\":[{\"code\":\"switch_led\",\"value\":true}]}");
  assert(commandBody("off", "cz", 0, "") == "{\"commands\":[{\"code\":\"switch_1\",\"value\":false}]}");
  assert(commandBody("brightness", "cz", 50, "").empty());            // sockets cannot dim
  assert(commandBody("brightness", "dj", 0, "").empty());
  assert(brightnessValue(1) == 10 && brightnessValue(100) == 1000 && brightnessValue(50) == 500);
  assert(commandBody("brightness", "dj", 100, "").find("\"bright_value_v2\",\"value\":1000") != std::string::npos);
  assert(commandBody("color", "dj", 0, "blå").find("\"h\":240,\"s\":1000,\"v\":1000") != std::string::npos);
  assert(commandBody("color", "dj", 0, "magenta-ish").empty());
  assert(hueFor("Röd") == 0 && hueFor("grön") == 120);
  assert(validAction("list") && validAction("scene") && !validAction("toggle"));
  {
    std::vector<Device> h = {{"a","Bedroom LED","dd"},{"b","Work LED","dd"},{"c","Hallway Switch","cz"},{"d","Work Room Switch","cz"},{"e","Kitchen Corner","dj"}};
    assert(selectTargetsMulti(h, "led-lamporna switch").size() == 4);   // the failing v43 request
    assert(selectTargetsMulti(h, "Bedroom LED, Hallway Switch").size() == 2);
    assert(selectTargetsMulti(h, "kitchen och hallway").size() == 2);
    assert(selectTargetsMulti(h, "led garage").empty());               // unknown word: nothing
    assert(selectTargetsMulti(h, "Work LED").size() == 1);             // strict still wins
    assert(selectTargetsMulti(h, "work").size() == 2);
    std::vector<Scene> sc;
    for (const char* n : {"Kvällsmys", "Släck allt", "God natt"}) assert(upsertScene(sc, {n, {{"Work LED", "off", "", 0}}}).empty());
    assert(selectScene(sc, "släck allt") == 1);
    assert(selectScene(sc, "kvallsmys scenen") == 0);
    assert(selectScene(sc, "god") == 2);
    assert(selectScene(sc, "disco") == -1 && selectScene(sc, "") == -1);
    assert(selectScene(sc, "kör kvällsmys") == 0);
    assert(selectScene(sc, "scenen") == -1);                           // filler only matches nothing
    // v105: owner's Smart Life bridge scenes; "tänd main lights" has no device but a "Main på" scene.
    std::vector<Scene> br;
    for (const char* n : {"Hallamporna på", "Hallampor av", "Main på", "Main av", "Sovrummet på", "Sovrummet av", "Work on", "Work off"})
      assert(upsertScene(br, {n, {{"Outdoor Remote Socket GP120", "on", "", 0}}}).empty());
    std::vector<Device> owner = {{"a","Outdoor Remote Socket GP120","cz"},{"b","Bedroom Close Switch","cz"},{"c","Hallway Entry Filament","dj"}};
    assert(selectTargetsMulti(owner, "main lights").empty());          // why the fallback is needed
    assert(sceneForSwitch(br, "main lights", true) == 2);
    assert(sceneForSwitch(br, "Main", false) == 3);
    assert(sceneForSwitch(br, "main belysningen", false) == 3);
    assert(sceneForSwitch(br, "sovrummet", true) == 4 && sceneForSwitch(br, "sovrummet", false) == 5);
    assert(sceneForSwitch(br, "hall", true) == 0 && sceneForSwitch(br, "hall", false) == 1);   // prefix
    assert(sceneForSwitch(br, "work lights", false) == 7);              // English on/off suffix
    assert(sceneForSwitch(br, "lights", true) == -1 && sceneForSwitch(br, "all", false) == -1);  // never whole house
    assert(sceneForSwitch(br, "kitchen", true) == -1 && sceneForSwitch(br, "ma", true) == -1);   // unknown / too short
    assert(sceneForSwitch(br, "main sovrummet", true) == -1);           // two rooms: not a single scene
    std::vector<Scene> amb;
    for (const char* n : {"Main på", "Mainroom på"}) assert(upsertScene(amb, {n, {{"x", "on", "", 0}}}).empty());
    assert(sceneForSwitch(amb, "main", true) == 0);                      // exact word wins over prefix "Mainroom"
    assert(sceneForSwitch(amb, "mai", true) == -1);                      // two prefix matches: ambiguous
    // local scene validation and storage rules
    assert(sceneError({"Mys", {{"Work LED", "brightness", "", 30}, {"Kitchen LED", "color", "blå", 0}}}).empty());
    assert(sceneError({"", {{"Work LED", "on", "", 0}}}) == "scene_name_missing");
    assert(sceneError({"Mys", {}}) == "scene_has_no_devices");
    assert(sceneError({"Mys", {{"Work LED", "brightness", "", 0}}}) == "scene_brightness_invalid");
    assert(sceneError({"Mys", {{"Work LED", "brightness", "", 101}}}) == "scene_brightness_invalid");
    assert(sceneError({"Mys", {{"Work LED", "color", "magenta-ish", 0}}}) == "scene_color_invalid");
    assert(sceneError({"Mys", {{"Work LED", "toggle", "", 0}}}) == "scene_action_invalid");
    assert(sceneError({std::string(41, 'a'), {{"Work LED", "on", "", 0}}}) == "scene_name_too_long");
    Scene big{"Stor", {}}; for (int i = 0; i < 17; ++i) big.steps.push_back({"Work LED", "on", "", 0});
    assert(sceneError(big) == "scene_too_many_devices");
    assert(upsertScene(sc, {"god natt", {{"Bedroom LED", "off", "", 0}}}).empty() && sc.size() == 3);  // replaces
    assert(sc[2].steps[0].device == "Bedroom LED");
    std::vector<Scene> full; for (int i = 0; i < 20; ++i) assert(upsertScene(full, {"s" + std::to_string(i), {{"x", "on", "", 0}}}).empty());
    assert(upsertScene(full, {"extra", {{"x", "on", "", 0}}}) == "too_many_scenes");
    assert(removeScene(sc, "GOD NATT") && sc.size() == 2 && !removeScene(sc, "disco"));
    assert(deviceIndex(h, "work led") == 1 && deviceIndex(h, "work") == -1);
    assert(retryAfterClockSync(1013) && !retryAfterClockSync(1010));
  }
  assert(std::string(errorForCode(1004)) == "tuya_sign_invalid_check_secret");
  assert(std::string(errorForCode(1106)) == "tuya_permission_denied");
  assert(std::string(errorForCode(0)).empty());
  assert(retryWithAlternateSwitch(2008) && !retryWithAlternateSwitch(1004));
  std::puts("smart_home_policy ok");
}
