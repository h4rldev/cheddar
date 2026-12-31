# cheddar

A theme loader for the cheese UI stack. Cheddar decodes a theme file in v1
line format, JSON, or KDL v2 into cheese's public theme seam: a palette and
ordered class/role style rows. It is values-only and codec-only: no expressions,
selectors, widgets, renderers, or GUI dependency.

## Table of contents

- [Theme contract](#theme-contract)
- [Theme file format](#theme-file-format)
- [API](#api)
- [Hot reload](#hot-reload)
- [Example](#example)
- [Documentation](#documentation)
- [Build and tests](#build-and-tests)
- [Dependencies](#dependencies)
- [License](#license)

## Theme contract

`cheddar_theme_t` holds a `cheese_theme_t` palette plus ordered decoded rows.
Palette tokens a file omits keep the `cheese_theme_dark` defaults. Decoded
storage lives in the caller's arena; clear that arena to release it.

Cheddar owns the file format, parsing, validation, and row materialisation.
Cheese owns the seam and vocabulary: `cheese_theme_apply`,
`cheese_theme_apply_rules`, `cheese_style_t`, and the property registry.
Cheddar never adds a cheese API name, widget, or renderer. Callback properties
are rejected at load in addition to cheese's own apply-time rejection.

## Theme file format

Cheddar supports three formats selected by a `cheddar_format_t` bitmask. Zero
selects `CHEDDAR_FORMAT_V1`; combine `CHEDDAR_FORMAT_V1`,
`CHEDDAR_FORMAT_JSON`, and `CHEDDAR_FORMAT_KDL` to try formats in that order
and accept the first that decodes. Colors are `0xAARRGGBB` strings in JSON and
KDL; numbers stay numeric.

The v1 format is ASCII, line-oriented, and ignores blank lines and lines
starting with `#`. Values are `0xAARRGGBB` colors or decimal numbers. Sections:

```ini
[palette]
background = 0xFF102A43
surface = 0xFF163A5C
radius_md = 18

[base]
text = 0xFFF0F6FC

[rule]
class = clicker-muted
role = button
bg = 0xFF254E70
border/width = 2
padding = 12
```

- `[palette]` keys are `cheese_theme_t` field names.
- `[base]` sets the root style as a row with no class.
- `[rule]` starts a class row; `class` names the class and optional `role`
  maps a built-in role token. Repeated rows are later rows and win in order.
- Other keys are `cheese_style_t` fields or registered property-bag names.
  Supported kinds are COLOR, F32, I32, and U32. Unknown names, kind mismatches,
  PTR values, string values, and callback properties fail with an error string.

The JSON schema mirrors the sections with `palette` and `base` objects plus an
ordered `rules` array:

```json
{
  "palette": {"background": "0xFF102A43", "radius_md": 18},
  "base": {"text": "0xFFF0F6FC"},
  "rules": [
    {
      "class": "clicker-muted",
      "role": "button",
      "bg": "0xFF254E70",
      "border/width": 2,
      "padding": 12
    }
  ]
}
```

The KDL schema uses top-level `palette`, `base`, and `rule` nodes whose child
nodes are keys with one value. Quote keys containing `/`:

```kdl
palette {
  background "0xFF102A43"
  radius_md 18
}
base {
  text "0xFFF0F6FC"
}
rule {
  class "clicker-muted"
  role "button"
  bg "0xFF254E70"
  "border/width" 2
  padding 12
}
```

## API

```c
#include <cheddar.h>

b32 cheddar_theme_load_file(cheese_t *cheese, arena_t *arena,
                            const cstr *path, cheddar_format_t formats,
                            cheddar_theme_t *out, string *err);

b32 cheddar_theme_parse(cheese_t *cheese, arena_t *arena,
                        const u8 *data, u64 size,
                        cheddar_format_t formats, cheddar_theme_t *out,
                        string *err);

void cheddar_theme_apply(cheese_t *cheese, const cheddar_theme_t *theme);

void cheddar_theme_apply_frame(cheese_t *cheese,
                               const cheddar_theme_t *theme);

cheddar_reload_t *cheddar_reload_new(cheese_t *cheese, arena_t *arena,
                                     const cstr *path,
                                     cheddar_format_t formats, string *err);

b32 cheddar_reload_poll(cheddar_reload_t *reload, string *err);

const cheddar_theme_t *cheddar_reload_theme(const cheddar_reload_t *reload);

void cheddar_reload_free(cheddar_reload_t *reload);
```

`cheddar_theme_apply` applies the palette once through
`cheese_theme_apply`. `cheddar_theme_apply_frame` rebuilds the frame-scoped
`cheese_theme_rule_t` rows and calls `cheese_theme_apply_rules`; call it after
`cheese_begin`, every frame or on a reload. Prop entries are materialised in
`cheese->frame_arena`, so the persistent decoded model stores plain values.

## Hot reload

A watcher owns two private theme arenas. `cheddar_reload_new` decodes the file
into the active arena and applies its palette once. `cheddar_reload_poll` checks
the file's size, modification time, and inode before `cheese_begin`, decodes
into the inactive arena when the stamp changed, and swaps on success. A failed
decode keeps the previous theme and palette active and records the failed
stamp, so the same broken file is not retried until it changes again.

`cheddar_reload_theme` returns the active decoded theme for
`cheddar_theme_apply_frame`. `cheddar_reload_free` releases both private
arenas; the watcher struct and path copy live in the caller's arena. Polling is
portable; Windows `_stat64` has one-second mtime resolution, so a same-size
rewrite within one second can be missed.

## Example

`examples/butter.c` is a Wayland Butter integration demo built on cheese: it
watches `CHEDDAR_THEME` (default `/tmp/cheddar-reload.theme`), reloads on
atomic replacement, and crossfades the palette over `examples/themes/` while
applying class rows each frame.

```sh
cp examples/themes/blue.theme /tmp/cheddar-reload.theme
conjure as butter-release test --no-run
bin/cheddar-butter-wayland/butter-release/cheddar-butter-wayland &
scripts/switch-theme.sh
```

`scripts/switch-theme.sh [blue|red|violet]` atomically copies a theme to the
watched path; without an argument it picks the next theme after the active one.

## Documentation

The API reference is published at <https://cheddar.h4rl.dev> and generated
from `Doxyfile` into `docs/api/` for Context7 and into flat wiki pages under
`docs/wiki/` for the Codeberg and GitHub wikis. Regenerate both trees from the
repository root with:

```sh
nix shell nixpkgs#doxygen nixpkgs#pandoc -c bash scripts/gen-docs.sh
```

CI regenerates the docs on GitHub and fails on Doxygen warnings or stale
tracked pages. Pushes to the default branch and tags deploy the HTML reference
to Cloudflare Pages.

## Build and tests

Install the [dependencies](#dependencies) so `pkg-config` can find them, then
build and test with Conjure:

```sh
conjure as debug build
conjure as debug test
```

The repo has direnv enabled, so Nix users can load the shell automatically when
entering the directory. If you are not using direnv, run `nix develop`
instead.

The flake exposes `cheddar` and `cheddar-debug` packages, each checked with the
debug test suite:

```sh
nix build .#cheddar
nix build .#cheddar-debug
```

The release `cheddar.pc` publicly requires `htils-threadsafe` and `cheese`. The
debug `cheddar.pc` requires `cheese-debug` and carries the ASan/UBSan flags so
debug consumers link the instrumented library correctly.

Tests live in `src/tests/` and cover palette and row decoding, property
validation, and hot reload error handling. The debug profile enables ASan,
UBSan, and LSan.

## Dependencies

Build tools:

- [Conjure](https://codeberg.org/h4rl/conjure)
- C compiler with GNU11 support
- mold linker
- pkg-config

Libraries, with pkg-config module names:

- [htils](https://github.com/h4rldev/htils) (`htils-threadsafe`)
- [cheese](https://codeberg.org/h4rl/cheese), the theme seam and palette types
- FreeType (`freetype2`), FriBidi (`fribidi`), and HarfBuzz (`harfbuzz`) for
  cheese headers and the integration example
- For the Butter Wayland example: `butter-wayland`, `bread-wayland`,
  `wayland-client`, `wayland-cursor`, `xkbcommon`, and `vulkan`
- For the Butter X11 example: `butter-x11`, `bread-x11`, `xkbcommon`,
  `xkbcommon-x11`, `xcb`, `xcb-icccm`, `xcb-cursor`, `xcb-randr`, and
  `vulkan`

## License

cheddar is licensed under the BSD-3-Clause License - See [LICENSE](LICENSE) for details.
