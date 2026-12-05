"""
TLS coverage for libbitcoin-server secure bindings (a service's `safe`).

Every service accepts TLS 1.3 only, on the libbitcoin-network TLS stack. These
tests reach each listed secure binding with three clients:

    python ssl    handshake, request and answer, refusal of TLS 1.2,
                  certificate verification, client authentication
    raw hello     hand-built ClientHello messages: group, share and cipher
                  suite selection, HelloRetryRequest, and the alert for each
                  malformed or unsupported offer
    openssl       s_client per key exchange group, including the hybrid
                  X25519MLKEM768 (OpenSSL 3.5 or later)

Run with:
    pytest test_tls.py --tls-services=electrum@localhost:50002
    pytest test_tls.py --tls-services=native@localhost:8182 \\
        --tls-ca=cert.pem --tls-auth-service=electrum@localhost:50004 \\
        --tls-client-cert=client.pem --tls-client-key=client.key
"""

from __future__ import annotations

import base64
import json
import os
import random
import re
import select
import shutil
import socket
import ssl
import struct
import subprocess
import time
from dataclasses import dataclass

import pytest

_TIMEOUT = 10.0
_SILENCE = 3.0

HTTP_SERVICES = ("native", "esplora", "admin", "bitcoind", "btcd")
LINE_SERVICES = ("electrum", "sparrow")


# ─── Services ────────────────────────────────────────────────────────────────

@dataclass(frozen=True)
class Service:
    name: str
    host: str
    port: int

    def __str__(self):
        return f"{self.name}@{self.host}:{self.port}"


def _parse_services(value: str) -> list[Service]:
    services = []
    for item in filter(None, (part.strip() for part in value.split(","))):
        name, _, authority = item.partition("@")
        host, _, port = authority.rpartition(":")
        if name not in HTTP_SERVICES + LINE_SERVICES or not host or \
                not port.isdigit():
            raise pytest.UsageError(f"bad TLS service '{item}', expected "
                "<service>@<host>:<port> with service one of "
                f"{', '.join(HTTP_SERVICES + LINE_SERVICES)}")
        services.append(Service(name, host.strip("[]"), int(port)))
    return services


def pytest_generate_tests(metafunc):
    config = metafunc.config
    if "svc" in metafunc.fixturenames:
        services = _parse_services(config.getoption("--tls-services"))
        params = [pytest.param(svc, id=str(svc)) for svc in services] or [
            pytest.param(None, marks=pytest.mark.skip(
                reason="no --tls-services"))]
        metafunc.parametrize("svc", params)
    if "auth_svc" in metafunc.fixturenames:
        services = _parse_services(config.getoption("--tls-auth-service"))
        params = [pytest.param(svc, id=str(svc)) for svc in services] or [
            pytest.param(None, marks=pytest.mark.skip(
                reason="no --tls-auth-service"))]
        metafunc.parametrize("auth_svc", params)


def _credential(config, svc: Service):
    if svc.name in ("bitcoind", "btcd"):
        user = config.getoption(f"--{svc.name}-username")
        password = config.getoption(f"--{svc.name}-password")
        if user is not None:
            return f"{user}:{password or ''}"
    return None


def _request(config, svc: Service) -> bytes:
    """A request the service answers on a new connection."""
    if svc.name in LINE_SERVICES:
        return (json.dumps({"jsonrpc": "2.0", "id": 1,
            "method": "server.version", "params": ["tls-test", "1.4"]}) +
            "\n").encode()

    host = f"{svc.host}:{svc.port}"
    if svc.name in ("bitcoind", "btcd"):
        body = json.dumps({"jsonrpc": "1.0", "id": 1,
            "method": "getblockcount", "params": []}).encode()
        head = (f"POST / HTTP/1.1\r\nHost: {host}\r\n"
            "Content-Type: application/json\r\n"
            f"Content-Length: {len(body)}\r\n")
        credential = _credential(config, svc)
        if credential:
            head += ("Authorization: Basic " +
                base64.b64encode(credential.encode()).decode() + "\r\n")
        return (head + "Connection: close\r\n\r\n").encode() + body

    target = {"native": "/v1/top?format=json",
              "esplora": "/blocks/tip/height",
              "admin": "/"}[svc.name]
    return (f"GET {target} HTTP/1.1\r\nHost: {host}\r\n"
        "Connection: close\r\n\r\n").encode()


