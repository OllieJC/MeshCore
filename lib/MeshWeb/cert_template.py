"""Build the fixed RFC 5280 fields of the ESP32's self-signed P-256 certificate."""


def tlv(tag, data):
    size = len(data)
    length = bytes([size]) if size < 128 else bytes([0x81, size])
    return bytes([tag]) + length + data


def seq(*fields):
    return tlv(0x30, b"".join(fields))


def header():
    # Distinct placeholders let us derive offsets from the encoded fields.
    serial, public, ip = b"S" * 16, b"P" * 65, b"I" * 4
    signature = seq(tlv(6, bytes.fromhex("2a8648ce3d040302")))  # ecdsa-with-SHA256
    cn = seq(tlv(0x31, seq(tlv(6, bytes.fromhex("550403")), tlv(0x0c, b"MeshCore"))))
    validity = seq(tlv(0x17, b"200101000000Z"), tlv(0x17, b"491231235959Z"))
    ec = seq(tlv(6, bytes.fromhex("2a8648ce3d0201")), tlv(6, bytes.fromhex("2a8648ce3d030107")))
    spki = seq(ec, tlv(3, b"\x00" + public))
    san = seq(tlv(6, bytes.fromhex("551d11")), tlv(4, seq(tlv(0x87, ip))))
    tbs = seq(tlv(0xa0, tlv(2, b"\x02")), tlv(2, serial), signature, cn, validity, cn, spki, tlv(0xa3, seq(san)))
    fields = dict(serial=serial, publicKey=public, ip=ip, algorithm=signature)
    offsets = "".join(f"constexpr size_t {key}Offset = {tbs.index(value)};\n" for key, value in fields.items())
    return ("namespace CertTemplate {\n" + offsets + f"constexpr size_t algorithmSize = {len(signature)};\n"
            + "constexpr uint8_t tbs[] = {" + ",".join(map(str, tbs)) + "};\n}\n")
