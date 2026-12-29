# Security policy

The current development target is the Windows x64 0.1.0 release candidate series. Report problems against the latest available release candidate and include the relevant expansion versions. Older development snapshots do not have a separate maintenance branch.

## Report privately

Use **Security → Report a vulnerability** on the official repository if private reporting is enabled. If that option is absent, ask a maintainer for a private channel without posting details. A public issue may request contact information only. Do not attach sensitive documents, diagnostic dumps or reproduction files to a public issue.

In a private report, include the affected version and Windows build, the conversion or installation step, the impact, and minimal steps using synthetic data. Redact user names and absolute paths. Coordinate disclosure with maintainers while they verify the report.

## Using a beta build

- Use trusted local files and keep a separate copy of important originals. Parsers and conversion helpers execute on your computer.
- Check the source of every download. Compare file digests against a separately trusted copy of `SHA256SUMS.txt`. A checksum alone does not authenticate a publisher.
- The RC1 Windows executable is unsigned. Install only matching expansion files from a trusted source. Keep the application directory writable only by trusted users.
- Updates are manual. Extract a new build into a fresh folder and verify its expansion compatibility before moving a workflow to it.
