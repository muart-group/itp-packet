# itp-packet
[![CI](https://github.com/muart-group/itp-packet/actions/workflows/ci.yml/badge.svg?branch=v2)](https://github.com/muart-group/itp-packet/actions/workflows/ci.yml)
[![codecov](https://codecov.io/gh/muart-group/itp-packet/branch/v2/graph/badge.svg)](https://codecov.io/gh/muart-group/itp-packet)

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
`test/` holds host tests: they build the library with your machine's compiler and run it against simulated devices, so they need no hardware. They use [GoogleTest](https://github.com/google/googletest), the framework ESPHome uses for its own C++ tests.
```sh
test/run.sh                   # build and run everything
test/run.sh -R MhkFahrenheit  # only the tests whose name matches
```
You need CMake 3.20 or newer and a C++20 compiler; GoogleTest is downloaded on the first run, and the build goes in `build/`. None of this is needed to use or change the library: a device build only compiles `src/`.

To add tests, add `TEST(...)` cases to a `test/test_*.cpp` file or create a new one; every file with that name pattern is picked up. `test/host.h` has the clock the tests control (`itp_test::now_ms`).

### Coverage
```sh
test/coverage.sh  # build with coverage, run the tests, print how much of src/ they exercise
```
This needs [gcovr](https://gcovr.com) as well (`pipx install gcovr`). It prints a table per file and writes `build/coverage/coverage.xml`. There is no target to hit: the number is there to show which packets and fields no test touches yet.

## Formatting
The code is formatted with clang-format using the `.clang-format` in this repo. Versions differ in a few details, so use the same one as CI. The script fetches the version in `CLANG_FORMAT_VERSION` with pipx or uv; the devcontainer sets that for you, otherwise set it first:
```sh
export CLANG_FORMAT_VERSION=23.1.5
test/format.sh          # format src/ and test/
test/format.sh --check  # only report what would change
```

## CI
Pull requests to `v2` and pushes to it run `test/run.sh` with gcc and clang, `test/format.sh --check` and `test/coverage.sh` (`.github/workflows/ci.yml`). The results are shown on the pull request; they are information for the reviewer and don't block a merge. The coverage table is on the run's summary page, and the report goes to [Codecov](https://codecov.io/gh/muart-group/itp-packet), which draws the badge at the top.
