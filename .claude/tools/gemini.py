"""Gemini API 호출 도구 (표준 라이브러리만 사용).

사용법:
  python .claude/tools/gemini.py models
  python .claude/tools/gemini.py text --model <모델> < 프롬프트파일
  python .claude/tools/gemini.py image "<설명>" <저장경로.png> [--model gemini-nano-banana-3]

환경 변수 GEMINI_API_KEY가 필요하다.
"""
import argparse, base64, json, os, sys, urllib.request, urllib.error

API = "https://generativelanguage.googleapis.com/v1beta"


def call(path, body=None):
    key = os.environ.get("GEMINI_API_KEY")
    if not key:
        sys.exit("GEMINI_API_KEY가 설정되지 않았다. 사용자에게 키 설정을 요청한다.")
    req = urllib.request.Request(f"{API}/{path}", headers={"x-goog-api-key": key, "Content-Type": "application/json"},
                                 data=json.dumps(body).encode() if body is not None else None)
    try:
        with urllib.request.urlopen(req, timeout=180) as r:
            return json.load(r)
    except urllib.error.HTTPError as e:
        sys.exit(f"Gemini 오류 {e.code}: {e.read().decode(errors='replace')[:500]}")


def parts(resp):
    cands = resp.get("candidates") or []
    if not cands:
        sys.exit(f"응답에 결과가 없다: {json.dumps(resp, ensure_ascii=False)[:500]}")
    return cands[0].get("content", {}).get("parts", [])


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("models")
    t = sub.add_parser("text"); t.add_argument("--model", required=True)
    i = sub.add_parser("image"); i.add_argument("prompt"); i.add_argument("out"); i.add_argument("--model", default="gemini-nano-banana-3")
    a = ap.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")

    if a.cmd == "models":
        for m in call("models?pageSize=200").get("models", []):
            print(m["name"].removeprefix("models/"), "|", ",".join(m.get("supportedGenerationMethods", [])))
    elif a.cmd == "text":
        prompt = sys.stdin.buffer.read().decode("utf-8")
        resp = call(f"models/{a.model}:generateContent", {"contents": [{"parts": [{"text": prompt}]}]})
        print("".join(p.get("text", "") for p in parts(resp)))
    else:
        resp = call(f"models/{a.model}:generateContent", {
            "contents": [{"parts": [{"text": a.prompt}]}],
            "generationConfig": {"responseModalities": ["TEXT", "IMAGE"]}})
        img = next((p["inlineData"] for p in parts(resp) if "inlineData" in p), None)
        if not img:
            sys.exit("이미지가 오지 않았다: " + "".join(p.get("text", "") for p in parts(resp))[:500])
        os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
        with open(a.out, "wb") as f:
            f.write(base64.b64decode(img["data"]))
        print(a.out)


if __name__ == "__main__":
    main()
