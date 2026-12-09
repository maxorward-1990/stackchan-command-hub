"""Source-boundary checks; these do not simulate actual TLS or hardware."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
search = (root / 'src/WebResearch.cpp').read_text()
main = (root / 'src/main.cpp').read_text()
live = (root / 'src/GeminiLiveProbe.cpp').read_text()
start = search.split('bool start(const String& query)', 1)[1].split('bool takeResult', 1)[0]
# The hook may cancel search/Live. It must run before reservation, outside the mutex,
# and every raw/API/voice call is forced through it before a worker notification.
assert 'if (!allowed || !prepareSearch) return false;' in start
assert start.index('xSemaphoreGive(mutex);') < start.index('prepareSearch();')
assert start.index('prepareSearch();') < start.index('state.start(pendingToken)') < start.index('xTaskNotifyGive(task)')
prepare = main.split('WebResearch::setPrepare([]()', 1)[1].split('});', 1)[0]
assert prepare.index('WakeWord::stop()') < prepare.index('gemini.disconnect')
assert 'client.setCACert(kTavilyRoots)' in search
assert 'setInsecure' not in search
connect = live.split('bool GeminiLiveProbe::connect()', 1)[1].split('void GeminiLiveProbe::disconnect', 1)[0]
# Only the search handoff's own parallel reconnect (v97) may open Live while Tavily runs.
assert 'if ((WebResearch::busy() || InternetVisual::busy()) && !(parallel_live_ && search_handoff_.stage == SearchHandoffPolicy::Stage::Searching))' in connect
assert 'w.search = WebResearch::busy() || ' in main  # v75+: Tuya/Commons also block wake listening
assert 'w.conversation = busy || gemini.isConnecting();' in main
dispatch = live.split('void GeminiLiveProbe::loop()', 1)[1].split('\n  drainWsEvents();\n  pumpAudio();', 1)[0]
assert 'WebResearch::start(query)' in dispatch and 'buildSearchAnswer(result)' in dispatch
tool = live.split('if (toolName == "search_web")', 1)[1].split('if (toolName == "control_lights")', 1)[0]
assert 'search_handoff_.queue(' in tool and 'WebResearch::start(' not in tool
disconnect = live.split('void GeminiLiveProbe::disconnect(', 1)[1].split('void GeminiLiveProbe::loop', 1)[0]
assert 'parallel_live_ = false;' in disconnect
searching = dispatch.split('Stage::Searching) {', 1)[1]
assert searching.index('if (parallel_live_) drainWsEvents();') < searching.index('WebResearch::takeResult(result)')
assert searching.index('buildSearchAnswer(result)') < searching.index('if (isReady())') < searching.index('sendSearchAnswer();')
closed = live.split('case WStype_DISCONNECTED: {', 1)[1]
assert closed.index('parallel_live_ && self_->search_handoff_.stage == SearchHandoffPolicy::Stage::Searching') < closed.index('search_handoff_.cancel()')
assert 'Personality::get().searchParallelConnect' in dispatch
assert 'search_handoff_.cancel()' in disconnect and 'heap_caps_free(handoff_packet_)' in disconnect
assert 'WebResearch::cancel()' in disconnect and 'clearWsQueues(true)' in disconnect
# v99 (task 14): Wikipedia/Commons go through the same handoff, Live closed first; v119 parallel only with visualParallelDmaLargest headroom.
visual = live.split('if (toolName == "lookup_wikipedia"', 1)[1].split('if (toolName == "search_web")', 1)[0]
assert 'SearchHandoffPolicy::Kind::Visual' in visual and 'InternetVisual::start(' not in visual
queued = dispatch.split('Stage::Queued) {', 1)[1].split('Stage::Searching) {', 1)[0]
assert queued.index('disconnect(true, "thinking")') < queued.index('InternetVisual::start(tool')
assert 'SearchHandoffPolicy::parallelAllowed(kind, largestDma, tool == "search_internet_images"' in queued and 'dma_largest' in queued
assert 'InternetVisual::takeResult(result)' in searching
assert '[LIVE] dropped while active' in closed
print('Search preparation, verified TLS, deferred dispatch, reconnect and cancellation wiring passed (hardware unverified)')