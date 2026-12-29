"""Direct DeepSeek API diagnostic; no Ballono hardware, Gateway, or packages needed."""
import getpass
import json
import time
import urllib.error
import urllib.request

BASE = "https://api.deepseek.com"
MODEL = "deepseek-flash"


def test(key, path, payload=None, timeout=15, streaming=False):
    started = time.perf_counter()
    method = "GET" if payload is None else "POST"
    print(f"\n>>> {method} {path} | socket timeout {timeout}s", flush=True)
    headers = {"Authorization": "Bearer " + key}
    data = None
    if payload is not None:
        headers["Content-Type"] = "application/json; charset=utf-8"
        data = json.dumps(payload).encode("utf-8")
    request = urllib.request.Request(BASE + path, data=data, headers=headers, method=method)
    try:
        with urllib.request.urlopen(request, timeout=timeout) as response:
            ms = round((time.perf_counter() - started) * 1000)
            print(f"HTTP {response.status} | response headers after {ms} ms", flush=True)
            if streaming:
                for line in response:
                    line = line.decode("utf-8", errors="replace").strip()
                    if not line.startswith("data:"):
                        continue
                    value = line[5:].strip()
                    if value == "[DONE]":
                        break
                    event = json.loads(value)
                    for choice in event.get("choices", []):
                        content = choice.get("delta", {}).get("content")
                        if content:
                            print("First content:", content)
                            print("First content time (ms):", round((time.perf_counter() - started) * 1000))
                            return True, response.status
                print("Stream ended without text content.")
                return False, response.status
            result = json.loads(response.read().decode("utf-8"))
            if path == "/models":
                models = [item.get("id", "") for item in result.get("data", [])]
                print("Models:", ", ".join(models))
            else:
                message = result["choices"][0]["message"]
                print("Reply:", message.get("content"))
            print("Total time (ms):", round((time.perf_counter() - started) * 1000))
            return True, response.status
    except urllib.error.HTTPError as error:
        print("HTTP error:", error.code)
        # Print error type/code only, not headers, raw response or credentials.
        try:
            info = json.loads(error.read(8192)).get("error", {})
            print("API error type/code:", info.get("type"), info.get("code"))
        except Exception:
            pass
        print("Elapsed (ms):", round((time.perf_counter() - started) * 1000))
        return False, error.code
    except Exception as error:
        print("Error class:", type(error).__name__)
        if isinstance(error, urllib.error.URLError):
            print("Underlying error class:", type(error.reason).__name__)
        print("Elapsed (ms):", round((time.perf_counter() - started) * 1000))
        return False, None


def main():
    print("===== BALLONO DIRECT API DIAGNOSTIC =====", flush=True)
    key = getpass.getpass("Enter your DeepSeek API key: ").strip()
    if not key:
        print("No API key entered.")
        return
    print("API key accepted locally. No key will be printed or saved.")
    ok_models, models_status = test(key, "/models", timeout=12)
    if models_status in (401, 403):
        print("\nAuthentication failed. Check the API key or account permissions.")
        return
    body = {
        "model": MODEL,
        "thinking": {"type": "disabled"},
        "messages": [{"role": "user", "content": "Reply exactly: OK"}],
        "max_tokens": 16,
        "stream": False,
    }
    ok_chat, chat_status = test(key, "/chat/completions", body, timeout=30)
    if ok_chat:
        print("\nRESULT: ordinary Chat request succeeded.")
    elif chat_status in (400, 401, 402, 403, 404, 422, 429):
        print("\nRESULT: Chat API returned an HTTP error. Inspect its status above.")
    else:
        print("\nOrdinary Chat did not complete. Testing streaming separately.", flush=True)
        ok_stream, _ = test(key, "/chat/completions", {**body, "stream": True}, timeout=20, streaming=True)
        print("\nRESULT:", "streaming Chat returned content." if ok_stream else "both Chat modes failed.")
    print("Models request:", "OK" if ok_models else "FAILED")
    print("Diagnostic finished. You can share this output (no API key).")


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("\nDiagnostic cancelled.")