def _is_answer(svc: Service, data: bytes) -> bool:
    """True when data holds the service's reply to _request."""
    if svc.name in LINE_SERVICES:
        if b"\n" not in data:
            return False
        try:
            reply = json.loads(data.split(b"\n", 1)[0])
        except ValueError:
            return False
        return isinstance(reply, dict) and isinstance(reply.get("result"),
            list)

    if b"\r\n\r\n" not in data:
        return False
    status = data.split(b"\r\n", 1)[0]
    if not status.startswith(b"HTTP/1.1 "):
        return False
    # bitcoind, btcd and admin may answer 401 when a credential is configured.
    return svc.name not in ("native", "esplora") or b" 200 " in status


def _read_answer(sock, svc: Service) -> bytes:
    data = b""
    while not _is_answer(svc, data):
        chunk = sock.recv(65536)
        if not chunk:
            break
        data += chunk
    return data


# ─── Python ssl ──────────────────────────────────────────────────────────────

def _context(minimum=ssl.TLSVersion.TLSv1_3, maximum=ssl.TLSVersion.TLSv1_3,
             ca=None, cert=None, key=None) -> ssl.SSLContext:
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.minimum_version = minimum
    context.maximum_version = maximum
    context.check_hostname = False
    if ca:
        context.load_verify_locations(ca)
        context.verify_mode = ssl.CERT_REQUIRED
    else:
        context.verify_mode = ssl.CERT_NONE
    if cert:
        context.load_cert_chain(cert, key)
    return context


def _connect(svc: Service, context: ssl.SSLContext) -> ssl.SSLSocket:
    raw = socket.create_connection((svc.host, svc.port), timeout=_TIMEOUT)
    try:
        return context.wrap_socket(raw, server_hostname=svc.host)
    except BaseException:
        raw.close()
        raise


def _exchange(config, svc: Service, context: ssl.SSLContext) -> bytes:
    """Handshake, send the service request and return what was read."""
    with _connect(svc, context) as sock:
        sock.sendall(_request(config, svc))
        return _read_answer(sock, svc)


def test_tls13_request_answered(svc, request):
    """A TLS 1.3 connection carries the service's request and answer."""
    with _connect(svc, _context()) as sock:
        assert sock.version() == "TLSv1.3"
        sock.sendall(_request(request.config, svc))
        data = _read_answer(sock, svc)
    assert _is_answer(svc, data), data[:200]


def test_tls13_connections_in_sequence(svc, request):
    """Several connections in turn each complete a handshake and exchange."""
    for _ in range(5):
        data = _exchange(request.config, svc, _context())
        assert _is_answer(svc, data), data[:200]


def test_tls12_refused(svc):
    """A client limited to TLS 1.2 gets no session."""
    with pytest.raises((ssl.SSLError, ConnectionError)):
        _connect(svc, _context(minimum=ssl.TLSVersion.TLSv1_2,
            maximum=ssl.TLSVersion.TLSv1_2)).close()


def test_certificate_presented(svc, request):
    """The server presents a certificate, verified when --tls-ca is given."""
    ca = request.config.getoption("--tls-ca")
    with _connect(svc, _context(ca=ca)) as sock:
        assert sock.getpeercert(binary_form=True)


def test_certificate_wrong_anchor_refused(svc, tmp_path):
    """A client that trusts another anchor does not accept the server."""
    anchor = _make_certificate(tmp_path, "anchor")
    with pytest.raises(ssl.SSLCertVerificationError):
        _connect(svc, _context(ca=anchor[0])).close()


def test_clear_request_not_answered(svc, request):
    """A request sent without TLS gets no answer from a secure binding."""
    with socket.create_connection((svc.host, svc.port),
            timeout=_TIMEOUT) as sock:
        sock.settimeout(_SILENCE)
        sock.sendall(_request(request.config, svc))
        data = b""
        try:
            while chunk := sock.recv(65536):
                data += chunk
        except (socket.timeout, ConnectionError):
            pass
    assert not data.startswith((b"HTTP/", b"{")), data[:200]


# ─── Client authentication (a service with cert_auth) ────────────────────────

