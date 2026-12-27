# hacBrewPack source used for `tools/hacbrewpack.exe`

- Upstream: <https://github.com/rlaphoenix/hacBrewPack>
- Base revision: `745b16ecfc9ce055743067d200572204cb2aac6c` (hacBrewPack v3.05)
- License: GNU GPL v2 (see `LICENSE` and `LICENSES/` in this directory)

## Local modification

Only `main.c` was changed. Upstream hard-codes the CNMT `title_version` to `0`.
The patched build reads the optional environment variable `HBP_TITLE_VERSION`
and, if set, overrides `cnmt_ctx.cnmt_header.title_version` before the NACP/NCAs
are generated:

```c
const char *tv_env = getenv("HBP_TITLE_VERSION");
if (tv_env != NULL && tv_env[0] != 0)
{
    cnmt_ctx.cnmt_header.title_version = (uint32_t)strtoul(tv_env, NULL, 0);
    printf("Title Version: %" PRIu32 " (0x%08" PRIX32 ")\n",
           cnmt_ctx.cnmt_header.title_version, cnmt_ctx.cnmt_header.title_version);
}
```

This lets the packer bump the installed content version (for example
`131072` = `0x00020000` = v2.0.0) so the Switch home menu refreshes a cached
icon after reinstalling the same Title ID.

## Rebuilding the bundled binary on Windows (MinGW-w64)

From this directory, with MinGW-w64 `bin` on `PATH`:

```bat
mingw32-make
copy /Y hacbrewpack.exe ..\..\tools\hacbrewpack.exe
```

`config.mk` is configured for MinGW (`gcc`, `-fPIC`, mbedTLS from
`mbedtls/`). The exact binary shipped in `tools/` was built from this tree.
