"""v114 source checks (no hardware): Wi-Fi direct CORS only for the hub, NFC link carries the robot IP, TCP window."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
web = (root / 'src/WebConfigServer.cpp').read_text(encoding='utf-8')
main = (root / 'src/main.cpp').read_text(encoding='utf-8')
ini = (root / 'platformio.ini').read_text(encoding='utf-8')

assert 'kHubOrigin = "https://maxorward-1990.github.io"' in web
cors = web.split('void WebConfigServer::corsHeaders() {', 1)[1].split('\n}\n', 1)[0]
assert 'if (server_.header("Origin") != kHubOrigin) return;' in cors  # no wildcard, other sites get nothing
assert '"*"' not in cors
assert 'server_.collectHeaders(headers, 2);' in web and '"Origin"' in web
assert 'if (server_.method() == HTTP_OPTIONS) { corsHeaders(); server_.send(204); return; }' in web
reply = web.split('void WebConfigServer::reply(int code, const char* type, const String& body) {', 1)[1].split('\n}\n', 1)[0]
assert 'corsHeaders(); server_.send(code, type, body);' in reply

assert 'nfcUrl += "&robot=" + WiFi.localIP().toString();' in main
# Longest URL must fit the NTAG213 tag (136 chars after "https://").
longest = 'maxorward-1990.github.io/stackchan-command-hub/?via=nfc&robot=255.255.255.255'
assert len(longest) <= 136, len(longest)

assert 'CONFIG_LWIP_TCP_WND_DEFAULT=32768' in ini and 'CONFIG_LWIP_TCP_SND_BUF_DEFAULT=16384' in ini and 'CONFIG_LWIP_TCP_RECVMBOX_SIZE=16' in ini
assert 'CONFIG_BT_NIMBLE' not in ini  # v113 flags gave no gain
print('v114 wiring ok')

# Commons/Wikipedia results must not fragment internal RAM (malloc <= 4 KB is internal): PSRAM JSON + cache.
visual = (root / 'src/InternetVisual.cpp').read_text(encoding='utf-8')
assert 'static JsonDocument candidateDoc(&psramJson);' in visual
assert 'struct Candidate' not in visual
assert 'JsonDocument doc(&psramJson);' in visual and 'JsonDocument args(&psramJson), response(&psramJson);' in visual
assert 'JsonDocument doc;' not in visual and 'JsonDocument response;' not in visual
print('v114 visual memory ok')
