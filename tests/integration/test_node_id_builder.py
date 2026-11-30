"""Strict provisioning arguments must not create or modify flash images."""
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


def crc24(data):
    crc = 0xB704CE
    for value in data:
        crc ^= value << 16
        for _ in range(8):
            crc <<= 1
            if crc & 0x1000000:
                crc ^= 0x1864CFB
    return crc & 0xFFFFFF


def main():
    builder = str(Path(sys.argv[1]).resolve())
    valid = ["--serial", "123", "--role", "vc", "--address", "1"]

    def run(args):
        return subprocess.run([builder, *args], capture_output=True, timeout=5)

    invalid = []
    for flag, values in (
        ("--serial", ["", "-1", "+1", " 1", "1 ", "123junk", "0x", "08",
                      "4294967296", "0x100000000", "18446744073709551616"]),
        ("--address", ["0", "255", "256", "257", "-1", "1x", "4294967297"]),
        ("--role", ["unknown", "PC", "0", ""]),
        ("--offset", ["-1", "1", "1048576", "1048513", "0xffffffc0",
                      "4294967296", "18446744073709551616", "0junk"]),
    ):
        for value in values:
            args = valid.copy()
            if flag in args:
                args[args.index(flag) + 1] = value
            else:
                args += [flag, value]
            invalid.append(args)
    for flag, value in (("--serial", "1"), ("--role", "pc"), ("--address", "2"),
                        ("--offset", "64")):
        args = valid + (["--offset", "0"] if flag == "--offset" else [])
        invalid.append(args + [flag, value])
    invalid.extend([valid + ["--unknown", "1"], valid + ["--offset"],
                    valid[:-1], valid[2:], valid + ["--image", ""]])

    with tempfile.TemporaryDirectory(prefix="node-id-builder-") as directory:
        root = Path(directory)
        image = root / "image.bin"
        original = bytes(range(256))
        for args in invalid:
            for exists in (False, True):
                if exists:
                    image.write_bytes(original)
                else:
                    image.unlink(missing_ok=True)
                result = run(["--image", str(image), *args])
                assert result.returncode == 2, (args, result.stderr)
                assert result.stdout == b"", args
                assert image.read_bytes() == original if exists else not image.exists(), args

        other = root / "other.bin"
        image.write_bytes(original)
        result = run(valid + ["--image", str(image), "--image", str(other)])
        assert result.returncode == 2
        assert image.read_bytes() == original and not other.exists()

        for serial in ("0", "4294967295", "0xffffffff", "077"):
            for role, encoded_role in (("vc", 0), ("pc", 1)):
                for address in ("1", "254", "0xfe"):
                    args = ["--serial", serial, "--role", role, "--address", address]
                    result = run(args)
                    assert result.returncode == 0, result.stderr
                    record = bytes.fromhex(result.stdout.decode())
                    decoded = struct.unpack("<IIBB2sI", record)
                    expected_serial = int(serial, 8 if serial == "077" else 16 if serial.startswith("0x") else 10)
                    assert decoded[:4] == (0x4E444944, expected_serial, encoded_role, int(address, 0))
                    assert decoded[4] == b"\0\0" and decoded[5] == crc24(record[:12])

        image.write_bytes(original)
        result = run(valid + ["--image", str(image), "--offset", "64"])
        assert result.returncode == 0, result.stderr
        stored = image.read_bytes()
        assert stored[:64] == original[:64] and stored[128:] == original[128:]
        assert stored[64:80] == bytes.fromhex(run(valid).stdout.decode())
        assert stored[80:128] == b"\xff" * 48
        image.unlink()
        result = run(valid + ["--image", str(image), "--offset", "1048512"])
        assert result.returncode == 0, result.stderr
        stored = image.read_bytes()
        assert len(stored) == 1048576 and stored[:1048512] == b"\xff" * 1048512


if __name__ == "__main__":
    main()
