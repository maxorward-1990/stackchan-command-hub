"""v122 source-boundary checks: tool results and sources page never stay in internal RAM; hardware unverified."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
src = lambda n: (root / 'src' / n).read_text(encoding='utf-8')
web, vis, home, live = src('WebResearch.cpp'), src('InternetVisual.cpp'), src('SmartHome.cpp'), src('GeminiLiveProbe.cpp')
assert 'inline void releaseString(String& s) { String dead(std::move(s)); }' in src('StringRelease.h')
# `= ""` keeps an Arduino String's buffer: results are released, never emptied in place.
for text in (web, vis, home):
    assert "result = \"\"; " not in text.replace("    result = \"\"; serializeJson", "") and "completedResult = \"\"" not in text
assert 'value = std::move(result); releaseString(result);' in web
assert 'result = std::move(completedResult); releaseString(completedResult);' in vis
assert 'v = std::move(result); releaseString(result);' in home
# The sources page is kept in PSRAM, not in a String.
assert 'static String apiKey, pendingQuery, result;' in web and 'lastPage =' not in web
assert 'heap_caps_malloc(page.length() + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)' in web
assert 'releaseString(transcript_output_buffer_);' in live
print('v122 wiring passed (hardware unverified)')
