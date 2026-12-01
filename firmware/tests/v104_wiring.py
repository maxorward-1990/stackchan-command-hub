"""v104 source-boundary checks (no hardware): visual worker stack, camera turn order, typed-turn language."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
visual = (root / 'src/InternetVisual.cpp').read_text(encoding='utf-8')
bridge = (root / 'src/GeminiToolBridge.cpp').read_text(encoding='utf-8')
live = (root / 'src/GeminiLiveProbe.cpp').read_text(encoding='utf-8')
mem = (root / 'src/WebResearchMemory.h').read_text(encoding='utf-8')

# Wikipedia/Commons worker: one reusable task whose stack is in PSRAM, never an internal-RAM xTaskCreate.
assert 'xTaskCreate(' not in visual
assert 'WebResearchMemory::createWorker(worker, &task, "internet-visual")' in visual
assert 'vTaskDelete(' not in visual
assert 'MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT' in mem and 'xTaskCreateWithCaps(fn, name,' in mem

# Camera tool: the image only joins the context; the toolResponse starts the answer.
assert 'sendImageTurn(imageBase64, prompt, false)' in bridge
image = live.split('bool GeminiLiveProbe::sendImageTurn(', 1)[1].split('\n}\n', 1)[0]
assert '"\\"}}]}],\\"turnComplete\\":false}}"' in image

# Typed/USB questions count as the user's own words for the search reply language.
text = live.split('bool GeminiLiveProbe::requestTextTurn(', 1)[1].split('\n}\n', 1)[0]
assert 'rememberUtterance(trimmed.c_str());' in text
print('v104 wiring ok')
