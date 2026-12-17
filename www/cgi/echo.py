import os
import sys

body = sys.stdin.buffer.read()

headers = (
    "Content-Type: text/plain\n"
    "\n"
    "METHOD=" + os.environ.get("REQUEST_METHOD", "") + "\n"
    "LENGTH=" + os.environ.get("CONTENT_LENGTH", "") + "\n"
    "TYPE=" + os.environ.get("CONTENT_TYPE", "") + "\n"
    "QUERY=" + os.environ.get("QUERY_STRING", "") + "\n"
    "BODY="
).encode()

sys.stdout.buffer.write(headers + body)
