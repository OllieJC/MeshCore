// Default OpenSSL passwd -6 format. Use UTF-8 bytes just as a UTF-8 terminal does.
async function passwordHash(credential, salt) {
  const alphabet = './0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz';
  if (salt === undefined) {
    salt = Array.from(crypto.getRandomValues(new Uint8Array(16)), b => alphabet[b & 63]).join('');
  }
  const encode = new TextEncoder();
  const pw = encode.encode(credential), s = encode.encode(salt);
  if (!pw.length || pw.length > 15) throw Error('MeshCore credentials are 1–15 UTF-8 bytes.');
  const hash = (...parts) => {
    const ctx = sha512.create();
    for (const part of parts) ctx.update(part);
    return ctx.array();
  };
  const repeated = (part, count) => {
    const ctx = sha512.create();
    for (let i = 0; i < count; i++) ctx.update(part);
    return ctx.array().slice(0, part.length);
  };
  const alternate = hash(pw,s,pw);
  const initial = sha512.create().update(pw).update(s).update(alternate.slice(0,pw.length));
  for (let n = pw.length; n; n >>= 1) initial.update(n & 1 ? alternate : pw);
  let digest = initial.array();
  const p = repeated(pw,pw.length), saltBytes = repeated(s,16 + digest[0]);
  for (let i = 0; i < 5000; i++) {
    const round = sha512.create().update(i & 1 ? p : digest);
    if (i % 3) round.update(saltBytes);
    if (i % 7) round.update(p);
    digest = round.update(i & 1 ? digest : p).array();
    if ((i & 511) === 511) await new Promise(resolve => setTimeout(resolve,0));
  }
  let tag = '';
  for (let a = 0, i = 0; i < 21; i++, a = (a + 22) % 63) {
    let v = digest[a] << 16 | digest[(a + 21) % 63] << 8 | digest[(a + 42) % 63];
    for (let j = 0; j < 4; j++, v >>>= 6) tag += alphabet[v & 63];
  }
  return '$6$' + salt + '$' + tag + alphabet[digest[63] & 63] + alphabet[digest[63] >> 6];
}
