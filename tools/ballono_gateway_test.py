"""Optional direct LAN test of the running V8 Gateway. No API key required.
Default test is free (no model call). Choose live tests explicitly.
Use with adult synthetic tests before a research session; live test resets memory.
"""
import getpass
import ipaddress
import json
import struct
import time
import urllib.error
import urllib.request

opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))


def request(base, path, token=None, payload=None, timeout=8):
    headers = {}
    if token:
        headers["X-Ballono-Token"] = token
    data = None
    if payload is not None:
        headers["Content-Type"] = "application/json"
        data = json.dumps(payload, ensure_ascii=False).encode("utf-8")
    return opener.open(urllib.request.Request(base + path, data=data, headers=headers), timeout=timeout)


def expected_error(base, token, expected):
    try:
        with request(base, "/chat", token, {}) as r:
            raise RuntimeError(f"Unexpected HTTP {r.status}; expected {expected}")
    except urllib.error.HTTPError as e:
        try:
            if e.code != expected:
                raise RuntimeError(f"Unexpected HTTP {e.code}; expected {expected}")
        finally:
            e.close()


def stream_test(base, token):
    start = time.perf_counter()
    with request(base, "/tts_stream", token, {"text":"你好，我是 Ballono。"}, 65) as r:
        if r.status != 200 or r.headers.get("X-Audio-Framing") != "BLPCM1":
            raise RuntimeError("Wrong TTS stream format")
        if r.headers.get("X-Audio-Sample-Rate") != "24000":
            raise RuntimeError("Wrong TTS sample rate")
        total = 0
        while True:
            h = r.read(4)
            if len(h) != 4:
                raise RuntimeError("Missing PCM end marker")
            n = struct.unpack("<I", h)[0]
            if n == 0:
                break
            if n > 8192 or n % 2 or total + n > 2880000:
                raise RuntimeError("Invalid PCM frame length")
            chunk = r.read(n)
            if len(chunk) != n:
                raise RuntimeError("Incomplete PCM frame")
            total += n
        if total <= 0:
            raise RuntimeError("Empty PCM stream")
        print(f"LIVE TTS: OK ({total} bytes, {round((time.perf_counter()-start)*1000)} ms)")
        print("No audio written to disk.")


def main():
    host = str(ipaddress.IPv4Address(input("Computer WiFi IPv4 address: ").strip()))
    if host == "0.0.0.0":
        raise ValueError("Enter the actual LAN IP, not a wildcard")
    base = f"http://{host}:8000"
    with request(base, "/") as r:
        status = json.loads(r.read(16384))
    if status.get("status") != "online" or str(status.get("version")) != "8":
        raise RuntimeError("Expected V8 Gateway online")
    print("LAN GATEWAY: ONLINE (V8)")
    token = getpass.getpass("Enter the same device token as Gateway: ").strip()
    if not token:
        raise ValueError("Device token cannot be empty")
    expected_error(base, None, 401)
    expected_error(base, token, 400)
    print("AUTH: OK (missing token rejected; authenticated empty request reaches V8)")
    print("No paid API calls made so far.")
    if input("Optional live Chat + TTS test? It uses API credit and resets dialogue memory [y/N]: ").strip().lower() != "y":
        return
    start = time.perf_counter()
    try:
        with request(base, "/chat", token, {"message":"你好 Ballono，请简单问好。"}, 65) as r:
            ans = json.loads(r.read(16384))
        if ans.get("status") != "success" or not ans.get("reply") or ans["reply"] == "我刚才没想好，可以再问我一次吗？":
            raise RuntimeError("No usable Chat response")
        print("LIVE CHAT:", ans["reply"])
        print("CHAT time (ms):", round((time.perf_counter()-start)*1000))
        stream_test(base, token)
    finally:
        try:
            with request(base, "/session/reset", token, {}, 8) as r:
                r.read()
            print("Test dialogue reset.")
        except Exception:
            print("Test dialogue reset did not complete; use serial m before next session.")


if __name__ == "__main__":
    try:
        main()
    except urllib.error.HTTPError as e:
        print("TEST FAILED: HTTP", e.code)
        e.close()
        raise SystemExit(1)
    except (OSError, ValueError, RuntimeError) as e:
        print("TEST FAILED:", type(e).__name__, str(e))
        raise SystemExit(1)
    except KeyboardInterrupt:
        print("Test cancelled.")
