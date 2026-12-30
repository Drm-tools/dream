"""DRM+ MDI file transport, control CRCs and grouping, without RF or a codec."""
import binascii
from pathlib import Path
import subprocess
import sys
import tempfile

DREAM = Path(sys.argv[1]).resolve()


def crc(data):
    return (binascii.crc_hqx(data, 0xffff) ^ 0xffff).to_bytes(2, 'big')


def packet(i, fault=None):
    f = i % 4
    # ES 201 980 §6.3, a data service repeated twice, 4-QAM EEP 0.
    channel = ((0, 1, 1, 2)[f] << 17) | (1 << 16) | (3 << 10) | (1 << 5) | ((f % 2) << 1)
    service = (0xd00001 << 20) | (1 << 12)
    params = (channel << 88) | (service << 44) | service
    check = 255
    for bit in f'{params:0108b}0000':
        feedback = (check >> 7) ^ int(bit)
        check = ((check << 1) & 255) ^ (29 if feedback else 0)
    fac = (params << 12) | ((check ^ 255) << 4)
    if fault == 'fac':
        fac ^= 16
    layout = bytes.fromhex('000001d1')
    tags = {
        '*ptr': b'DMDI' + bytes([0, int(fault != 'version'), 0, 0]),
        'robm': bytes([4]),
        'dlfc': ((0xfffffffe+i) % 2**32).to_bytes(4, 'big'),
        'fac_': fac.to_bytes(15, 'big'),
        'sdci': layout,
        'str0': bytes([i]) * (464 if fault == 'size' else 465),
    }
    if not f:
        body = (bytes([0, 6])+layout).ljust(114, b'\0')
        tags['sdc_'] = body + (bytes(2) if fault == 'sdc' else crc(body))
    payload = b''.join(k.encode() + (8*len(v)).to_bytes(4, 'big') + v for k, v in tags.items())
    header = b'AF' + len(payload).to_bytes(4, 'big') + bytes([0, i, 0x90, 84])
    return header + payload + crc(header + payload)


with tempfile.TemporaryDirectory() as work:
    source = Path(work)/'input.mdi'
    iq = Path(work)/'out.iq192'

    def run(data, valid):
        source.write_bytes(data)
        result = subprocess.run([DREAM, '-n', '-t', '--mode-e', '--mdiin', source, '--iq-out', iq],
                                cwd=work, capture_output=True, timeout=15)
        if (result.returncode == 0) != valid:
            raise RuntimeError(result.stderr.decode(errors='replace'))
        if valid:
            assert iq.stat().st_size == 8*19200*8
            output = iq.read_bytes()
            iq.unlink()
            return output
        assert not iq.exists()

    frames = [packet(i) for i in range(8)]
    reference = run(b''.join(frames), True)
    assert run(b''.join(frames[i] for i in [0, 2, 1, 1, 3, 5, 4, 6, 7]), True) == reference
    for fault in ['version', 'fac', 'sdc', 'size']:
        run(packet(0, fault) + b''.join(frames[1:4]), False)
    run(frames[0][:-1], False)
    run(frames[0] + frames[2] + frames[3], False)
    run(frames[0][:-2] + bytes(2), False)