def _make_certificate(directory, name):
    """A throwaway self-signed P-256 certificate and key, via openssl."""
    openssl = shutil.which("openssl")
    if not openssl:
        pytest.skip("needs openssl to make a certificate")
    cert, key = directory / f"{name}.pem", directory / f"{name}.key"
    subprocess.run([openssl, "req", "-x509", "-newkey", "ec", "-pkeyopt",
        "ec_paramgen_curve:P-256", "-nodes", "-keyout", str(key), "-out",
        str(cert), "-days", "1", "-subj", f"/CN={name}"], check=True,
        capture_output=True)
    return str(cert), str(key)


def _refused(config, svc: Service, context: ssl.SSLContext) -> bool:
    """True when the server ends the session before answering."""
    try:
        data = _exchange(config, svc, context)
    except (ssl.SSLError, ConnectionError, socket.timeout):
        return True
    return not _is_answer(svc, data)


def test_client_without_certificate_refused(auth_svc, request):
    """A service with cert_auth refuses a client that sends no certificate."""
    assert _refused(request.config, auth_svc, _context())


def test_client_untrusted_certificate_refused(auth_svc, request, tmp_path):
    """A client certificate outside the cert_auth directory is refused."""
    cert, key = _make_certificate(tmp_path, "untrusted")
    assert _refused(request.config, auth_svc, _context(cert=cert, key=key))


def test_client_trusted_certificate_answered(auth_svc, request):
    """A client certificate from the cert_auth directory is accepted."""
    cert = request.config.getoption("--tls-client-cert")
    key = request.config.getoption("--tls-client-key")
    if not cert:
        pytest.skip("needs --tls-client-cert")
    data = _exchange(request.config, auth_svc, _context(cert=cert, key=key))
    assert _is_answer(auth_svc, data), data[:200]


# ─── Raw ClientHello ─────────────────────────────────────────────────────────

TLS13, TLS12 = 0x0304, 0x0303
AES128, AES256, CHACHA, CCM = 0x1301, 0x1302, 0x1303, 0x1304
P256, P384, P521, X25519, HYBRID = 0x0017, 0x0018, 0x0019, 0x001D, 0x11EC
ECDSA_P256, ECDSA_P384, RSA_PSS = 0x0403, 0x0503, 0x0804
EXT_SUPPORTED_GROUPS, EXT_SIGNATURES, EXT_VERSIONS, EXT_KEY_SHARE = \
    0x000A, 0x000D, 0x002B, 0x0033

MLKEM_Q = 3329
MLKEM768_KEY = 1184
MLKEM768_CIPHERTEXT = 1088

P256_G = bytes.fromhex(
    "04"
    "6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296"
    "4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5")
P384_G = bytes.fromhex(
    "04"
    "aa87ca22be8b05378eb1c71ef320ad746e1d3b628ba79b9859f741e082542a38"
    "5502f25dbf55296c3a545e3872760ab7"
    "3617de4a96262c6f5d9e98bf9292dc29f8f41dbd289a147ce9da3113b5f0b8c0"
    "0a60b1ce1d7e819d7a431d7c90ea0e5f")

HRR_RANDOM = bytes.fromhex(
    "cf21ad74e59a6111be1d8c021e65b891c2a211167abb8c5e079e09e2c8a8339c")
ALERTS = {10: "unexpected_message", 22: "record_overflow",
          40: "handshake_failure", 47: "illegal_parameter",
          50: "decode_error", 70: "protocol_version", 80: "internal_error",
          109: "missing_extension"}


def _u16(value):
    return struct.pack(">H", value)


def _vector8(data):
    return bytes([len(data)]) + data


def _vector16(data):
    return _u16(len(data)) + data


def _extension(kind, body):
    return _u16(kind) + _vector16(body)


def _x25519():
    return os.urandom(32)


def _mlkem_key(coefficient=None):
    """An ML-KEM-768 encapsulation key: 768 12-bit coefficients and rho."""
    coefficients = [random.randrange(MLKEM_Q) for _ in range(768)]
    if coefficient is not None:
        coefficients[100] = coefficient
    out = bytearray()
    for index in range(0, 768, 2):
        low, high = coefficients[index], coefficients[index + 1]
        out += bytes([low & 0xFF, (low >> 8) | ((high & 0xF) << 4),
            high >> 4])
    return bytes(out) + os.urandom(32)


def _hybrid(coefficient=None):
    return _mlkem_key(coefficient) + _x25519()


