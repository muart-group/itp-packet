# itp-packet
### Packet parsing, generation, and utilities for the ITP protocol.
Originally extracted from the [Mitsubishi ITP ESPHome component](https://github.com/muart-group/esphome-components/tree/dev/components/mitsubishi_itp), this library's goal is to abstract the handling of ITP packets' inner workings and quirks to allow components to focus on the high-level meaning of each packet (i.e. providing functions and enums instead of requiring direct byte manipulation).


## Usage
In the [Mitsubishi ITP ESPHome component](https://github.com/muart-group/esphome-components/tree/dev/components/mitsubishi_itp) this library is primarily used by:
- Using the RawPacket constructor to create a RawPacket from an array of bytes.
- Using specific Packet constructors to wrap the RawPacket with useful functions.
- Implementing the PacketProcessor interface to easily handle incoming packets.

## Including
To include in your custom component, you can use:
```python
async def to_code(config):
    cg.add_library(
        name="itp-packet",
        repository="https://github.com/muart-group/itp-packet.git",
        version="main"
    )
```

To include in your config from the GitHub repo, use:
```yaml
esphome:
  ...
  libraries:
    - itp-packet=https://github.com/muart-group/itp-packet.git#main
```

For local development you can include the path to this repo locally using ESPHome config:
```yaml
esphome:
  ...
  libraries:
    - itp-packet=file:///workspaces/itp-packet
```

## Tests
`test/` holds host tests that build the library with your machine's compiler (C++20) and need no hardware:
```sh
test/run.sh
```

## Formatting
The code is formatted with clang-format 23.1.5 using the `.clang-format` in this repo. Other versions format a few things differently, so use this one (the script fetches it with pipx or uv):
```sh
test/format.sh          # format src/ and test/
test/format.sh --check  # only report what would change
```

## CI
Pull requests to `v2` and pushes to it run `test/run.sh` with gcc and clang, and `test/format.sh --check` (`.github/workflows/ci.yml`).
