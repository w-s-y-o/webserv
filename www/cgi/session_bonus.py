#!/usr/bin/env python3
"""Small, server-side session example for the Webserv bonus."""
import os
import re
import secrets
import sqlite3
import sys
import time
from urllib.parse import parse_qs

SESSION_SECONDS = 3600
SESSION_URL = "/cgi/session_bonus.py"
DATA_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", "data"))
DB_PATH = os.path.join(DATA_DIR, "sessions.sqlite3")

def respond(status, body="", cookie=None, location=None):
    print("Status: {}".format(status))
    print("Content-Type: text/html; charset=utf-8")
    print("Cache-Control: no-store")
    print("X-Content-Type-Options: nosniff")
    if cookie is not None:
        print("Set-Cookie: " + cookie)
    if location is not None:
        print("Location: " + location)
    print()
    print(body)

def session_cookie(sid, max_age=SESSION_SECONDS):
    return "ws_session={}; Path={}; Max-Age={}; HttpOnly; SameSite=Lax".format(
        sid, SESSION_URL, max_age
    )

def read_session_id():
    for part in os.environ.get("HTTP_COOKIE", "").split(";"):
        key, separator, value = part.strip().partition("=")
        if separator and key == "ws_session":
            if re.fullmatch(r"[0-9a-f]{64}", value):
                return value
            break
    return None

def html_page(visits, csrf):
    return """<!DOCTYPE html>
<html lang="en">
<head><meta charset="utf-8"><title>Webserv Sessions</title></head>
<body>
    <h1>Webserv Session Demo</h1>
    <p>Visit count: {}</p>
    <p>Refresh the page: your count stays the same.</p>
    <form method="POST" action="{}">
        <input type="hidden" name="csrf" value="{}">
        <button type="submit" name="action" value="increment">Add one visit</button>
        <button type="submit" name="action" value="logout">Log out</button>
    </form>
</body>
</html>""".format(visits, SESSION_URL, csrf)

def main():
    method = os.environ.get("REQUEST_METHOD", "")
    if method not in ("GET", "POST"):
        respond(405, "<h1>Method Not Allowed</h1>")
        return

    if method == "POST":
        try:
            length = int(os.environ.get("CONTENT_LENGTH", "0"))
        except ValueError:
            length = -1
        if length < 0 or length > 4096:
            respond(400, "<h1>Invalid form body</h1>")
            return
        form = parse_qs(sys.stdin.buffer.read(length).decode("utf-8", "replace"))
    else:
        form = {}

    os.umask(0o077)
    os.makedirs(DATA_DIR, mode=0o700, exist_ok=True)
    db = sqlite3.connect(DB_PATH, timeout=5)
    try:
        db.execute("""CREATE TABLE IF NOT EXISTS sessions (
            sid TEXT PRIMARY KEY,
            visits INTEGER NOT NULL,
            csrf TEXT NOT NULL,
            expires INTEGER NOT NULL
        )""")
        now = int(time.time())
        sid = read_session_id()
        db.execute("DELETE FROM sessions WHERE expires <= ?", (now,))
        row = db.execute(
            "SELECT visits, csrf FROM sessions WHERE sid = ?", (sid,)
        ).fetchone() if sid else None

        if method == "POST":
            if row is None or not secrets.compare_digest(
                form.get("csrf", [""])[0], row[1]
            ):
                respond(403, "<h1>Invalid session or form token</h1>")
                return
            action = form.get("action", [""])[0]
            if action == "increment":
                db.execute("UPDATE sessions SET visits = visits + 1 WHERE sid = ?", (sid,))
                db.commit()
                respond(303, location=SESSION_URL)
            elif action == "logout":
                db.execute("DELETE FROM sessions WHERE sid = ?", (sid,))
                db.commit()
                respond(303, cookie=session_cookie("", 0), location=SESSION_URL)
            else:
                respond(400, "<h1>Unknown action</h1>")
            return

        cookie = None
        if row is None:
            sid = secrets.token_hex(32)
            csrf = secrets.token_hex(32)
            visits = 0
            db.execute(
                "INSERT INTO sessions (sid, visits, csrf, expires) VALUES (?, ?, ?, ?)",
                (sid, visits, csrf, now + SESSION_SECONDS)
            )
            cookie = session_cookie(sid)
        else:
            visits, csrf = row
        db.commit()
        respond(200, html_page(visits, csrf), cookie=cookie)
    finally:
        db.close()

if __name__ == "__main__":
    main()