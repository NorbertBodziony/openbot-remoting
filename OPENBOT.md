# OpenBot remote host

This fork supplies the native QuickDesk host used by OpenBot.

OpenBot-specific changes are kept as source commits in this repository. The
OpenBot application pins an exact commit and downloads release artifacts with
fixed SHA-256 values. The application repository does not use this repository
as a Git submodule.

Security rules:

- The host accepts only ICE servers that the OpenBot service supplies for the
  current session.
- The source and release artifacts must not contain fixed TURN credentials.
- macOS and Windows release artifacts must be signed before publication.
- Each release must include SHA-256 checksums and the source commit.

Supported OpenBot targets are macOS ARM64 and Windows x64.
