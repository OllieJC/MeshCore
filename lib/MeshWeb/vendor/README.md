The browser asset is TweetNaCl.js 1.0.3 (`nacl.min.js` and `LICENSE` from the published npm package). The build embeds it in the page so the browser does not contact a CDN. [TweetNaCl.js](https://github.com/dchest/tweetnacl-js)

For targets that need the compact backend (including ESP32 BLE builds), `tweetnacl/box.inc` contains the public-domain TweetNaCl 20140427 C source through `crypto_scalarmult_base`, with the matching upstream header. The source prefix is unchanged apart from whitespace. MeshCore supplies the SHA-512 implementation on these targets. [TweetNaCl source](https://tweetnacl.cr.yp.to/software.html)

The page also embeds js-sha256 0.11.1 to checksum local firmware files on HTTP origins. The minified build and its MIT licence are from [js-sha256](https://github.com/emn178/js-sha256/tree/7912494a5ae277660131557401b91f11f47c96d2).
