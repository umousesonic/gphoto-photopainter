"""Fetch public Google Photos albums and JPEGs the same way the ESP32 firmware does."""

from __future__ import annotations

import socket
import ssl
from dataclasses import dataclass
from typing import BinaryIO
from urllib.error import HTTPError, URLError
from urllib.parse import urlsplit
from urllib.request import (
    HTTPRedirectHandler,
    Request,
    build_opener,
)

from .constants import (
    BROWSER_USER_AGENT,
    CONNECT_TIMEOUT_SEC,
    DISPLAY_HEIGHT,
    DISPLAY_WIDTH,
    HTTP_TIMEOUT_SEC,
    LH3_HOST,
    MAXIMUM_HTML_BYTES,
    MAXIMUM_JPEG_BYTES,
    PHOTO_ID_MAX,
    PHOTO_ID_MIN,
    PHOTO_LIMIT,
    PHOTO_URL_PREFIX,
    REDIRECT_LIMIT,
    SEEK_PATTERN,
    SEEK_PATTERN_SINGLE,
)


class FetchError(Exception):
    pass


ALBUM_HOSTS = ("photos.app.goo.gl", "photos.google.com")
IMAGE_HOSTS = (LH3_HOST,)


def _is_allowed_fetch_url(url: str, hosts: tuple[str, ...]) -> bool:
    if any(ord(char) <= 32 or ord(char) == 127 or char == "\\" for char in url):
        return False
    try:
        parsed = urlsplit(url)
    except ValueError:
        return False
    return parsed.scheme == "https" and parsed.netloc.lower() in hosts


class LimitedRedirectHandler(HTTPRedirectHandler):
    def __init__(self, hosts: tuple[str, ...], max_redirects: int = REDIRECT_LIMIT) -> None:
        super().__init__()
        self.hosts = hosts
        self.max_redirects = max_redirects
        self.redirects = 0

    def redirect_request(self, req, fp, code, msg, headers, newurl):
        if self.redirects >= self.max_redirects:
            fp.close()
            raise FetchError("too many redirects")
        if not _is_allowed_fetch_url(newurl, self.hosts):
            fp.close()
            raise FetchError("blocked photo redirect")
        self.redirects += 1
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def extract_photo_id(value: str) -> str:
    if value.startswith(PHOTO_URL_PREFIX):
        value = value[len(PHOTO_URL_PREFIX) :]
    transform = value.find("=")
    if transform > 0:
        value = value[:transform]
    return value.strip()


def unescape_at(html: str, index: int) -> tuple[str, int]:
    nxt = index + 1
    if index >= len(html):
        return "\0", nxt
    if html[index] != "\\" or nxt >= len(html):
        return html[index], nxt
    escaped = html[nxt]
    if escaped in '/"\\\'':
        return escaped, index + 2
    return html[index], nxt


def skip_host_slash(html: str, index: int) -> int:
    char, nxt = unescape_at(html, index)
    if char == "/":
        return nxt
    return index


def add_photo_id(photo_ids: list[str], value: str) -> bool:
    value = extract_photo_id(value)
    if len(value) < PHOTO_ID_MIN or len(value) >= PHOTO_ID_MAX:
        return False
    if value.startswith(("a/", "a-/", "proxy/")):
        return False
    if "." in value:
        return False
    if value in photo_ids:
        return False
    photo_ids.append(value)
    return True


def collect_photo_ids(html: str, start_at: int) -> list[str]:
    photo_ids: list[str] = []
    search = start_at
    end = len(html)
    while len(photo_ids) < PHOTO_LIMIT:
        host = html.find(LH3_HOST, search)
        if host < 0:
            break
        index = skip_host_slash(html, host + len(LH3_HOST))
        photo_id_chars: list[str] = []
        while index < end and len(photo_id_chars) < PHOTO_ID_MAX - 1:
            char, index = unescape_at(html, index)
            if char == "\0":
                break
            if char in "\"'<> \n\r\t])?#&=":
                break
            photo_id_chars.append(char)
        add_photo_id(photo_ids, "".join(photo_id_chars))
        search = index
    return photo_ids


