"""v105 source-boundary checks (no hardware): Tuya worker stack in PSRAM, reused, logged to the ring log."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
home = (root / 'src/SmartHome.cpp').read_text(encoding='utf-8')
version = (root / 'src/FirmwareVersion.h').read_text(encoding='utf-8')

# One reusable worker with a PSRAM stack: per-job xTaskCreate/vTaskDelete leaked ~3.2 KiB internal RAM
# per Tuya call and its 10 KiB internal stack failed while WakeNet was loaded.
assert 'xTaskCreate(' not in home
assert 'vTaskDelete(' not in home
assert 'WebResearchMemory::createWorker(worker, &workerTask, "smart-home")' in home
assert 'ulTaskNotifyTake(pdTRUE, portMAX_DELAY);' in home and 'xTaskNotifyGive(workerTask);' in home
# Every job leaves a heap trace on the SD ring log (no device names, no keys).
assert 'RingLog::note("[HOME] op=%s ok=%d ms=%lu internal_before=%u internal_after=%u internal_largest=%u' in home
assert 'custom-v105' in version
print('v105 wiring ok')
