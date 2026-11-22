"""Check packet validation and that stale/error values never remain live."""
import importlib.util
from pathlib import Path
import time

path = Path(__file__).resolve().parents[1] / "apps/dht11-dashboard/collector.py"
spec = importlib.util.spec_from_file_location("collector", path)
collector = importlib.util.module_from_spec(spec)
spec.loader.exec_module(collector)
state = collector.Readings()
state.connection(True)
assert state.snapshot()["state"] == "waiting"
assert state.ingest(b'{"type":"dht11","seq":1,"uptime_ms":2000,"ok":true,"temperature_c":25,"humidity_pct":48}')
assert state.snapshot()["temperature_c"] == 25
assert not state.ingest(b'{"type":"dht11","seq":2,"uptime_ms":4000,"ok":true,"temperature_c":NaN,"humidity_pct":48}')
assert not state.ingest(b'{"type":"dht11","seq":2,"uptime_ms":4000,"ok":false,"extra":NaN}')
state.received_at = time.monotonic() - 7
assert state.snapshot()["state"] == "stale"
assert state.snapshot()["temperature_c"] is None
assert state.ingest(b'{"type":"dht11","seq":2,"uptime_ms":4000,"ok":false,"error":"DHT_READ_FAILED"}')
assert state.snapshot()["state"] == "sensor_error"
assert state.snapshot()["humidity_pct"] is None
assert not state.ingest(b'{"type":"dht11","seq":2,"uptime_ms":4000,"ok":false}')
state.connection(False)
assert state.snapshot()["state"] == "offline"
assert state.snapshot()["temperature_c"] is None
state.connection(False, wrong_port=True)
assert state.snapshot()["state"] == "wrong_port"
assert state.snapshot()["temperature_c"] is None
print("PASS: packet validation, duplicate rejection, timeout, sensor failure and disconnect")
