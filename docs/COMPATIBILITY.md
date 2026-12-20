# Compatibility policy

Starting with 1.0.0, Lunaris follows Semantic Versioning for its public C++
API in `include/lunaris`, excluding `include/lunaris/detail`.

- Patch releases fix defects without intentionally breaking public APIs.
- Minor releases add compatible functionality.
- Major releases may change or remove public APIs.

The compatibility promise covers source code using documented public APIs.
The static library does not promise a stable binary ABI across compiler,
standard library or build configuration changes. Rebuild Lunaris with the
host application when these settings change.

The vendored Luau version is part of the supported build matrix. Changes to
that version are recorded in the changelog.