def parse_html(html: str) -> list[str]:
    if not html:
        raise FetchError("empty Google Photos HTML")
    seek = html.find(SEEK_PATTERN)
    if seek < 0:
        seek = html.find(SEEK_PATTERN_SINGLE)
    photo_ids = collect_photo_ids(html, seek if seek >= 0 else 0)
    if not photo_ids and seek >= 0:
        photo_ids = collect_photo_ids(html, 0)
    pw_ids = [item for item in photo_ids if item.startswith("pw/")]
    if pw_ids and len(pw_ids) < len(photo_ids):
        photo_ids = pw_ids
    if not photo_ids:
        raise FetchError("no Google image URLs found; album must be publicly shared")
    return photo_ids


def photo_url(photo_id: str) -> str:
    return (
        f"{PHOTO_URL_PREFIX}{photo_id}=w{DISPLAY_WIDTH}-h{DISPLAY_HEIGHT}-c"
    )


def is_direct_lh3(url: str) -> bool:
    return url.startswith(PHOTO_URL_PREFIX)


def is_supported_url(url: str) -> bool:
    return (
        url.startswith("https://photos.app.goo.gl/")
        or url.startswith("https://photos.google.com/share/")
        or url.startswith(PHOTO_URL_PREFIX)
    )


@dataclass
class AlbumSession:
    source_url: str
    photo_ids: list[str]

    def photo_count(self) -> int:
        return len(self.photo_ids)

    def jpeg_url(self, index: int) -> str:
        return photo_url(self.photo_ids[index])


def _open(url: str, accept: str, hosts: tuple[str, ...]) -> BinaryIO:
    if not _is_allowed_fetch_url(url, hosts):
        raise FetchError("unexpected photo URL")
    handler = LimitedRedirectHandler(hosts)
    opener = build_opener(handler)
    request = Request(
        url,
        headers={
            "User-Agent": BROWSER_USER_AGENT,
            "Accept": accept,
            "Accept-Encoding": "identity",
        },
    )
    previous = socket.getdefaulttimeout()
    socket.setdefaulttimeout(CONNECT_TIMEOUT_SEC)
    try:
        return opener.open(request, timeout=HTTP_TIMEOUT_SEC)
    except HTTPError as exc:
        raise FetchError(f"[HTTPS] GET... failed, error: {exc.reason} ({exc.code})") from exc
    except (URLError, ssl.SSLError, TimeoutError, socket.timeout) as exc:
        raise FetchError(f"[HTTPS] GET... failed, error: {exc}") from exc
    except ValueError as exc:
        raise FetchError("invalid URL in photo request") from exc
    finally:
        socket.setdefaulttimeout(previous)


def _read_bounded(response: BinaryIO, maximum: int, kind: str) -> bytes:
    length_header = response.headers.get("Content-Length")
    if length_header:
        try:
            declared = int(length_header)
        except ValueError:
            declared = -1
        if declared > maximum:
            raise FetchError(f"Unknow content size: {declared}")
    chunk = response.read(maximum + 1)
    if len(chunk) > maximum:
        raise FetchError(f"{kind} exceeds {maximum} bytes")
    if not chunk:
        raise FetchError(f"[HTTPS] body empty")
    return chunk


def load_album(url: str) -> AlbumSession:
    url = url.strip()
    if not is_supported_url(url):
        raise FetchError(
            "URL must be a public photos.app.goo.gl / photos.google.com/share "
            "link, or a direct lh3.googleusercontent.com image"
        )
    if is_direct_lh3(url):
        photo_ids: list[str] = []
        if not add_photo_id(photo_ids, url):
            raise FetchError("direct lh3 image URL is invalid or too short")
        return AlbumSession(source_url=url, photo_ids=photo_ids)

    response = _open(
        url,
        "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8",
        ALBUM_HOSTS,
    )
    try:
        body = _read_bounded(response, MAXIMUM_HTML_BYTES, "HTML")
    finally:
        response.close()
    html = body.decode("latin-1", errors="replace")
    return AlbumSession(source_url=url, photo_ids=parse_html(html))


def download_jpeg(url: str) -> bytes:
    response = _open(url, "image/jpeg,image/*,*/*;q=0.8", IMAGE_HOSTS)
    try:
        data = _read_bounded(response, MAXIMUM_JPEG_BYTES, "JPEG")
    finally:
        response.close()
    if data[:2] != b"\xff\xd8":
        raise FetchError("downloaded body is not a JPEG")
    return data
