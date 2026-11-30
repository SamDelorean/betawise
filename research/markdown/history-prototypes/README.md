# Archived history prototype sources

Frozen 0.2e comparison sources: variable trailer journal, inline BWI6 and fixed
metadata/inline-retention BWH1. The selected implementation is the applet's
journal build; changes here are for historical reproduction only.

Use `check-cowriter.py --history inline` or `--history hybrid` for these sources;
the runner selects this directory automatically. `--app-source` overrides it.
For historical journal comparisons pass this directory explicitly. All builds
require disposable state. See [the hybrid report](../HYBRID-HISTORY.md) and
[reproduction/cleanup notes](../RESEARCH-RETENTION.md).
