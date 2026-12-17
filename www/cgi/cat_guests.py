#!/usr/bin/env python3
import hashlib
import html
import os
from pathlib import Path
from urllib.parse import quote

UPLOAD_DIR = Path(__file__).resolve().parent.parent / "uploads"
MAX_GUESTS = 10
MAX_PHOTO_SIZE = 512 * 1024
NICKNAMES = (
    "Biscuit", "Waffles", "Pickles", "Tofu", "Pumpkin",
    "Pudding", "Miso", "Noodles", "Muffin", "Boba",
)

def list_photos():
	photos = []
	with os.scandir(str(UPLOAD_DIR)) as entries:
		for entry in entries:
			if not entry.is_file(follow_symlinks=False):
				continue
			if not 0 < entry.stat(follow_symlinks=False).st_size <= MAX_PHOTO_SIZE:
				continue
			photos.append(entry.name)
	return sorted(photos)[:MAX_GUESTS]

def cards_html(photos):
    if not photos:
        return (
            '<article class="guest-empty guest-empty-feature">'
            '<div aria-hidden="true" class="guest-empty-icon">✳</div>'
            '<h3>The guest wall is waiting!</h3>'
            '<p>Upload your cat photo to join the playdate.</p>'
            '<a class="text-link" href="/register.html">Register a guest ↗</a>'
            '</article>'
        )

    cards = []
    unused = list(NICKNAMES)
    for filename in photos:
        digest = hashlib.sha256(filename.encode("utf-8")).digest()
        index = int.from_bytes(digest[:4], "big") % len(unused)
        nickname = unused.pop(index)
        safe_name = html.escape(filename, quote=True)
        url = "/uploads/" + quote(filename, safe="")
        cards.append(
            '<article class="guest-card guest-compact-card">'
            '<div class="guest-avatar">'
            '<img class="guest-photo" src="{}" alt="Photo of {}" loading="lazy">'
            '</div>'
            '<div class="guest-card-body">'
            '<h3>{}</h3>'
            '<button type="button" class="btn btn-secondary btn-block guest-checkout" '
            'data-photo="{}">Take Back Home</button>'
            '</div></article>'.format(url, html.escape(nickname),
                                    html.escape(nickname), safe_name)
        )
    return "\n".join(cards)

def main():
    if os.environ.get("REQUEST_METHOD", "GET") != "GET":
        print("Status: 405 Method Not Allowed")
        print("Allow: GET")
        print("Content-Type: text/plain; charset=utf-8")
        print()
        print("Only GET is supported.")
        return

    try:
        body = cards_html(list_photos())
    except OSError:
        print("Status: 500 Internal Server Error")
        print("Content-Type: text/plain; charset=utf-8")
        print("Cache-Control: no-store")
        print()
        print("Could not read the guest photo folder.")
        return

    print("Content-Type: text/html; charset=utf-8")
    print("Cache-Control: no-store")
    print("X-Content-Type-Options: nosniff")
    print()
    print(body)

if __name__ == "__main__":
    main()