SHARES = {
    HYBRID: _hybrid,
    X25519: _x25519,
    P256: lambda: P256_G,
    P384: lambda: P384_G,
}


def _hello(groups=(HYBRID, X25519, P256, P384), shares=None,
           suites=(AES128, AES256, CHACHA), versions=(TLS13,),
           signatures=(ECDSA_P256, ECDSA_P384, RSA_PSS), compression=b"\x00",
           extra=b"") -> bytes:
    """
    A ClientHello record. shares is a list of (group, share), None omits the
    key_share extension. versions None omits supported_versions (a TLS 1.2
    hello).
    """
    if shares is not None and not isinstance(shares, list):
        raise TypeError("shares is a list of (group, share)")
    extensions = b""
    if versions is not None:
        extensions += _extension(EXT_VERSIONS,
            _vector8(b"".join(_u16(v) for v in versions)))
    extensions += _extension(EXT_SUPPORTED_GROUPS,
        _vector16(b"".join(_u16(g) for g in groups)))
    extensions += _extension(EXT_SIGNATURES,
        _vector16(b"".join(_u16(s) for s in signatures)))
    if shares is not None:
        extensions += _extension(EXT_KEY_SHARE, _vector16(b"".join(
            _u16(group) + _vector16(share) for group, share in shares)))
    extensions += extra

    body = _u16(TLS12) + os.urandom(32) + _vector8(os.urandom(32))
    body += _vector16(b"".join(_u16(s) for s in suites))
    body += _vector8(compression) + _vector16(extensions)
    message = b"\x01" + len(body).to_bytes(3, "big") + body
    return b"\x16\x03\x01" + _vector16(message)


def _default_hello(**kwargs) -> bytes:
    """A ClientHello with an X25519 share, selected with or without ML-KEM."""
    kwargs.setdefault("shares", [(X25519, _x25519())])
    return _hello(**kwargs)


@dataclass
class Reply:
    kind: str                 # ServerHello, HelloRetryRequest, alert, closed
    suite: int = 0
    group: int = 0
    share: int = 0            # server key share size (ServerHello)
    alert: str = ""

    def __str__(self):
        if self.kind == "alert":
            return f"alert {self.alert}"
        if self.kind == "closed":
            return "closed"
        return (f"{self.kind} suite 0x{self.suite:04x} group "
            f"0x{self.group:04x} share {self.share}")


def _read_exact(sock, size):
    data = b""
    while len(data) < size:
        chunk = sock.recv(size - len(data))
        if not chunk:
            raise EOFError
        data += chunk
    return data


def _probe(svc: Service, record: bytes) -> Reply:
    """Send one ClientHello record and parse the server's first record."""
    with socket.create_connection((svc.host, svc.port),
            timeout=_TIMEOUT) as sock:
        sock.sendall(record)
        try:
            header = _read_exact(sock, 5)
            body = _read_exact(sock, struct.unpack(">H", header[3:5])[0])
        except (EOFError, ConnectionError, socket.timeout):
            return Reply("closed")

    if header[0] == 0x15:
        return Reply("alert", alert=ALERTS.get(body[1], str(body[1])))
    assert header[0] == 0x16 and body[0] == 2, header.hex()

    offset = 4 + 2
    server_random = body[offset:offset + 32]
    offset += 32
    offset += 1 + body[offset]
    suite = struct.unpack(">H", body[offset:offset + 2])[0]
    offset += 2 + 1
    end = offset + 2 + struct.unpack(">H", body[offset:offset + 2])[0]
    offset += 2
    kind = "HelloRetryRequest" if server_random == HRR_RANDOM else \
        "ServerHello"
    reply = Reply(kind, suite=suite)
    while offset < end:
        extension, size = struct.unpack(">HH", body[offset:offset + 4])
        data = body[offset + 4:offset + 4 + size]
        offset += 4 + size
        if extension == EXT_KEY_SHARE:
            reply.group = struct.unpack(">H", data[:2])[0]
            if kind == "ServerHello":
                reply.share = struct.unpack(">H", data[2:4])[0]
    return reply


