"""Canned AI replies for the harness's mock AI (--replies <file.jsonl>, LCM_HARNESS_REPLIES): each request the panel would
send is written to a file and answered by the next line of the .jsonl instead - nothing is sent.

python make_replies.py <script.txt> <out.jsonl> [--provider gemini|openai|claude]

The script, one reply a line (blank lines and '#' comments skipped):
  provider <gemini|openai|claude>   the shape of the replies after it (default: --provider, else gemini)
  reply <text>                      HTTP 200, the AI answering <text> (\\n for a new line)
  summary <text>                    the same, but kept for the next summary request (the panel's "two to four short lines"
                                    after a job); other lines go to the next question - so a job whose report asks for no
                                    summary does not shift the script
  json {...}                        HTTP 200, an answer that is only that json block (an action)
  file <path>                       HTTP 200, the answer's words read from a UTF-8 file (e.g. a reply with leaked thinking)
  status <code> <json | @file>      that HTTP status with that body (an error as the provider sends it)
  cap                               the provider's own "no money left" error (Gemini's monthly spending cap 429, OpenAI's
                                    insufficient_quota 429, Anthropic's credit balance 400)
  busy [seconds]                    a plain rate-limit 429 (with Retry-After when seconds are given)
Each output line: {"status": n, "body": "<the body as sent>", "headers": {...}, "for": "question" | "summary"}.
"""
import json
import os
import sys

CAP = {
    "gemini": (429, {"error": {"code": 429, "status": "RESOURCE_EXHAUSTED",
                               "message": "Your project has exceeded its monthly spending cap. Please go to AI Studio at https://ai.studio/spend to "
                                          "manage your project spend cap. Learn more at https://ai.google.dev/gemini-api/docs/billing#project-spend-caps. "}}),
    "openai": (429, {"error": {"message": "You exceeded your current quota, please check your plan and billing details.",
                               "type": "insufficient_quota", "param": None, "code": "insufficient_quota"}}),
    "claude": (400, {"type": "error", "error": {"type": "invalid_request_error",
                                                "message": "Your credit balance is too low to access the Anthropic API. Please go to Plans & Billing to upgrade or purchase credits."}}),
}
BUSY = {
    "gemini": {"error": {"code": 429, "status": "RESOURCE_EXHAUSTED", "message": "Resource has been exhausted (e.g. check quota)."}},
    "openai": {"error": {"message": "Rate limit reached for requests per min. Please try again in 2s.", "type": "requests", "code": "rate_limit_exceeded"}},
    "claude": {"type": "error", "error": {"type": "rate_limit_error", "message": "Number of request tokens has exceeded your per-minute rate limit."}},
}


def answer(provider, text):
    if provider == "openai":
        return {"id": "mock", "object": "chat.completion", "choices": [{"index": 0, "message": {"role": "assistant", "content": text, "refusal": None},
                                                                        "finish_reason": "stop"}],
                "usage": {"prompt_tokens": 0, "completion_tokens": 0, "total_tokens": 0}}
    if provider == "claude":
        return {"id": "mock", "type": "message", "role": "assistant", "content": [{"type": "text", "text": text}], "stop_reason": "end_turn",
                "usage": {"input_tokens": 0, "output_tokens": 0}}
    return {"candidates": [{"content": {"role": "model", "parts": [{"text": text}]}, "finishReason": "STOP"}],
            "usageMetadata": {"promptTokenCount": 0, "candidatesTokenCount": 0, "totalTokenCount": 0}}


def main():
    args = sys.argv[1:]
    provider = "gemini"
    if "--provider" in args:
        i = args.index("--provider")
        provider = args[i + 1]
        del args[i:i + 2]
    script, out = args[0], args[1]
    here = os.path.dirname(os.path.abspath(script))
    lines = []
    for raw in open(script, encoding="utf-8"):
        line = raw.rstrip("\n")
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        word, _, rest = line.strip().partition(" ")
        headers = {}
        kind = "question"
        if word == "provider":
            provider = rest.strip()
            continue
        if word == "summary":
            status, body, kind = 200, answer(provider, rest.replace("\\n", "\n")), "summary"
        elif word == "reply":
            status, body = 200, answer(provider, rest.replace("\\n", "\n"))
        elif word == "json":
            status, body = 200, answer(provider, "```json\n" + json.dumps(json.loads(rest), ensure_ascii=False) + "\n```")
        elif word == "file":
            status, body = 200, answer(provider, open(os.path.join(here, rest.strip()), encoding="utf-8").read())
        elif word == "status":
            code, _, b = rest.strip().partition(" ")
            b = b.strip()
            status = int(code)
            body = json.load(open(os.path.join(here, b[1:]), encoding="utf-8")) if b.startswith("@") else (json.loads(b) if b else {})
        elif word == "cap":
            status, body = CAP[provider]
        elif word == "busy":
            status, body = 429, BUSY[provider]
            if rest.strip():
                headers["Retry-After"] = rest.strip()
        else:
            sys.exit("unknown line: " + line)
        lines.append(json.dumps({"status": status, "body": json.dumps(body, ensure_ascii=False), "headers": headers, "for": kind}, ensure_ascii=False))
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print(len(lines), "replies ->", out)


if __name__ == "__main__":
    main()
