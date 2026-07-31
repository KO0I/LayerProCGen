# Save-state binary format

The C++ save-state format is a portable, deterministic format. It is **not** claimed to be byte-compatible with the legacy C# `WorldStateBinary` stream, which has no magic or version header and emits dictionary iteration order.

All integers are fixed-width and little-endian. Signed integers use their two's-complement 32-bit representation.

## Version 1

The 16-byte header is:

| Offset | Size | Meaning |
|---:|---:|---|
| 0 | 8 | ASCII magic `LPCGSAVE` |
| 8 | 2 | Format version (`1`) |
| 10 | 2 | Header size (`16`) |
| 12 | 4 | Payload size in bytes |

The payload contains exactly four sections in this order: bool (tag 1), `int32_t` (tag 2), `Point` (tag 3), and `Point3` (tag 4). Each section has a one-byte tag, three zero reserved bytes, and a `uint32_t` entry count. Entries are sorted by signed `int32_t` key and contain the key, a `uint32_t` value count, then packed values. Bool values are one byte (`0` or `1`); points are two or three consecutive `int32_t` coordinates.

Decoders reject unknown versions, invalid reserved fields, duplicate keys, invalid bool bytes, mismatched lengths, trailing bytes, truncation, and configured size-limit violations. File saves write a temporary sibling and atomically replace the destination (POSIX `rename`, Windows `MoveFileExW`).