@pytest.mark.parametrize("groups, shares, group, share", [
    pytest.param((HYBRID,), (HYBRID,), HYBRID,
        MLKEM768_CIPHERTEXT + 32, id="x25519mlkem768"),
    pytest.param((X25519,), (X25519,), X25519, 32, id="x25519"),
    pytest.param((P256,), (P256,), P256, 65, id="p256"),
    pytest.param((P384,), (P384,), P384, 97, id="p384"),
    pytest.param((X25519, HYBRID), (X25519, HYBRID), HYBRID,
        MLKEM768_CIPHERTEXT + 32, id="server_prefers_hybrid"),
    pytest.param((P384, P256, X25519), (P384, P256, X25519), X25519, 32,
        id="server_prefers_x25519"),
    pytest.param((HYBRID, X25519), (X25519,), X25519, 32,
        id="hybrid_without_share_x25519_with"),
    pytest.param((P256, P384), (P384,), P384, 97,
        id="p256_without_share_p384_with"),
])
def test_hello_group_selected(svc, groups, shares, group, share):
    """The server's preferred mutual group with a share is selected."""
    reply = _probe(svc, _hello(groups=groups,
        shares=[(g, SHARES[g]()) for g in shares]))
    assert (reply.kind, reply.group, reply.share) == \
        ("ServerHello", group, share), str(reply)


@pytest.mark.parametrize("groups, group", [
    pytest.param((HYBRID,), HYBRID, id="x25519mlkem768"),
    pytest.param((P256,), P256, id="p256"),
    pytest.param((P384, X25519), X25519, id="server_prefers_x25519"),
])
def test_hello_without_share_retried(svc, groups, group):
    """A mutual group without a share gets a HelloRetryRequest for it."""
    reply = _probe(svc, _hello(groups=groups, shares=[]))
    assert (reply.kind, reply.group) == ("HelloRetryRequest", group), \
        str(reply)


@pytest.mark.parametrize("suites, suite", [
    pytest.param((AES128,), AES128, id="aes_128_gcm_sha256"),
    pytest.param((AES256,), AES256, id="aes_256_gcm_sha384"),
    pytest.param((CHACHA,), CHACHA, id="chacha20_poly1305_sha256"),
    pytest.param((CHACHA, AES256, AES128), AES128, id="server_prefers_aes128"),
    pytest.param((CCM, AES256), AES256, id="ccm_skipped"),
])
def test_hello_suite_selected(svc, suites, suite):
    """The server's preferred mutual cipher suite is selected."""
    reply = _probe(svc, _default_hello(suites=suites))
    assert (reply.kind, reply.suite) == ("ServerHello", suite), str(reply)


def _bad_hellos():
    x = _x25519
    return [
        # Shares (draft-ietf-tls-ecdhe-mlkem, RFC 8446 4.2.8, FIPS 203 7.2).
        ("hybrid_share_short", lambda: _hello(groups=(HYBRID,),
            shares=[(HYBRID, _hybrid()[:-1])]), "illegal_parameter"),
        ("hybrid_share_long", lambda: _hello(groups=(HYBRID,),
            shares=[(HYBRID, _hybrid() + b"\x00")]), "illegal_parameter"),
        ("hybrid_share_x25519_only", lambda: _hello(groups=(HYBRID,),
            shares=[(HYBRID, x())]), "illegal_parameter"),
        ("hybrid_key_coefficient_q", lambda: _hello(groups=(HYBRID,),
            shares=[(HYBRID, _hybrid(MLKEM_Q))]), "illegal_parameter"),
        ("hybrid_key_coefficient_max", lambda: _hello(groups=(HYBRID,),
            shares=[(HYBRID, _hybrid(4095))]), "illegal_parameter"),
        ("hybrid_x25519_zero", lambda: _hello(groups=(HYBRID,),
            shares=[(HYBRID, _mlkem_key() + bytes(32))]),
            "illegal_parameter"),
        ("x25519_zero", lambda: _hello(groups=(X25519,),
            shares=[(X25519, bytes(32))]), "illegal_parameter"),
        ("x25519_short", lambda: _hello(groups=(X25519,),
            shares=[(X25519, x()[:31])]), "illegal_parameter"),
        ("p256_off_curve", lambda: _hello(groups=(P256,),
            shares=[(P256, P256_G[:-1] + bytes([P256_G[-1] ^ 1]))]),
            "illegal_parameter"),
        ("p256_compressed", lambda: _hello(groups=(P256,),
            shares=[(P256, b"\x02" + P256_G[1:33])]), "illegal_parameter"),
        # Versions (RFC 8446 4.2.1).
        ("tls12_hello", lambda: _default_hello(versions=None),
            "protocol_version"),
        ("versions_without_tls13", lambda: _default_hello(versions=(TLS12,)),
            "protocol_version"),
        # Negotiation (RFC 8446 4.1.1, 9.2).
        ("no_mutual_group", lambda: _hello(groups=(P521,),
            shares=[(P521, b"\x04" + bytes(132))]), "handshake_failure"),
        ("no_mutual_suite", lambda: _default_hello(suites=(CCM,)),
            "handshake_failure"),
        ("no_ecdsa_signature", lambda: _default_hello(signatures=(RSA_PSS,)),
            "handshake_failure"),
        ("no_key_share", lambda: _hello(shares=None), "missing_extension"),
        # Encoding (RFC 8446 4.1.2, 4.2).
        ("duplicate_extension", lambda: _default_hello(
            extra=_extension(EXT_SUPPORTED_GROUPS, _vector16(_u16(X25519)))),
            "illegal_parameter"),
        ("compression_nonzero", lambda: _default_hello(compression=b"\x01"),
            "illegal_parameter"),
    ]


