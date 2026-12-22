import io
import unittest
from urllib.request import Request

from tools.color_tuner.fetch import (
    ALBUM_HOSTS,
    IMAGE_HOSTS,
    FetchError,
    LimitedRedirectHandler,
    download_jpeg,
)


class PhotoRedirectTests(unittest.TestCase):
    def test_album_short_link_can_redirect_to_google_photos(self):
        request = Request("https://photos.app.goo.gl/example")
        target = "https://photos.google.com/share/example"
        handler = LimitedRedirectHandler(ALBUM_HOSTS)
        next_request = handler.redirect_request(request, io.BytesIO(), 302, "", {}, target)
        self.assertEqual(next_request.full_url, target)

    def test_redirects_reject_http_and_unrelated_hosts(self):
        request = Request("https://photos.app.goo.gl/example")
        for target in (
            "http://photos.google.com/share/example",
            "https://example.com/share/example",
            "https://lh3.googleusercontent.com/example",
        ):
            with self.subTest(target=target), self.assertRaisesRegex(FetchError, "blocked"):
                LimitedRedirectHandler(ALBUM_HOSTS).redirect_request(
                    request, io.BytesIO(), 302, "", {}, target
                )

    def test_image_redirects_are_capped(self):
        url = "https://lh3.googleusercontent.com/example"
        request = Request(url)
        handler = LimitedRedirectHandler(IMAGE_HOSTS, max_redirects=1)
        handler.redirect_request(request, io.BytesIO(), 302, "", {}, url)
        with self.assertRaisesRegex(FetchError, "too many"):
            handler.redirect_request(request, io.BytesIO(), 302, "", {}, url)

    def test_image_fetch_rejects_an_album_host_before_network_io(self):
        with self.assertRaisesRegex(FetchError, "unexpected photo URL"):
            download_jpeg("https://photos.google.com/share/example")
