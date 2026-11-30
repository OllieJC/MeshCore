#!/usr/bin/env python3
"""Install a MeshCore application image using the portal's OpenSSL password hash."""
import argparse
import getpass
import hashlib
import http.client
import json
from pathlib import Path
import subprocess
import sys
from urllib.parse import urlsplit


def upload(node, image, credential):
    url = urlsplit(node)
    if url.scheme not in ('http', 'https') or not url.hostname or url.username or url.path not in ('', '/'):
        raise ValueError('Expected an HTTP or HTTPS node origin')
    connect = http.client.HTTPSConnection if url.scheme == 'https' else http.client.HTTPConnection

    def post(path, data, headers):
        conn = connect(url.hostname, url.port, timeout=120)
        try:
            try:
                conn.request('POST', path, body=data, headers=headers)
            except BrokenPipeError:
                # A header rejection can arrive while the file is still being sent.
                pass
            response = conn.getresponse()
            result = json.loads(response.read())
            if response.status != 200:
                raise ValueError(result.get('error', f'HTTP {response.status}'))
            return result
        finally:
            conn.close()

    if image.suffix.lower() != '.bin' or image.name.lower().endswith('-merged.bin'):
        raise ValueError('Select the application .bin for this build target')
    with image.open('rb') as source:
        checksum = hashlib.sha256()
        for block in iter(lambda: source.read(65536), b''):
            checksum.update(block)
        size = source.tell()
        source.seek(0)
        if not credential or '\n' in credential or '\r' in credential:
            raise ValueError('Expected a single-line password or PIN')
        result = subprocess.run(['openssl', 'passwd', '-6', '-stdin'], input=credential.encode() + b'\n',
                                capture_output=True, check=False)
        if result.returncode:
            raise ValueError('OpenSSL with passwd -6 support is required')
        password_hash = result.stdout.decode('ascii').strip()
        return post('/api/firmware/upload', source, {
            'Content-Length': str(size), 'Content-Type': 'application/octet-stream',
            'X-Firmware-SHA256': checksum.hexdigest(), 'X-Password-Hash': password_hash
        })


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('node', help='Node origin, e.g. http://10.20.21.70')
    parser.add_argument('image', type=Path, help='Application .bin for the running build target')
    parser.add_argument('--password-stdin', action='store_true',
                        help='Read the admin password or PIN from the first line of standard input')
    args = parser.parse_args()
    try:
        credential = (sys.stdin.readline().rstrip('\r\n') if args.password_stdin
                      else getpass.getpass('Admin password or active Bluetooth PIN: '))
        if not credential:
            raise ValueError('A credential is required')
        result = upload(args.node, args.image, credential)
        if result.get('rebooting') is not True:
            raise ValueError('Device did not confirm the update')
        print('Update verified. The node is rebooting.')
    except (OSError, ValueError, http.client.HTTPException) as error:
        sys.exit(f'Upload failed: {error}')
