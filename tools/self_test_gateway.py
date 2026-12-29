"""Offline V8 regression test. Uses only local loopback and fake model responses.
No real API calls, no credentials, no participant data, no paid usage.
"""
import contextlib
import importlib.util
import io
import json
from pathlib import Path
import struct
import threading
import urllib.error
import urllib.request
from unittest.mock import patch

ROOT = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location("ballono_v8_under_test", ROOT / "ballono_gateway_v8.py")
g = importlib.util.module_from_spec(spec)
spec.loader.exec_module(g)

t_spec = importlib.util.spec_from_file_location("ballono_test_client", ROOT / "tools" / "ballono_gateway_test.py")
client = importlib.util.module_from_spec(t_spec)
t_spec.loader.exec_module(client)

TOKEN = "offline-mock-only-not-a-real-token"
PCM = b"\x00\x00" * 80
JPEG = b"\xff\xd8\x01\xff\xd9"
AUDIO = b"\x00\x01" * 4


class Upstream(io.BytesIO):
    headers = {"Content-Type": "application/octet-stream"}


def main():
    g.DEVICE_TOKEN = TOKEN
    server = g.ThreadingHTTPServer(("127.0.0.1", 0), g.BallonoHandler)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    base = f"http://127.0.0.1:{server.server_port}"
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))

    def request(path, body=None, ctype="application/json", auth=True):
        hdr = {"Content-Type": ctype}
        if auth:
            hdr["X-Ballono-Token"] = TOKEN
        with opener.open(urllib.request.Request(base + path, data=body, headers=hdr), timeout=3) as r:
            return r.headers, r.read()

    try:
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()), \
                patch.object(g, "deepseek_chat", lambda text, history: "synthetic mock reply"), \
                patch.object(g, "deepseek_vision", lambda jpeg: "synthetic mock image"), \
                patch.object(g, "deepseek_asr", lambda audio: {"text":"synthetic test speech","duration_ms":5}), \
                patch.object(g, "deepseek_multimodal_chat", lambda text, jpeg, history: "synthetic fused reply"), \
                patch.object(g, "deepseek_tts", lambda text: AUDIO):
            status = json.loads(request("/")[1])
            assert status["status"] == "online" and status["version"] == "8"
            client.expected_error(base, None, 401)
            client.expected_error(base, TOKEN, 400)
            reply = json.loads(request("/chat", b'{"message":"synthetic test"}')[1])
            assert reply["reply"] == "synthetic mock reply" and reply["memory_turns"] == 1
            assert json.loads(request("/asr", PCM, "application/octet-stream")[1])["text"] == "synthetic test speech"
            assert json.loads(request("/vision", JPEG, "image/jpeg")[1])["description"] == "synthetic mock image"
            fused = struct.pack("<4sII", b"BLN1", len(PCM), len(JPEG)) + PCM + JPEG
            headers, out = request("/voice_vision_audio", fused, "application/octet-stream")
            assert headers["X-Vision-Used"] == "1" and out == AUDIO
            with patch("urllib.request.urlopen", lambda *a, **k: Upstream(AUDIO)):
                headers, out = request("/voice_audio_stream", PCM, "application/octet-stream")
                assert headers["X-Audio-Framing"] == "BLPCM1"
                assert headers["X-Vision-Used"] == "0"
                assert out == struct.pack("<I", len(AUDIO)) + AUDIO + struct.pack("<I", 0)
                client.stream_test(base, TOKEN)
            assert json.loads(request("/session/reset", b"{}")[1])["memory_turns"] == 0
        print("PASS: V8 health, device auth, mock ASR/Chat/vision, fused audio, PCM stream, session reset")
        print("PASS: handover diagnostic client (mock upstream only)")
        print("No real API call. Actual hardware, WiFi and model tests still required.")
    finally:
        server.shutdown()
        server.server_close()
        thread.join()


if __name__ == "__main__":
    main()
