Plain HTTP on a LAN address needs a local fallback for SHA-256 (firmware uploads)
and SHA-512 (OpenSSL-compatible sign-in). HTTPS builds use Web Crypto and omit
the fallback. The bundled file contains the two hashes from
[@noble/hashes 2.4.0](https://github.com/paulmillr/noble-hashes/tree/2.4.0).
Its MIT licence is in `noble-hashes/LICENSE`.

To reproduce `noble-hashes/sha2.min.js` in an empty directory:

```sh
npm install --ignore-scripts --save-exact @noble/hashes@2.4.0 esbuild@0.25.12
echo "export { sha256, sha512 } from '@noble/hashes/sha2.js';" > entry.js
./node_modules/.bin/esbuild entry.js --bundle --minify --format=iife \
  --global-name=meshSha2 --target=es2020 \
  --banner:js="/*!
$(cat node_modules/@noble/hashes/LICENSE)
*/" --outfile=sha2.min.js
```
