// Plain LAN HTTP lacks SubtleCrypto. Only HTTP builds embed the SHA-2 fallback.
async function browserDigest(algorithm, bytes) {
  if (crypto.subtle) return new Uint8Array(await crypto.subtle.digest(algorithm, bytes));
  if (typeof meshSha2 === 'undefined') throw Error('This browser requires Web Crypto for HTTPS.');
  return algorithm === 'SHA-512' ? meshSha2.sha512(bytes) : meshSha2.sha256(bytes);
}

async function firmwareHash(file) {
  const digest = await browserDigest('SHA-256', new Uint8Array(await file.arrayBuffer()));
  return Array.from(digest, b => b.toString(16).padStart(2, '0')).join('');
}

// Default OpenSSL passwd -6 format. Use UTF-8 bytes just as a UTF-8 terminal does.
async function passwordHash(credential, salt) {
  const alphabet = './0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz';
  if (salt === undefined) {
    salt = Array.from(crypto.getRandomValues(new Uint8Array(16)), b => alphabet[b & 63]).join('');
  }
  const encode = new TextEncoder();
  const pw = encode.encode(credential), s = encode.encode(salt);
  if (!pw.length || pw.length > 15) throw Error('MeshCore credentials are 1–15 UTF-8 bytes.');
  function hash(parts) {
    const input = new Uint8Array(parts.reduce((length, part) => length + part.length, 0));
    let offset = 0;
    for (const part of parts) {
      input.set(part, offset);
      offset += part.length;
    }
    return browserDigest('SHA-512', input);
  }

  const alternate = await hash([pw, s, pw]);
  const initial = [pw, s, alternate.subarray(0, pw.length)];
  for (let n = pw.length; n; n >>= 1) initial.push(n & 1 ? alternate : pw);
  let digest = await hash(initial);
  const p = (await hash(Array(pw.length).fill(pw))).subarray(0, pw.length);
  const saltBytes = (await hash(Array(16 + digest[0]).fill(s))).subarray(0, s.length);
  for (let i = 0; i < 5000; i++) {
    const round = [i & 1 ? p : digest];
    if (i % 3) round.push(saltBytes);
    if (i % 7) round.push(p);
    round.push(i & 1 ? digest : p);
    digest = await hash(round);
    if (!crypto.subtle && (i & 511) === 511) await new Promise(resolve => setTimeout(resolve, 0));
  }
  let tag = '';
  for (let a = 0, i = 0; i < 21; i++, a = (a + 22) % 63) {
    let v = digest[a] << 16 | digest[(a + 21) % 63] << 8 | digest[(a + 42) % 63];
    for (let j = 0; j < 4; j++, v >>>= 6) tag += alphabet[v & 63];
  }
  return '$6$' + salt + '$' + tag + alphabet[digest[63] & 63] + alphabet[digest[63] >> 6];
}