@pytest.mark.parametrize("make, alert", [
    pytest.param(make, alert, id=name) for name, make, alert in _bad_hellos()])
def test_hello_refused_with_alert(svc, make, alert):
    """A malformed or unsupported ClientHello gets the specified alert."""
    reply = _probe(svc, make())
    assert (reply.kind, reply.alert) == ("alert", alert), str(reply)


def test_hello_then_close_leaves_service_up(svc, request):
    """ClientHellos abandoned mid-handshake do not hold up the next client."""
    for _ in range(20):
        with socket.create_connection((svc.host, svc.port),
                timeout=_TIMEOUT) as sock:
            sock.sendall(_default_hello()[:100])
    data = _exchange(request.config, svc, _context())
    assert _is_answer(svc, data), data[:200]


# ─── openssl s_client ────────────────────────────────────────────────────────

def _openssl(config):
    path = shutil.which(config.getoption("--tls-openssl"))
    if not path:
        pytest.skip("needs openssl (--tls-openssl)")
    version = subprocess.run([path, "version"], capture_output=True,
        text=True).stdout
    match = re.match(r"OpenSSL (\d+)\.(\d+)", version)
    return path, (int(match[1]), int(match[2])) if match else (0, 0)


def _s_client(openssl, svc: Service, group: str, data: bytes):
    """Run s_client with one group, send data, return its output."""
    process = subprocess.Popen([openssl, "s_client", "-connect",
        f"{svc.host}:{svc.port}", "-servername", svc.host, "-tls1_3",
        "-groups", group, "-ign_eof"], stdin=subprocess.PIPE,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    output = b""
    try:
        process.stdin.write(data)
        process.stdin.flush()
        deadline = time.monotonic() + _TIMEOUT
        while time.monotonic() < deadline:
            ready, _, _ = select.select([process.stdout], [], [], 0.2)
            if ready:
                chunk = os.read(process.stdout.fileno(), 65536)
                if not chunk:
                    break
                output += chunk
                if _is_answer(svc, output.split(b"---\n")[-1].lstrip()):
                    break
    finally:
        process.kill()
        process.wait()
    return output.decode(errors="replace")


@pytest.mark.parametrize("group, minimum, shown", [
    pytest.param("X25519MLKEM768", (3, 5),
        "Negotiated TLS1.3 group: X25519MLKEM768", id="x25519mlkem768"),
    pytest.param("X25519", (3, 0), "Peer Temp Key: X25519", id="x25519"),
    pytest.param("P-256", (3, 0), "prime256v1", id="p256"),
    pytest.param("P-384", (3, 0), "secp384r1", id="p384"),
])
def test_openssl_group_negotiated(svc, request, group, minimum, shown):
    """OpenSSL completes a handshake on each group and is answered."""
    openssl, version = _openssl(request.config)
    if version < minimum:
        pytest.skip(f"needs OpenSSL {minimum[0]}.{minimum[1]}")
    output = _s_client(openssl, svc, group, _request(request.config, svc))
    assert shown in output, output[-1000:]
    reply = output.split("---\n")[-1].lstrip().encode()
    assert _is_answer(svc, reply), output[-1000:]
